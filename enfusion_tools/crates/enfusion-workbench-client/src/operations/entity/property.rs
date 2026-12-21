//! Authored members of an entity or one of its containers.

use super::*;

mod array;
pub use array::{ArrayItem, EntityArrayEdited, EntityArrayItems, EntityClassEdited};

#[derive(Clone, Debug, Serialize)]
#[cfg_attr(feature = "cli", derive(clap::Args))]
pub struct EntityPropertyKey {
    /// The id World Editor gave the entity.
    pub id: String,
    pub key: String,
    /// Component class or dotted container path. An empty path selects the entity.
    #[cfg_attr(feature = "cli", arg(long, default_value = ""))]
    pub path: String,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct EntityProperties {
    pub id: String,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub truncated: bool,
    #[serde(default)]
    pub properties: Vec<Property>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found")]
pub struct EntityProperty {
    pub id: String,
    pub property: Property,
}

#[derive(Debug, Deserialize, Serialize)]
pub struct Property {
    pub name: String,
    #[serde(rename(deserialize = "typeName", serialize = "type"))]
    pub type_name: String,
    pub value: Option<String>,
    pub origin: PropertyOrigin,
}

#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum PropertyOrigin {
    Direct,
    Inherited,
    Default,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "member", rename_all = "snake_case")]
pub enum PropertyEdited {
    Already(EntityProperty),
    Set(EntityProperty),
    Cleared(EntityProperty),
}

#[derive(Clone, Copy, Serialize)]
struct Properties<'a> {
    id: &'a str,
    path: &'a str,
}

impl Read for Properties<'_> {
    const HANDLER: &'static str = "EWC_EntityProperties";
    type Request = Self;
    type Reply = EntityProperties;

    fn request(&self) -> Self {
        *self
    }
}

impl<'a> Read for &'a EntityPropertyKey {
    const HANDLER: &'static str = "EWC_EntityPropertyGet";
    type Request = &'a EntityPropertyKey;
    type Reply = EntityProperty;

    fn request(&self) -> Self::Request {
        self
    }
}

struct MemberEdit<'a, A> {
    key: &'a EntityPropertyKey,
    action: A,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct MemberRequest<'a, A> {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    #[serde(flatten)]
    key: &'a EntityPropertyKey,
    #[serde(flatten)]
    action: A,
}

trait MemberView: Sized + Send + Sync {
    fn observe(
        evidence: &Evidence<'_>,
        key: &EntityPropertyKey,
    ) -> impl Future<Output = Result<Outcome<Self>, CallErr>> + Send;
}

impl MemberView for EntityProperty {
    async fn observe(
        evidence: &Evidence<'_>,
        key: &EntityPropertyKey,
    ) -> Result<Outcome<Self>, CallErr> {
        evidence.read(&key).await
    }
}

trait MemberAction: Copy + Send + Sync + Serialize {
    const HANDLER: &'static str;
    type View: MemberView;
    type Done: Serialize + Send;

    fn plan(&self, before: Self::View) -> Planned<Self::View, Self::Done>;
    fn verify(&self, before: &Self::View, after: Self::View) -> Result<Self::Done, String>;
}

impl<'a, A: MemberAction> Change for MemberEdit<'a, A> {
    const HANDLER: &'static str = A::HANDLER;
    const REQUIRES: Requires = Requires::WorldEdit;

    type Prompts = NoPrompt;
    type Request = MemberRequest<'a, A>;
    type Reply = EntityEditReply;
    type Plan = A::View;
    type Done = A::Done;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<A::View, A::Done>, ChangeErr> {
        Ok(match A::View::observe(evidence, self.key).await? {
            Outcome::Done(before) => self.action.plan(before),
            Outcome::NotDone(ended) => Planned::NotDone(ended),
        })
    }

