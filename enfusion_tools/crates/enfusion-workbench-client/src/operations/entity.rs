//! Entities of the World open in the World Editor.

use std::{future::ready, num::NonZeroI64};

use serde::{Deserialize, Serialize};

use crate::{
    CallErr, ChangeErr, NotDone, Outcome, WorkbenchInspection,
    workbench::{Change, Evidence, Facts, NoPrompt, Planned, Read, Requires},
};

mod component;
mod duplicate;
mod edit;
mod property;
pub use component::{ComponentEdited, EntityComponents};
pub use duplicate::EntityDuplicated;
pub use edit::EntityEdited;
pub use property::{
    ArrayItem, EntityArrayEdited, EntityArrayItems, EntityClassEdited, EntityProperties,
    EntityProperty, EntityPropertyKey, Property, PropertyEdited, PropertyOrigin,
};

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found")]
pub struct EntityWorldTransform {
    pub id: String,
    pub position: [f32; 3],
    /// X/Y/Z angles in degrees.
    pub rotation: [f32; 3],
}

/// One entity as World Editor holds it.
#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found", rename_all(deserialize = "camelCase"))]
pub struct EntityInfo {
    pub id: String,
    #[serde(rename(deserialize = "entityName"))]
    pub name: String,
    pub class_name: String,
    /// The prefab the entity inherits from, or empty.
    pub prefab: String,
    /// `x y z`, as Workbench prints it.
    pub position: String,
    /// The authored coordinates, relative to the parent.
    pub coords: Option<[f32; 3]>,
    /// The authored X/Y/Z angles in degrees.
    pub rotation: Option<[f32; 3]>,
    /// Empty for an entity without a parent.
    pub parent_id: String,
    pub sub_scene: u32,
    pub layer_id: u32,
}

/// The entity World Editor reads back after the edit.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EntityCreated {
    Created {
        id: String,
        name: String,
        class_name: String,
        prefab: String,
        position: String,
    },
}

/// The entity as World Editor held it before the edit. It no longer finds it.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EntityDeleted {
    Deleted {
        id: String,
        name: String,
        class_name: String,
        prefab: String,
        position: String,
    },
}

#[derive(Clone, Copy, Serialize)]
struct EntityGet<'a> {
    id: &'a str,
}

impl EntityGet<'_> {
    async fn read_back(&self, evidence: &Evidence<'_>) -> Result<EntityInfo, String> {
        match evidence.read(self).await {
            Ok(Outcome::Done(entity)) => Ok(entity),
            Ok(Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            )) => Err(message),
            Err(error) => Err(error.to_string()),
        }
    }
}

struct WorldTransform<'a>(EntityGet<'a>);

impl<'a> Read for WorldTransform<'a> {
    const HANDLER: &'static str = "EWC_EntityWorldTransform";
    type Request = EntityGet<'a>;
    type Reply = EntityWorldTransform;

    fn request(&self) -> Self::Request {
        self.0
    }
}

impl Read for EntityGet<'_> {
    const HANDLER: &'static str = "EWC_EntityGet";

    type Request = Self;
    type Reply = EntityInfo;

    fn request(&self) -> Self {
        *self
    }
}

struct EntityCreate<'a> {
    prefab: &'a str,
    position: [f32; 3],
    name: &'a str,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct EntityCreateRequest {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    prefab: String,
    position: String,
    name: String,
}

/// `code` and `message` describe an edit World Editor did not complete.
#[derive(Deserialize)]
struct EntityCreateReply {
    code: String,
    message: String,
    id: String,
}

impl EntityCreateReply {
    async fn read_new(reply: Option<&Self>, evidence: &Evidence<'_>) -> Result<EntityInfo, String> {
        let reply = reply.ok_or("the reply was lost, so the new entity's id is unknown")?;
        if reply.id.is_empty() || !reply.code.is_empty() {
            return Err(format!("{} {}", reply.code, reply.message)
                .trim()
                .to_owned());
        }
        EntityGet { id: &reply.id }.read_back(evidence).await
    }
}

