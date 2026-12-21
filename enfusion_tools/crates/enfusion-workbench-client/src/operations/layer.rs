//! Layers of the World open in the World Editor.

use std::num::NonZeroI64;

use serde::{Deserialize, Serialize};

use crate::{
    CallErr, ChangeErr, NotDone, Outcome, WorkbenchInspection,
    workbench::{Change, Evidence, Facts, NoPrompt, Planned, Read, Requires},
};

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct WorldLayers {
    #[serde(default)]
    pub layers: Vec<ListedLayer>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(rename_all(deserialize = "camelCase"))]
pub struct ListedLayer {
    pub sub_scene: u32,
    pub layer_id: u32,
    pub path: String,
    pub entity_count: u32,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found", rename_all(deserialize = "camelCase"))]
pub struct LayerInfo {
    pub sub_scene: u32,
    pub layer_id: u32,
    pub path: String,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub visible: bool,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub locked: bool,
    /// Includes a lock on this layer or any layer above it.
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub locked_hierarchy: bool,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub active: bool,
    pub entity_count: u32,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found", rename_all(deserialize = "camelCase"))]
pub struct ActiveLayer {
    pub sub_scene: u32,
    pub layer_id: u32,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "layer", rename_all = "snake_case")]
pub enum LayerActivated {
    Already(LayerInfo),
    Active(LayerInfo),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum LayerLock {
    Locked,
    Unlocked,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "layer", rename_all = "snake_case")]
pub enum LayerLockChanged {
    Already(LayerInfo),
    Locked(LayerInfo),
    Unlocked(LayerInfo),
}

struct LayerList;

impl Read for LayerList {
    const HANDLER: &'static str = "EWC_LayerList";
    type Request = ();
    type Reply = WorldLayers;

    fn request(&self) {}
}

struct LayerActive;

impl Read for LayerActive {
    const HANDLER: &'static str = "EWC_LayerActive";
    type Request = ();
    type Reply = ActiveLayer;

    fn request(&self) {}
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct LayerGet {
    layer_id: u32,
    #[serde(skip_serializing_if = "Option::is_none")]
    sub_scene: Option<u32>,
}

impl LayerGet {
    fn new(layer_id: u32, sub_scene: Option<u32>) -> Result<Self, NotDone> {
        if i32::try_from(layer_id).is_err()
            || sub_scene.is_some_and(|id| i32::try_from(id).is_err())
        {
            return Err(NotDone::Refused {
                code: "invalid-request".into(),
                message: format!("Layer and sub-scene ids must be in [0, {}]", i32::MAX),
            });
        }
        Ok(Self {
            layer_id,
            sub_scene,
        })
    }
}

impl Read for LayerGet {
    const HANDLER: &'static str = "EWC_LayerInfo";
    type Request = Self;
    type Reply = LayerInfo;

    fn request(&self) -> Self {
        *self
    }
}

struct ActivateLayer(LayerGet);

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct LayerActivateRequest {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    sub_scene: u32,
    layer_id: u32,
}

impl Change for ActivateLayer {
    const HANDLER: &'static str = "EWC_LayerActivate";
    const REQUIRES: Requires = Requires::WorldEdit;
    type Prompts = NoPrompt;
    type Request = LayerActivateRequest;
    type Reply = serde::de::IgnoredAny;
    type Plan = u32;
    type Done = LayerActivated;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<u32, LayerActivated>, ChangeErr> {
        Ok(match evidence.read(&self.0).await? {
            Outcome::NotDone(ended) => Planned::NotDone(ended),
            Outcome::Done(layer) if layer.active => {
                Planned::Already(LayerActivated::Already(layer))
            }
            Outcome::Done(layer) => Planned::Send(layer.sub_scene),
        })
    }

    fn request(&self, scene: &u32, facts: &Facts) -> LayerActivateRequest {
        LayerActivateRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            sub_scene: *scene,
            layer_id: self.0.layer_id,
        }
    }