    fn request(&self, _: &A::View, facts: &Facts) -> Self::Request {
        MemberRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            key: self.key,
            action: self.action,
        }
    }

    async fn verify(
        &self,
        before: &A::View,
        evidence: &Evidence<'_>,
        reply: Option<&EntityEditReply>,
    ) -> Result<A::Done, String> {
        let after = A::View::observe(evidence, self.key)
            .await
            .map_err(|e| e.to_string())?;
        if let Some(reply) = reply.filter(|reply| !reply.code.is_empty()) {
            return Err(format!("{} {}", reply.code, reply.message));
        }
        match after {
            Outcome::Done(after) => self.action.verify(before, after),
            Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            ) => Err(message),
        }
    }
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct SetProperty<'a> {
    value: &'a str,
    #[serde(skip_serializing_if = "Option::is_none")]
    expected_value: Option<&'a str>,
    expected_value_set: bool,
}

impl SetProperty<'_> {
    fn reached(&self, property: &Property) -> bool {
        let Some(value) = &property.value else {
            return false;
        };
        if property.origin != PropertyOrigin::Direct {
            return false;
        }
        match property.type_name.as_str() {
            "float" | "vector" => {
                let mut observed = value.split_whitespace();
                self.value.split_whitespace().all(|part| {
                    part.parse::<f32>().is_ok_and(|number| {
                        observed.next().and_then(|axis| axis.parse::<f32>().ok()) == Some(number)
                    })
                }) && observed.next().is_none()
            }
            "integer" => self
                .value
                .parse::<i32>()
                .is_ok_and(|number| value.parse() == Ok(number)),
            "object" => false,
            _ => value == self.value,
        }
    }
}

impl MemberAction for SetProperty<'_> {
    const HANDLER: &'static str = "EWC_EntityPropertySet";
    type View = EntityProperty;
    type Done = PropertyEdited;

    fn plan(&self, before: EntityProperty) -> Planned<EntityProperty, PropertyEdited> {
        if self
            .expected_value
            .is_some_and(|expected| Some(expected) != before.property.value.as_deref())
        {
            Planned::NotDone(NotDone::Refused {
                code: "stale-observation".into(),
                message: "Current property value differs from the expected value".into(),
            })
        } else if self.reached(&before.property) {
            Planned::Already(PropertyEdited::Already(before))
        } else {
            Planned::Send(before)
        }
    }

    fn verify(&self, _: &EntityProperty, after: EntityProperty) -> Result<PropertyEdited, String> {
        if self.reached(&after.property) {
            Ok(PropertyEdited::Set(after))
        } else {
            Err(format!(
                "Expected a direct value of '{}', read {:?}",
                self.value, after.property
            ))
        }
    }
}

#[derive(Clone, Copy, Serialize)]
struct ClearProperty {}

impl MemberAction for ClearProperty {
    const HANDLER: &'static str = "EWC_EntityPropertyClear";
    type View = EntityProperty;
    type Done = PropertyEdited;

    fn plan(&self, before: EntityProperty) -> Planned<EntityProperty, PropertyEdited> {
        if before.property.origin == PropertyOrigin::Direct {
            Planned::Send(before)
        } else {
            Planned::Already(PropertyEdited::Already(before))
        }
    }

    fn verify(&self, _: &EntityProperty, after: EntityProperty) -> Result<PropertyEdited, String> {
        if after.property.origin == PropertyOrigin::Direct {
            Err(format!(
                "The property '{}' still has a direct value",
                after.property.name
            ))
        } else {
            Ok(PropertyEdited::Cleared(after))
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn entity_properties(
        &self,
        id: &str,
        path: &str,
    ) -> Result<Outcome<EntityProperties>, CallErr> {
        self.read(&Properties { id, path }).await
    }

    pub async fn entity_property_get(
        &self,
        key: &EntityPropertyKey,
    ) -> Result<Outcome<EntityProperty>, CallErr> {
        self.read(&key).await
    }

    pub async fn entity_property_set(
        &self,
        key: &EntityPropertyKey,
        value: &str,
        expected_value: Option<&str>,
    ) -> Result<Outcome<PropertyEdited>, ChangeErr> {
        self.change(&MemberEdit {
            key,
            action: SetProperty {
                value,
                expected_value,
                expected_value_set: expected_value.is_some(),
            },
        })
        .await
    }

    pub async fn entity_property_clear(
        &self,
        key: &EntityPropertyKey,
    ) -> Result<Outcome<PropertyEdited>, ChangeErr> {
        self.change(&MemberEdit {
            key,
            action: ClearProperty {},
        })
        .await
    }
}
