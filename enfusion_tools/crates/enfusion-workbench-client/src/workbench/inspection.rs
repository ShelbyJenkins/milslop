//! enfusion-workbench-client - Project inspection
//! ==============================================
//!
//! Read-only calls and script validation for a Workbench launched outside
//! this client. The endpoint proof carries process identity, not custody.

mod inventory;
mod particle;
mod resource;
mod resource_manager;
mod world;

use std::{
    fs, io,
    num::{NonZeroU16, NonZeroU32},
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

use enfusion_logistics::{
    GprojIdentity, GprojReadErr, ModId,
    launch::{
        EnginePath,
        runtime::host::{engine_processes, process_creation_time, tcp_listeners},
    },
    read_gproj_text,
};
use serde::Serialize;
use thiserror::Error;

use crate::{
    CallErr, ParticleSaveAsErr, RunningStatus, ValidateScriptsResponse, WbClient,
    primitives::projects::LocateProjectResponse,
    workbench::{
        observe_windows_once,
        workflows::{cancel_open_prompts, check_no_pending_mutation, is_workbench_prompt},
    },
};

pub use inventory::{
    EditorDocument, EditorInventory, EditorInventoryIssue, EditorInventoryTarget,
    WorkbenchEditorInventory,
};
pub(crate) use inventory::{ObservedEditorInventory, observe_workbench_editors};
pub use particle::{ParticleEditorStatus, ParticleObservationIssue};
pub use resource::ResourceRead;
pub use resource_manager::{ResourceManagerContainer, ResourceManagerInventory};
pub(crate) use world::NamedWorld;
pub use world::WorldWindow;

const PROMPT_OBSERVATION: Duration = Duration::from_secs(4);

#[derive(Debug, Error)]
pub enum InspectErr {
    #[error("Workbench inspection requires a nonzero IPv4 loopback endpoint")]
    InvalidEndpoint,
    #[error("cannot inspect the Workbench process or listener table: {0}")]
    Host(#[from] io::Error),
    #[error("cannot prove that Workbench process {pid} is still the same running process")]
    ProcessIdentity { pid: NonZeroU32 },
    #[error("Workbench process {pid} does not exclusively own IPv4 loopback port {port}")]
    ListenerOwnership { pid: NonZeroU32, port: NonZeroU16 },
    #[error("cannot resolve the expected .gproj file or its project directory")]
    ProjectPath,
    #[error("cannot resolve the expected .gproj file: {0}")]
    ProjectPathIo(#[source] io::Error),
    #[error("cannot read the expected .gproj file: {0}")]
    ProjectFile(#[from] GprojReadErr),
    #[error("the .gproj file does not declare the expected project ID '{expected}'")]
    ProjectFileId { expected: String },
    #[error(
        "Workbench process {pid} does not declare the expected .gproj in a single absolute -gproj argument"
    )]
    ProcessProject { pid: NonZeroU32 },
    #[error("project '{expected}' is absent from the loaded projects: {loaded:?}")]
    ProjectNotLoaded {
        expected: String,
        loaded: Vec<String>,
    },
    #[error("Workbench did not resolve '{expected}' to the expected project directory")]
    LoadedProjectPath { expected: String },
    #[error("an absolute resource address must name a file inside the verified project")]
    ResourcePath,
    #[error("expected a project-relative resource path or {{GUID}}path: '{0}'")]
    ResourceAddress(String),
    #[error("cannot resolve the requested resource path: {0}")]
    ResourcePathIo(#[source] io::Error),
    #[error("Workbench returned a different resource identity")]
    ResourceIdentity,
    #[error("script validation requires a positive timeout representable by the clock")]
    InvalidTimeout,
    #[error("script validation did not return within {timeout:?}")]
    ValidationTimeout { timeout: Duration },
    #[error(
        "the Workbench prompt '{title}' is open, and Workbench answers no call until it closes"
    )]
    Prompt { title: String },
    #[error(transparent)]
    Call(#[from] CallErr),
}

/// The caller-selected project, resolved independently of the Workbench.
#[derive(Clone, Debug)]
pub struct ProjectSelection {
    id: String,
    guid: Option<ModId>,
    root: PathBuf,
    file: PathBuf,
}

impl ProjectSelection {
    pub fn resolve(id: &str, file: &Path) -> Result<Self, InspectErr> {
        let file = file.canonicalize().map_err(InspectErr::ProjectPathIo)?;
        let root = file.parent().ok_or(InspectErr::ProjectPath)?.to_path_buf();
        if !file
            .extension()
            .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj"))
        {
            return Err(InspectErr::ProjectPath);
        }
        let identity = GprojIdentity::parse(&read_gproj_text(&file)?);
        if id.is_empty() || identity.id.as_deref() != Some(id) {
            return Err(InspectErr::ProjectFileId {
                expected: id.into(),
            });
        }
        Ok(Self {
            id: id.into(),
            guid: identity.guid,
            root,
            file,
        })
    }

    pub fn id(&self) -> &str {
        &self.id
    }

    pub fn prove_launch(&self, pid: NonZeroU32) -> Result<String, InspectErr> {
        let launch_project = engine_processes()?
            .into_iter()
            .find(|entry| entry.process.pid == pid && entry.process.is_workbench())
            .ok_or(InspectErr::ProcessIdentity { pid })?
            .evidence
            .and_then(|evidence| evidence.project_path())
            .ok_or(InspectErr::ProcessProject { pid })?;
        if launch_project
            .canonicalize()
            .map_err(|_| InspectErr::ProcessProject { pid })?
            != self.file
        {
            return Err(InspectErr::ProcessProject { pid });
        }
        // LocateProject's substring match needs the plain launch spelling.
        Ok(EnginePath::plain(&launch_project).replace('\\', "/"))
    }

    pub fn prove_location(&self, located: &LocateProjectResponse) -> Result<(), InspectErr> {
        if located.project_name != self.id
            || !Path::new(&located.project_path).is_absolute()
            || fs::canonicalize(&located.project_path).ok().as_ref() != Some(&self.root)
        {
            return Err(InspectErr::LoadedProjectPath {
                expected: self.id.clone(),
            });
        }
        Ok(())
    }
}

/// A snapshot of the native readiness flags and loaded project IDs.
#[derive(Debug, Serialize)]
pub struct WorkbenchStatus {
    pub workbench: RunningStatus,
    pub world_editor: RunningStatus,
    pub loaded_projects: Vec<String>,
}

/// Inspection capability for the worktree proven on a local Workbench.
/// The creating [`WbClient`] retains the endpoint configuration.
#[derive(Debug)]
pub struct WorkbenchInspection<'c> {
    client: &'c WbClient,
    pid: NonZeroU32,
    port: NonZeroU16,
    created: u64,
    project_id: String,
    project_guid: Option<ModId>,
    project_file: PathBuf,
    root: PathBuf,
}

impl WbClient {
    /// Prove the listener, process, launch project and loaded project root
    /// before using the stock API on an externally launched Workbench.
    pub async fn inspect_project(
        &self,
        pid: NonZeroU32,
        project_id: &str,
        project_file: &Path,
    ) -> Result<WorkbenchInspection<'_>, InspectErr> {
        let (inspection, project, locate_path) =
            self.inspect_project_host(pid, project_id, project_file)?;
        // Seen from another desktop, a prompt cannot be told from none.
        if let Ok(windows) = observe_windows_once(pid, PROMPT_OBSERVATION).await
            && let Some(prompt) = windows.iter().find(|window| is_workbench_prompt(window))
        {
            return Err(InspectErr::Prompt {
                title: prompt.title().to_owned(),
            });
        }
        inspection
            .prove_loaded_project(&project, &locate_path)
            .await?;
        Ok(inspection)
    }

    /// Admit a change: refuse a pending editor save after verifying the host
    /// identity, then cancel open prompts. Both precede the potentially
    /// blocked NET API.
    pub async fn inspect_project_for_change(
        &self,
        pid: NonZeroU32,
        project_id: &str,
        project_file: &Path,
    ) -> Result<WorkbenchInspection<'_>, ParticleSaveAsErr> {
        let (inspection, project, locate_path) =
            self.inspect_project_host(pid, project_id, project_file)?;
        check_no_pending_mutation(inspection.pid, inspection.created)?;
        cancel_open_prompts(inspection.pid, inspection.created).await?;
        inspection
            .prove_loaded_project(&project, &locate_path)
            .await?;
        Ok(inspection)
    }

    pub(crate) fn inspect_project_host(
        &self,
        pid: NonZeroU32,
        project_id: &str,
        project_file: &Path,
    ) -> Result<(WorkbenchInspection<'_>, ProjectSelection, String), InspectErr> {
        if self.host() != Self::DEFAULT_HOST {
            return Err(InspectErr::InvalidEndpoint);
        }
        let port = NonZeroU16::new(self.port()).ok_or(InspectErr::InvalidEndpoint)?;
        let project = ProjectSelection::resolve(project_id, project_file)?;
        let created = process_creation_time(pid).ok_or(InspectErr::ProcessIdentity { pid })?;
        let locate_path = project.prove_launch(pid)?;
        let inspection = WorkbenchInspection {
            client: self,
            pid,
            port,
            created,
            project_id: project.id.clone(),
            project_guid: project.guid,
            project_file: project.file.clone(),
            root: project.root.clone(),
        };
        inspection.check_endpoint()?;
        Ok((inspection, project, locate_path))
    }
}

