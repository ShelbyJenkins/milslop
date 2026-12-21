//! Duplicate a subtree on the active World Editor layer.

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "duplicated")]
pub struct EntityDuplicated {
    pub id: String,
    pub name: String,
    pub class_name: String,
    pub prefab: String,
    pub position: String,
    /// Empty when the clone is a root.
    pub parent_id: String,
    pub sub_scene: u32,
    pub layer_id: u32,
}

struct Duplicate<'a> {
    id: &'a str,
    name: &'a str,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct DuplicateRequest<'a> {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    id: &'a str,
    name: &'a str,
}

impl<'a> Change for Duplicate<'a> {
    const HANDLER: &'static str = "EWC_EntityDuplicate";
    const REQUIRES: Requires = Requires::WorldEdit;
    type Prompts = NoPrompt;
    type Request = DuplicateRequest<'a>;
    type Reply = EntityCreateReply;
    type Plan = EntityInfo;
    type Done = EntityDuplicated;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<EntityInfo, EntityDuplicated>, ChangeErr> {
        Ok(match evidence.read(&EntityGet { id: self.id }).await? {
            Outcome::Done(source) => Planned::Send(source),
            Outcome::NotDone(ended) => Planned::NotDone(ended),
        })
    }

    fn request(&self, _: &EntityInfo, facts: &Facts) -> Self::Request {
        DuplicateRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            id: self.id,
            name: self.name,
        }
    }

    async fn verify(
        &self,
        source: &EntityInfo,
        evidence: &Evidence<'_>,
        reply: Option<&EntityCreateReply>,
    ) -> Result<EntityDuplicated, String> {
        let clone = EntityCreateReply::read_new(reply, evidence).await?;
        let parent = if source.parent_id.is_empty() {
            None
        } else {
            Some(
                EntityGet {
                    id: &source.parent_id,
                }
                .read_back(evidence)
                .await?,
            )
        };
        let expected_parent = parent
            .as_ref()
            .filter(|parent| {
                parent.sub_scene == clone.sub_scene && parent.layer_id == clone.layer_id
            })
            .map_or("", |parent| parent.id.as_str());
        if clone.id == source.id
            || clone.class_name != source.class_name
            || clone.prefab != source.prefab
            || clone.parent_id != expected_parent
            || (!self.name.is_empty() && clone.name != self.name)
        {
            return Err(format!(
                "Expected a new {} from {} with prefab '{}', parent '{expected_parent}' and requested name '{}', read {clone:?}",
                source.class_name, source.id, source.prefab, self.name
            ));
        }
        Ok(EntityDuplicated {
            id: clone.id,
            name: clone.name,
            class_name: clone.class_name,
            prefab: clone.prefab,
            position: clone.position,
            parent_id: clone.parent_id,
            sub_scene: clone.sub_scene,
            layer_id: clone.layer_id,
        })
    }
}

impl WorkbenchInspection<'_> {
    pub async fn entity_duplicate(
        &self,
        id: &str,
        name: &str,
    ) -> Result<Outcome<EntityDuplicated>, ChangeErr> {
        self.change(&Duplicate { id, name }).await
    }
}