    async fn verify(
        &self,
        scene: &u32,
        evidence: &Evidence<'_>,
        _: Option<&Self::Reply>,
    ) -> Result<LayerActivated, String> {
        let target = LayerGet {
            sub_scene: Some(*scene),
            ..self.0
        };
        match evidence
            .read(&target)
            .await
            .map_err(|error| error.to_string())?
        {
            Outcome::Done(layer) if layer.active => Ok(LayerActivated::Active(layer)),
            Outcome::Done(layer) => Err(format!(
                "Layer {} in sub-scene {scene} is inactive",
                layer.path
            )),
            Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            ) => Err(message),
        }
    }
}

struct SetLayerLock {
    layer: LayerGet,
    state: LayerLock,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct LayerLockRequest {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    sub_scene: u32,
    layer_id: u32,
    locked: bool,
}

impl Change for SetLayerLock {
    const HANDLER: &'static str = "EWC_LayerSetLocked";
    const REQUIRES: Requires = Requires::WorldEdit;
    type Prompts = NoPrompt;
    type Request = LayerLockRequest;
    type Reply = serde::de::IgnoredAny;
    type Plan = u32;
    type Done = LayerLockChanged;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<u32, LayerLockChanged>, ChangeErr> {
        Ok(match evidence.read(&self.layer).await? {
            Outcome::NotDone(ended) => Planned::NotDone(ended),
            Outcome::Done(layer) if layer.locked == (self.state == LayerLock::Locked) => {
                Planned::Already(LayerLockChanged::Already(layer))
            }
            Outcome::Done(layer) => Planned::Send(layer.sub_scene),
        })
    }

    fn request(&self, scene: &u32, facts: &Facts) -> LayerLockRequest {
        LayerLockRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            sub_scene: *scene,
            layer_id: self.layer.layer_id,
            locked: self.state == LayerLock::Locked,
        }
    }

    async fn verify(
        &self,
        scene: &u32,
        evidence: &Evidence<'_>,
        _: Option<&Self::Reply>,
    ) -> Result<LayerLockChanged, String> {
        let target = LayerGet {
            sub_scene: Some(*scene),
            ..self.layer
        };
        match evidence
            .read(&target)
            .await
            .map_err(|error| error.to_string())?
        {
            Outcome::Done(layer) => match (self.state, layer.locked) {
                (LayerLock::Locked, true) => Ok(LayerLockChanged::Locked(layer)),
                (LayerLock::Unlocked, false) => Ok(LayerLockChanged::Unlocked(layer)),
                _ => Err(format!(
                    "Layer {} in sub-scene {scene} still reports locked={}",
                    layer.path, layer.locked
                )),
            },
            Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            ) => Err(message),
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn layer_list(&self) -> Result<Outcome<WorldLayers>, CallErr> {
        self.read(&LayerList).await
    }

    pub async fn layer_active(&self) -> Result<Outcome<ActiveLayer>, CallErr> {
        self.read(&LayerActive).await
    }

    /// Read a layer in the supplied sub-scene, or the current one when omitted.
    pub async fn layer_info(
        &self,
        layer_id: u32,
        sub_scene: Option<u32>,
    ) -> Result<Outcome<LayerInfo>, CallErr> {
        match LayerGet::new(layer_id, sub_scene) {
            Ok(layer) => self.read(&layer).await,
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }

    pub async fn activate_layer(
        &self,
        layer_id: u32,
        sub_scene: Option<u32>,
    ) -> Result<Outcome<LayerActivated>, ChangeErr> {
        match LayerGet::new(layer_id, sub_scene) {
            Ok(layer) => self.change(&ActivateLayer(layer)).await,
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }

    pub async fn set_layer_lock(
        &self,
        layer_id: u32,
        sub_scene: Option<u32>,
        state: LayerLock,
    ) -> Result<Outcome<LayerLockChanged>, ChangeErr> {
        match LayerGet::new(layer_id, sub_scene) {
            Ok(layer) => self.change(&SetLayerLock { layer, state }).await,
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }
}
