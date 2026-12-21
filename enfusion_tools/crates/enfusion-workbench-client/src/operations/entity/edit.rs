//! Edits that take one entity to a named end state.

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "entity", rename_all = "snake_case")]
pub enum EntityEdited {
    Already(EntityInfo),
    Renamed(EntityInfo),
    Moved(EntityInfo),
    Rotated(EntityInfo),
    Reparented(EntityInfo),
}

struct EntityEdit<'a, T> {
    id: &'a str,
    target: T,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct EntityValueRequest {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    id: String,
    value: String,
}

/// The end state one edit asks for.
trait Target: Sync {
    const HANDLER: &'static str;
    const DONE: fn(EntityInfo) -> EntityEdited;

    /// The end state as the handler takes it.
    fn value(&self) -> String;

    fn reached(&self, entity: &EntityInfo) -> bool;

    /// Whether the entity read after the edit shows this edit and no other.
    fn verified(&self, _before: &EntityInfo, entity: &EntityInfo) -> bool {
        self.reached(entity)
    }
}

struct Rename<'a>(&'a str);

impl Target for Rename<'_> {
    const HANDLER: &'static str = "EWC_EntityRename";
    const DONE: fn(EntityInfo) -> EntityEdited = EntityEdited::Renamed;

    fn value(&self) -> String {
        self.0.to_owned()
    }

    fn reached(&self, entity: &EntityInfo) -> bool {
        !self.0.is_empty() && entity.name == self.0
    }
}

/// Three finite numbers. Parsing any other number in a handler raises an engine assertion.
struct Axes([f32; 3]);

impl Axes {
    fn new(axes: [f32; 3]) -> Result<Self, NotDone> {
        if axes.into_iter().all(f32::is_finite) {
            Ok(Self(axes))
        } else {
            Err(NotDone::Refused {
                code: "invalid-request".into(),
                message: "The transform requires three finite numbers".into(),
            })
        }
    }

    fn value(&self) -> String {
        let [x, y, z] = self.0;
        format!("{x} {y} {z}")
    }
}

struct Move(Axes);

impl Target for Move {
    const HANDLER: &'static str = "EWC_EntityMove";
    const DONE: fn(EntityInfo) -> EntityEdited = EntityEdited::Moved;

    fn value(&self) -> String {
        self.0.value()
    }

    fn reached(&self, entity: &EntityInfo) -> bool {
        entity.coords == Some(self.0.0)
    }
}

struct Rotate(Axes);

impl Target for Rotate {
    const HANDLER: &'static str = "EWC_EntityRotate";
    const DONE: fn(EntityInfo) -> EntityEdited = EntityEdited::Rotated;

    fn value(&self) -> String {
        self.0.value()
    }

    fn reached(&self, entity: &EntityInfo) -> bool {
        entity.rotation == Some(self.0.0)
    }
}

struct Reparent<'a>(&'a str);

impl Target for Reparent<'_> {
    const HANDLER: &'static str = "EWC_EntityReparent";
    const DONE: fn(EntityInfo) -> EntityEdited = EntityEdited::Reparented;

    fn value(&self) -> String {
        self.0.to_owned()
    }

    fn reached(&self, entity: &EntityInfo) -> bool {
        !self.0.is_empty() && entity.parent_id == self.0
    }

    fn verified(&self, before: &EntityInfo, entity: &EntityInfo) -> bool {
        self.reached(entity) && entity.coords == before.coords && entity.rotation == before.rotation
    }
}

impl<T: Target> Change for EntityEdit<'_, T> {
    const HANDLER: &'static str = T::HANDLER;
    const REQUIRES: Requires = Requires::WorldEdit;

    type Prompts = NoPrompt;
    type Request = EntityValueRequest;
    type Reply = EntityEditReply;
    /// The entity before the edit.
    type Plan = EntityInfo;
    type Done = EntityEdited;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<EntityInfo, EntityEdited>, ChangeErr> {
        Ok(match evidence.read(&EntityGet { id: self.id }).await? {
            Outcome::Done(entity) if self.target.reached(&entity) => {
                Planned::Already(EntityEdited::Already(entity))
            }
            Outcome::Done(entity) => Planned::Send(entity),
            Outcome::NotDone(ended) => Planned::NotDone(ended),
        })
    }

    fn request(&self, before: &EntityInfo, facts: &Facts) -> EntityValueRequest {
        EntityValueRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            id: before.id.clone(),
            value: self.target.value(),
        }
    }

    async fn verify(
        &self,
        before: &EntityInfo,
        evidence: &Evidence<'_>,
        reply: Option<&EntityEditReply>,
    ) -> Result<EntityEdited, String> {
        if let Some(reply) = reply.filter(|reply| !reply.code.is_empty()) {
            return Err(format!("{} {}", reply.code, reply.message));
        }
        match evidence.read(&EntityGet { id: &before.id }).await {
            Ok(Outcome::Done(entity)) if self.target.verified(before, &entity) => {
                Ok(T::DONE(entity))
            }
            Ok(Outcome::Done(entity)) => Err(format!(
                "{} asked for '{}', but World Editor reads {entity:?}",
                T::HANDLER,
                self.target.value(),
            )),
            Ok(Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            )) => Err(message),
            Err(error) => Err(error.to_string()),
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn entity_rename(
        &self,
        id: &str,
        name: &str,
    ) -> Result<Outcome<EntityEdited>, ChangeErr> {
        self.change(&EntityEdit {
            id,
            target: Rename(name),
        })
        .await
    }

    /// Set the authored `coords`, which are relative to the parent.
    pub async fn entity_move(
        &self,
        id: &str,
        coords: [f32; 3],
    ) -> Result<Outcome<EntityEdited>, ChangeErr> {
        match Axes::new(coords) {
            Ok(coords) => {
                self.change(&EntityEdit {
                    id,
                    target: Move(coords),
                })
                .await
            }
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }

    /// Set the authored X/Y/Z `angles` in degrees.
    pub async fn entity_rotate(
        &self,
        id: &str,
        angles: [f32; 3],
    ) -> Result<Outcome<EntityEdited>, ChangeErr> {
        match Axes::new(angles) {
            Ok(angles) => {
                self.change(&EntityEdit {
                    id,
                    target: Rotate(angles),
                })
                .await
            }
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }

    /// Put the entity under the one with `parent_id`, keeping its `coords` and `angles`.
    pub async fn entity_reparent(
        &self,
        id: &str,
        parent_id: &str,
    ) -> Result<Outcome<EntityEdited>, ChangeErr> {
        self.change(&EntityEdit {
            id,
            target: Reparent(parent_id),
        })
        .await
    }
}