impl Change for EntityCreate<'_> {
    const HANDLER: &'static str = "EWC_EntityCreate";
    const REQUIRES: Requires = Requires::WorldEdit;

    type Prompts = NoPrompt;
    type Request = EntityCreateRequest;
    type Reply = EntityCreateReply;
    type Plan = ();
    type Done = EntityCreated;
    type Err = ChangeErr;

    // The helper checks the prefab and the layer inside Workbench.
    fn prepare(
        &self,
        _: &Evidence<'_>,
    ) -> impl Future<Output = Result<Planned<(), EntityCreated>, ChangeErr>> + Send {
        ready(Ok(Planned::Send(())))
    }

    fn request(&self, (): &(), facts: &Facts) -> EntityCreateRequest {
        let [x, y, z] = self.position;
        EntityCreateRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            prefab: self.prefab.to_owned(),
            position: format!("{x} {y} {z}"),
            name: self.name.to_owned(),
        }
    }

    async fn verify(
        &self,
        (): &(),
        evidence: &Evidence<'_>,
        reply: Option<&EntityCreateReply>,
    ) -> Result<EntityCreated, String> {
        let entity = EntityCreateReply::read_new(reply, evidence).await?;
        if !entity.prefab.eq_ignore_ascii_case(self.prefab) {
            return Err(format!(
                "the new entity {} inherits from '{}'",
                entity.id, entity.prefab
            ));
        }
        Ok(EntityCreated::Created {
            id: entity.id,
            name: entity.name,
            class_name: entity.class_name,
            prefab: entity.prefab,
            position: entity.position,
        })
    }
}

struct EntityDelete<'a> {
    id: &'a str,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct EntityDeleteRequest {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    id: String,
}

/// `code` and `message` describe an edit World Editor did not complete.
#[derive(Deserialize)]
struct EntityEditReply {
    code: String,
    message: String,
}

impl Change for EntityDelete<'_> {
    const HANDLER: &'static str = "EWC_EntityDelete";
    const REQUIRES: Requires = Requires::WorldEdit;

    type Prompts = NoPrompt;
    type Request = EntityDeleteRequest;
    type Reply = EntityEditReply;
    /// The entity before the edit, which proves a later absence is this edit's.
    type Plan = EntityInfo;
    type Done = EntityDeleted;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<EntityInfo, EntityDeleted>, ChangeErr> {
        Ok(match evidence.read(&EntityGet { id: self.id }).await? {
            Outcome::Done(entity) => Planned::Send(entity),
            Outcome::NotDone(ended) => Planned::NotDone(ended),
        })
    }

    fn request(&self, entity: &EntityInfo, facts: &Facts) -> EntityDeleteRequest {
        EntityDeleteRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            id: entity.id.clone(),
        }
    }

    async fn verify(
        &self,
        entity: &EntityInfo,
        evidence: &Evidence<'_>,
        reply: Option<&EntityEditReply>,
    ) -> Result<EntityDeleted, String> {
        if let Some(reply) = reply.filter(|reply| !reply.code.is_empty()) {
            return Err(format!("{} {}", reply.code, reply.message));
        }
        match evidence.read(&EntityGet { id: &entity.id }).await {
            Ok(Outcome::Done(_)) => Err(format!("the entity {} is still in the World", entity.id)),
            Ok(Outcome::NotDone(NotDone::Refused { code, .. })) if code == "entity-not-found" => {
                Ok(EntityDeleted::Deleted {
                    id: entity.id.clone(),
                    name: entity.name.clone(),
                    class_name: entity.class_name.clone(),
                    prefab: entity.prefab.clone(),
                    position: entity.position.clone(),
                })
            }
            Ok(Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            )) => Err(message),
            Err(error) => Err(error.to_string()),
        }
    }
}

impl WorkbenchInspection<'_> {
    /// The world position and angles of the entity's runtime instance.
    pub async fn entity_world_transform(
        &self,
        id: &str,
    ) -> Result<Outcome<EntityWorldTransform>, CallErr> {
        self.read(&WorldTransform(EntityGet { id })).await
    }

    /// Create one entity from a prefab in the current layer of the open
    /// World. An empty `name` leaves the naming to World Editor.
    pub async fn entity_create(
        &self,
        prefab: &str,
        position: [f32; 3],
        name: &str,
    ) -> Result<Outcome<EntityCreated>, ChangeErr> {
        self.change(&EntityCreate {
            prefab,
            position,
            name,
        })
        .await
    }

    /// Delete one entity of the open World by the id World Editor gave it.
    pub async fn entity_delete(&self, id: &str) -> Result<Outcome<EntityDeleted>, ChangeErr> {
        self.change(&EntityDelete { id }).await
    }

    /// Read one entity of the open World by the id World Editor gave it.
    pub async fn entity(&self, id: &str) -> Result<Outcome<EntityInfo>, CallErr> {
        self.read(&EntityGet { id }).await
    }
}
