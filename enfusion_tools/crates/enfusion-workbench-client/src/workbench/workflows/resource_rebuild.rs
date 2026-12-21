//! Rebuild the runtime model of a registered project FBX.

use std::{
    fs::File,
    path::Path,
    time::{Duration, SystemTime},
};

use enfusion_logistics::launch::EnginePath;
use serde::Serialize;

use super::resource_register::{
    ProjectBinding, RegisterResourceErr, ResourceSource, ResourceSourceErr, SourceKind,
    open_regular,
};
use crate::{
    WorkbenchInspection,
    workbench::operation::{
        Change, Evidence, Facts, NoPrompt, NotDone, Outcome, Planned, Requires,
    },
};

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ResourceRebuilt {
    Rebuilt {
        absolute_path: String,
        resource_name: String,
    },
}

struct Rebuild {
    model: ResourceSource,
    /// How long the build may take.
    timeout: Duration,
}

impl Rebuild {
    fn check_metadata(&self, expected: &str) -> Result<(), String> {
        let name = self.model.metadata_name()?;
        if name != expected {
            return Err(format!(
                "expected '{expected}' in the model metadata, found '{name}'"
            ));
        }
        Ok(())
    }
}

struct RegisteredModel {
    project_guid: String,
    resource_name: String,
    before: Option<SystemTime>,
    _source: File,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct RebuildRequest {
    #[serde(flatten)]
    binding: ProjectBinding,
    expected_relative_path: String,
    expected_absolute_path: String,
    expected_resource_name: String,
}

impl WorkbenchInspection<'_> {
    /// Rebuild the registered model using its stored import settings. A
    /// build that takes longer than `timeout` ends unresolved.
    pub async fn rebuild_resource(
        &self,
        source_path: &Path,
        timeout: Duration,
    ) -> Result<Outcome<ResourceRebuilt>, RegisterResourceErr> {
        let model = ResourceSource::resolve(self.project_root(), source_path)?;
        if model.kind != SourceKind::Model {
            return Err(ResourceSourceErr::UnsupportedSource {
                path: source_path.into(),
                expected: "an .fbx model source",
            }
            .into());
        }
        self.change(&Rebuild { model, timeout }).await
    }
}

impl Change for Rebuild {
    const HANDLER: &'static str = "EWC_ResourceRebuild";
    const REQUIRES: Requires = Requires::Editing;

    type Prompts = NoPrompt;
    type Request = RebuildRequest;
    type Reply = serde::de::IgnoredAny;
    type Plan = RegisteredModel;
    type Done = ResourceRebuilt;
    type Err = RegisterResourceErr;

    fn verify_budget(&self) -> Duration {
        self.timeout
    }

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<Self::Plan, Self::Done>, Self::Err> {
        let source = &self.model;
        let held = open_regular(&source.path).map_err(RegisterResourceErr::from)?;
        let inspection = evidence.inspection();
        let registered = inspection
            .guarded_client()
            .stock()
            .get_relative_path(&source.absolute_wire)
            .await?;
        if registered.rel_path.is_empty() {
            return Ok(Planned::NotDone(NotDone::Refused {
                code: "not-registered".into(),
                message: format!(
                    "Register '{}' with register-resource first.",
                    source.relative
                ),
            }));
        }
        let resource_name = registered.rel_path.replace('\\', "/");
        if let Err(message) = self.check_metadata(&resource_name) {
            return Ok(Planned::NotDone(NotDone::Refused {
                code: "registration-conflict".into(),
                message,
            }));
        }
        Ok(Planned::Send(RegisteredModel {
            project_guid: inspection
                .project_guid()
                .ok_or(RegisterResourceErr::ProjectGuid)?
                .to_string(),
            resource_name,
            before: source.output_stamp()?,
            _source: held,
        }))
    }

    fn request(&self, plan: &Self::Plan, facts: &Facts) -> Self::Request {
        RebuildRequest {
            binding: ProjectBinding::new(&plan.project_guid, facts),
            expected_relative_path: self.model.relative.clone(),
            expected_absolute_path: self.model.absolute_wire.clone(),
            expected_resource_name: plan.resource_name.clone(),
        }
    }

    async fn verify(
        &self,
        plan: &Self::Plan,
        evidence: &Evidence<'_>,
        _reply: Option<&Self::Reply>,
    ) -> Result<Self::Done, String> {
        let source = &self.model;
        let notices =
            ResourceSource::wait_for_outputs(&[(source, plan.before)], evidence, self.timeout)
                .await?;
        if let Some(failure) = source.output_failure(plan.before, notices) {
            return Err(failure);
        }
        self.check_metadata(&plan.resource_name)?;
        Ok(ResourceRebuilt::Rebuilt {
            absolute_path: EnginePath::plain(&source.path),
            resource_name: plan.resource_name.clone(),
        })
    }
}
