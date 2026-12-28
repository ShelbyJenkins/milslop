//! Bind a verified, registered Particle effect in the pristine Particle Editor.

use std::{io, path::Path, time::Duration};

use enfusion_logistics::{launch::EnginePath, resource::ResourceRelativePath};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use thiserror::Error;
use tokio::time::{sleep, timeout};

use crate::{
    CallErr, WindowObservationErr, WindowSnapshot, WorkbenchInspection,
    primitives::uia::editors::ParticleEditor,
    workbench::operation::{
        Change, ChangeErr, Evidence, Facts, NoPrompt, Outcome, Planned, Requires,
    },
};

const OBSERVATION_BUDGET: Duration = Duration::from_secs(4);
const CLEAN_UNNAMED: &str = "Particle Editor - Unnamed Effect";

#[derive(Debug, Error)]
pub enum ParticleOpenErr {
    #[error(transparent)]
    Change(#[from] ChangeErr),
    #[error("the requested effect must be an existing .ptc file inside the selected project")]
    ResourcePath,
    #[error("cannot resolve the requested Particle file: {0}")]
    ResourceIo(#[from] io::Error),
    #[error("Workbench could not verify the effect's registration: {0}")]
    Registration(String),
    #[error(
        "this command requires a visible Particle Editor already open on the Workbench desktop"
    )]
    EditorUnavailable,
    #[error("multiple Particle Editor windows are open")]
    MultipleEditors,
    #[error("the Particle Editor has a dirty or different document")]
    EditorOccupied,
    #[error("the inspected Workbench process or Particle Editor changed")]
    EditorChanged,
    #[error("Workbench UI Automation did not report the Particle Editor before the deadline")]
    ObservationDeadline,
    #[error(transparent)]
    Call(#[from] CallErr),
    #[error(transparent)]
    Window(#[from] WindowObservationErr),
}

/// The effect the Particle Editor now shows with no unsaved changes.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ParticleOpened {
    Opened { resource_name: String },
    AlreadyOpen { resource_name: String },
}

struct ParticleOpen<'a> {
    requested: &'a Path,
}

/// The pristine editor and the title it shows once it holds the effect.
struct Bind {
    resource_name: String,
    expected_title: String,
    editor: WindowSnapshot,
}

#[derive(Deserialize)]
struct BindReply {
    #[serde(with = "crate::IntBool")]
    bound: bool,
}

impl Change for ParticleOpen<'_> {
    const HANDLER: &'static str = "EWC_ParticleSave";
    const REQUIRES: Requires = Requires::Helper;

    type Prompts = NoPrompt;
    type Request = Value;
    type Reply = BindReply;
    type Plan = Bind;
    type Done = ParticleOpened;
    type Err = ParticleOpenErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<Bind, ParticleOpened>, ParticleOpenErr> {
        let inspection = evidence.inspection();
        let path = inspection
            .project_root()
            .join(self.requested)
            .canonicalize()?;
        if !path.is_file()
            || !path
                .extension()
                .is_some_and(|ext| ext.eq_ignore_ascii_case("ptc"))
        {
            return Err(ParticleOpenErr::ResourcePath);
        }
        let relative = path
            .strip_prefix(inspection.project_root())
            .ok()
            .and_then(|path| ResourceRelativePath::from_path(path).ok())
            .ok_or(ParticleOpenErr::ResourcePath)?;
        let engine_path = EnginePath::plain(&path).replace('\\', "/");
        let lookup = inspection
            .guarded_client()
            .stock()
            .get_relative_path(&engine_path)
            .await?;
        if !lookup.error_string.is_empty() {
            return Err(ParticleOpenErr::Registration(lookup.error_string));
        }
        let resource_name = lookup.rel_path.replace('\\', "/");
        let Some((guid, registered_path)) = resource_name
            .strip_prefix('{')
            .and_then(|name| name.split_once('}'))
        else {
            return Err(ParticleOpenErr::Registration(
                "expected a {GUID}path reply".into(),
            ));
        };
        if guid.len() != 16
            || !guid.bytes().all(|digit| digit.is_ascii_hexdigit())
            || guid == "0000000000000000"
            || !registered_path.eq_ignore_ascii_case(relative.as_str())
        {
            return Err(ParticleOpenErr::Registration(resource_name));
        }
        let expected_title = format!(
            "{}{}/{}",
            ParticleEditor::TITLE_PREFIX,
            inspection.project_id(),
            registered_path
        );

        let editor = observe_particle(evidence).await?;
        if editor.title() == expected_title {
            return Ok(Planned::Already(ParticleOpened::AlreadyOpen {
                resource_name,
            }));
        }
        if editor.title() != CLEAN_UNNAMED {
            return Err(ParticleOpenErr::EditorOccupied);
        }
        Ok(Planned::Send(Bind {
            resource_name,
            expected_title,
            editor,
        }))
    }

    fn request(&self, plan: &Bind, _: &Facts) -> Value {
        json!({"action": "bind", "path": &plan.resource_name})
    }

    async fn verify(
        &self,
        plan: &Bind,
        evidence: &Evidence<'_>,
        reply: Option<&BindReply>,
    ) -> Result<ParticleOpened, String> {
        if reply.is_some_and(|reply| !reply.bound) {
            return Err("the Workbench helper did not bind the requested Particle effect".into());
        }
        timeout(OBSERVATION_BUDGET, async {
            loop {
                let current = observe_particle(evidence)
                    .await
                    .map_err(|err| err.to_string())?;
                if !same_editor(&plan.editor, &current) {
                    return Err(ParticleOpenErr::EditorChanged.to_string());
                }
                if current.title() == plan.expected_title {
                    return Ok(ParticleOpened::Opened {
                        resource_name: plan.resource_name.clone(),
                    });
                }
                if current.title() != CLEAN_UNNAMED {
                    return Err(ParticleOpenErr::EditorOccupied.to_string());
                }
                sleep(Duration::from_millis(80)).await;
            }
        })
        .await
        .map_err(|_| {
            "the Particle Editor did not show the requested effect before the deadline".to_owned()
        })?
    }
}

impl WorkbenchInspection<'_> {
    /// Bind a registered loose effect without replacing a different document.
    pub async fn particle_open(
        &self,
        requested: &Path,
    ) -> Result<Outcome<ParticleOpened>, ParticleOpenErr> {
        self.change(&ParticleOpen { requested }).await
    }
}

/// The one Particle Editor window of the inspected process.
async fn observe_particle(evidence: &Evidence<'_>) -> Result<WindowSnapshot, ParticleOpenErr> {
    let windows = timeout(OBSERVATION_BUDGET, evidence.windows())
        .await
        .map_err(|_| ParticleOpenErr::ObservationDeadline)??;
    if !evidence.inspection().same_process() {
        return Err(ParticleOpenErr::EditorChanged);
    }
    let mut editors = windows
        .into_iter()
        .filter(|window| window.automation_id() == ParticleEditor::ROOT_AUTOMATION_ID);
    let editor = editors.next().ok_or(ParticleOpenErr::EditorUnavailable)?;
    if editors.next().is_some() {
        return Err(ParticleOpenErr::MultipleEditors);
    }
    if editor.runtime_id().is_empty() {
        return Err(ParticleOpenErr::EditorChanged);
    }
    Ok(editor)
}

fn same_editor(expected: &WindowSnapshot, observed: &WindowSnapshot) -> bool {
    expected.handle() == observed.handle()
        && expected.process_id() == observed.process_id()
        && expected.runtime_id() == observed.runtime_id()
}