impl WorkbenchInspection<'_> {
    async fn prove_loaded_project(
        &self,
        project: &ProjectSelection,
        locate_path: &str,
    ) -> Result<(), InspectErr> {
        self.loaded_projects().await?;
        let located = self
            .checked(self.guarded_client().stock().locate_project(locate_path))
            .await?
            .map_err(InspectErr::Call)?;
        project.prove_location(&located)
    }

    pub(in crate::workbench) fn guarded_client(&self) -> WbClient {
        self.client
            .for_inspected_process(self.port, self.pid, self.created)
    }

    pub(crate) fn same_process(&self) -> bool {
        super::runs_as_created(self.pid, self.created)
    }

    pub(crate) fn project_root(&self) -> &Path {
        &self.root
    }

    pub(crate) fn project_id(&self) -> &str {
        &self.project_id
    }

    pub(crate) fn project_file(&self) -> &Path {
        &self.project_file
    }

    pub(crate) const fn project_guid(&self) -> Option<ModId> {
        self.project_guid
    }

    pub(crate) const fn process_id(&self) -> NonZeroU32 {
        self.pid
    }

    pub(super) const fn net_api_port(&self) -> NonZeroU16 {
        self.port
    }

    pub(crate) const fn process_creation(&self) -> u64 {
        self.created
    }

    /// Inspect application readiness, World Editor readiness and project IDs.
    pub async fn status(&self) -> Result<WorkbenchStatus, InspectErr> {
        let guarded = self.guarded_client();
        let native = guarded.native();
        let workbench = self.checked(native.is_workbench_running()).await??;
        let world_editor = self.checked(native.is_world_editor_running()).await??;
        let loaded_projects = self.loaded_projects().await?;
        Ok(WorkbenchStatus {
            workbench,
            world_editor,
            loaded_projects,
        })
    }

    /// Compile saved scripts with the native validator and bound the wait for its reply.
    pub async fn validate_scripts(
        &self,
        configuration: &str,
        timeout: Duration,
    ) -> Result<ValidateScriptsResponse, InspectErr> {
        if timeout.is_zero() || Instant::now().checked_add(timeout).is_none() {
            return Err(InspectErr::InvalidTimeout);
        }
        self.loaded_projects().await?;
        let guarded = self.guarded_client();
        let native = guarded.native();
        let call = native.validate_scripts_with_timeout(configuration, Some(timeout));
        self.checked(tokio::time::timeout(timeout, call))
            .await?
            .map_err(|_| InspectErr::ValidationTimeout { timeout })?
            .map_err(Into::into)
    }

    pub(crate) async fn loaded_projects(&self) -> Result<Vec<String>, InspectErr> {
        let guarded = self.guarded_client();
        let projects = self
            .checked(guarded.stock().get_loaded_projects())
            .await??
            .loaded_projects;
        if !projects.contains(&self.project_id) {
            return Err(InspectErr::ProjectNotLoaded {
                expected: self.project_id.clone(),
                loaded: projects,
            });
        }
        Ok(projects)
    }

    async fn checked<T>(&self, call: impl Future<Output = T>) -> Result<T, InspectErr> {
        self.check_endpoint()?;
        let result = call.await;
        self.check_endpoint()?;
        Ok(result)
    }

    pub(crate) fn check_endpoint(&self) -> Result<(), InspectErr> {
        if !self.same_process() {
            return Err(InspectErr::ProcessIdentity { pid: self.pid });
        }
        let listeners = tcp_listeners()?;
        let mut matching = listeners
            .iter()
            .filter(|listener| {
                listener.port == self.port && !listener.v6 && listener.loopback_reachable
            })
            .peekable();
        if matching.peek().is_none() || matching.any(|listener| listener.pid != Some(self.pid)) {
            return Err(InspectErr::ListenerOwnership {
                pid: self.pid,
                port: self.port,
            });
        }
        if !self.same_process() {
            return Err(InspectErr::ProcessIdentity { pid: self.pid });
        }
        Ok(())
    }
}
