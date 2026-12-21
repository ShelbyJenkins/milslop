//! Component classes on a World entity, including those supplied by its prefab.

use super::*;

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct EntityComponents {
    pub id: String,
    #[serde(default)]
    pub components: Vec<String>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "entity", rename_all = "snake_case")]
pub enum ComponentEdited {
    Already(EntityComponents),
    Added(EntityComponents),
    Removed(EntityComponents),
}

struct ComponentList<'a>(EntityGet<'a>);

impl<'a> Read for ComponentList<'a> {
    const HANDLER: &'static str = "EWC_ComponentList";
    type Request = EntityGet<'a>;
    type Reply = EntityComponents;

    fn request(&self) -> Self::Request {
        self.0
    }
}

trait ComponentAction: Sync {
    const HANDLER: &'static str;
    const DONE: fn(EntityComponents) -> ComponentEdited;

    fn plan(&self, before: EntityComponents, class: &str) -> Planned<Vec<String>, ComponentEdited>;
}

struct Add;

impl ComponentAction for Add {
    const HANDLER: &'static str = "EWC_ComponentAdd";
    const DONE: fn(EntityComponents) -> ComponentEdited = ComponentEdited::Added;

    fn plan(&self, before: EntityComponents, class: &str) -> Planned<Vec<String>, ComponentEdited> {
        let mut expected = before.components;
        expected.push(class.to_owned());
        expected.sort_unstable();
        Planned::Send(expected)
    }
}

struct Remove;

impl ComponentAction for Remove {
    const HANDLER: &'static str = "EWC_ComponentRemove";
    const DONE: fn(EntityComponents) -> ComponentEdited = ComponentEdited::Removed;

    fn plan(&self, before: EntityComponents, class: &str) -> Planned<Vec<String>, ComponentEdited> {
        let mut matches = before
            .components
            .iter()
            .enumerate()
            .filter(|(_, name)| *name == class);
        let Some((index, _)) = matches.next() else {
            return Planned::Already(ComponentEdited::Already(before));
        };
        if matches.next().is_some() {
            return Planned::NotDone(NotDone::Refused {
                code: "ambiguous-component".into(),
                message: format!("The entity has more than one {class}"),
            });
        }
        let mut expected = before.components;
        expected.swap_remove(index);
        expected.sort_unstable();
        Planned::Send(expected)
    }
}

struct ComponentEdit<'a, A> {
    id: &'a str,
    class_name: &'a str,
    action: A,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct ComponentRequest<'a> {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    id: &'a str,
    value: &'a str,
}

impl<'a, A: ComponentAction> Change for ComponentEdit<'a, A> {
    const HANDLER: &'static str = A::HANDLER;
    const REQUIRES: Requires = Requires::WorldEdit;
    type Prompts = NoPrompt;
    type Request = ComponentRequest<'a>;
    type Reply = EntityEditReply;
    type Plan = Vec<String>;
    type Done = ComponentEdited;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<Self::Plan, ComponentEdited>, ChangeErr> {
        // World Editor's CreateComponent also takes a prefab resource name.
        let is_class = |name: &str| {
            !name.is_empty() && name.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'_')
        };
        if !is_class(self.class_name) {
            return Ok(Planned::NotDone(NotDone::Refused {
                code: "invalid-request".into(),
                message: "A component class name is required".into(),
            }));
        }
        let list = ComponentList(EntityGet { id: self.id });
        Ok(match evidence.read(&list).await? {
            Outcome::NotDone(ended) => Planned::NotDone(ended),
            Outcome::Done(before) => self.action.plan(before, self.class_name),
        })
    }

    fn request(&self, _: &Self::Plan, facts: &Facts) -> Self::Request {
        ComponentRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            id: self.id,
            value: self.class_name,
        }
    }

    async fn verify(
        &self,
        expected: &Self::Plan,
        evidence: &Evidence<'_>,
        reply: Option<&EntityEditReply>,
    ) -> Result<ComponentEdited, String> {
        let after = evidence
            .read(&ComponentList(EntityGet { id: self.id }))
            .await
            .map_err(|error| error.to_string())?;
        if let Some(reply) = reply.filter(|reply| !reply.code.is_empty()) {
            return Err(format!("{} {}", reply.code, reply.message));
        }
        match after {
            Outcome::Done(after) => {
                let mut observed: Vec<_> = after.components.iter().collect();
                observed.sort_unstable();
                if after.id == self.id && observed.into_iter().eq(expected) {
                    Ok(A::DONE(after))
                } else {
                    Err(format!(
                        "Expected {expected:?} on {}, read {after:?}",
                        self.id
                    ))
                }
            }
            Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            ) => Err(message),
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn component_list(&self, id: &str) -> Result<Outcome<EntityComponents>, CallErr> {
        self.read(&ComponentList(EntityGet { id })).await
    }

    pub async fn component_add(
        &self,
        id: &str,
        class_name: &str,
    ) -> Result<Outcome<ComponentEdited>, ChangeErr> {
        self.change(&ComponentEdit {
            id,
            class_name,
            action: Add,
        })
        .await
    }

    pub async fn component_remove(
        &self,
        id: &str,
        class_name: &str,
    ) -> Result<Outcome<ComponentEdited>, ChangeErr> {
        self.change(&ComponentEdit {
            id,
            class_name,
            action: Remove,
        })
        .await
    }
}
