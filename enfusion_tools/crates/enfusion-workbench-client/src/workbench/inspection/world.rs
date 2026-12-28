//! Bind a captured World Editor window to its registered project resource.

use std::{
    io,
    path::{Path, PathBuf},
    time::Instant,
};

use enfusion_logistics::{launch::EnginePath, resource::ResourceRelativePath};
use serde::Deserialize;
use thiserror::Error;
use tokio::{fs, time::timeout_at};

use crate::{
    CallErr, WindowObservationErr, WindowSnapshot, WorkbenchUia,
    primitives::{WbPing, WorldBindingResponse},
};

use super::{InspectErr, WorkbenchInspection, inventory::RESOURCE_MANAGER_ROOT};

const ROOT_ID: &str = crate::primitives::uia::editors::WorldEditor::ROOT_AUTOMATION_ID;
const ROOT_CLASS: &str = "WorldEditorQt";
const TITLE_PREFIX: &str = "World Editor - ";

#[derive(Debug, Error)]
pub enum NamedWorldObservationErr {
    #[error("the deadline elapsed while {stage} for the named World Editor document")]
    Deadline { stage: &'static str },
    #[error("the captured World Editor is unavailable, ambiguous, or changed")]
    WindowChanged,
    #[error("the helper did not report a named World Editor document in edit mode")]
    BindingUnavailable,
    #[error("the World Editor binding or helper generation changed during observation")]
    BindingChanged,
    #[error("World Editor binding '{binding}' does not identify a .ent in the selected project")]
    BindingPath { binding: String },
    #[error("the World Editor title '{observed}' does not match binding '{binding}'")]
    Title { observed: String, binding: String },
    #[error("could not inspect the bound world at '{path}': {source}")]
    PathIo {
        path: String,
        #[source]
        source: io::Error,
    },
    #[error("Workbench could not prove registration for world '{binding}': {reason}")]
    Registration { binding: String, reason: String },
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    Call(#[from] CallErr),
    #[error(transparent)]
    Window(#[from] WindowObservationErr),
}

#[derive(Debug)]
pub struct NamedWorld {
    binding: WorldBindingResponse,
    canonical_path: PathBuf,
    resource_name: String,
    dirty: bool,
    ping: WbPing,
}

impl NamedWorld {
    pub const fn world_binding(&self) -> &WorldBindingResponse {
        &self.binding
    }

    pub const fn helper_ping(&self) -> &WbPing {
        &self.ping
    }

    pub fn canonical_path(&self) -> &Path {
        &self.canonical_path
    }

    pub fn resource_name(&self) -> &str {
        &self.resource_name
    }

    pub const fn is_dirty(&self) -> bool {
        self.dirty
    }
}

/// What the observed windows show for one project-relative world.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WorldWindow {
    /// The sole World Editor window names the world.
    Shown {
        dirty: bool,
    },
    /// The Resource Manager is listed and no World Editor window is.
    Closed,
    Unclear,
}

impl WorldWindow {
    pub fn observe(windows: &[WindowSnapshot], project_id: &str, relative: &str) -> Self {
        let mut roots = windows
            .iter()
            .filter(|window| window.automation_id() == ROOT_ID);
        let window = match (roots.next(), roots.next()) {
            (Some(window), None) => window,
            // An empty enumeration on another desktop cannot prove closure.
            (None, _)
                if windows
                    .iter()
                    .any(|window| window.automation_id() == RESOURCE_MANAGER_ROOT) =>
            {
                return Self::Closed;
            }
            _ => return Self::Unclear,
        };
        let title = window.title();
        let (title, dirty) = title
            .strip_suffix('*')
            .map_or((title, false), |title| (title, true));
        let names_world = title
            .strip_prefix(TITLE_PREFIX)
            .and_then(|label| label.strip_prefix(project_id))
            .and_then(|label| label.strip_prefix('/'))
            .is_some_and(|shown| shown.eq_ignore_ascii_case(relative));
        if names_world {
            Self::Shown { dirty }
        } else {
            Self::Unclear
        }
    }
}

impl WorkbenchInspection<'_> {
    pub(crate) async fn observe_named_world(
        &self,
        uia: &WorkbenchUia,
        window: &WindowSnapshot,
        deadline: Instant,
    ) -> Result<NamedWorld, NamedWorldObservationErr> {
        use NamedWorldObservationErr as Err;

        if uia.process_id() != self.pid
            || window.process_id() != self.pid
            || window.automation_id() != ROOT_ID
            || window.class_name() != ROOT_CLASS
            || window.framework_id() != "Qt"
            || window.owner().is_some()
            || !window.enabled()
            || window.runtime_id().is_empty()
        {
            return Err(Err::WindowChanged);
        }
        if Instant::now() >= deadline {
            return Err(Err::Deadline {
                stage: "starting observation",
            });
        }

        let mut stage = "checking the original editor window";
        let observed = timeout_at(deadline.into(), async {
            require_same_world_window(uia, window).await?;
            stage = "verifying the loaded project";
            self.loaded_projects().await?;
            let client = self.guarded_client();
            let helper = client.helper();
            stage = "reading the helper generation";
            let ping = WbPing::try_ping(&client).await?;
            stage = "reading the native World binding";
            let binding: NamedWorldBinding = helper.call_unverified("EWC_WorldBinding", ()).await?;
            if ping.mode() != "edit" || !binding.is_named_world_in_edit_mode() {
                return Err(Err::BindingUnavailable);
            }
            let native = &binding.editor_world_path;
            let invalid_path = || Err::BindingPath {
                binding: native.clone(),
            };
            let relative = binding
                .project_relative(self.project_id())
                .ok_or_else(invalid_path)?;
            let title = window.title();
            let (title, dirty) = title
                .strip_suffix('*')
                .map_or((title, false), |title| (title, true));
            if title != format!("{TITLE_PREFIX}{}/{}", self.project_id(), relative.as_str()) {
                return Err(Err::Title {
                    observed: window.title().into(),
                    binding: native.clone(),
                });
            }

            stage = "resolving the bound world on disk";
            let canonical = binding.canonical_path(&self.root, &relative).await?;

            let wire = EnginePath::plain(&canonical).replace('\\', "/");
            stage = "verifying the registered World resource";
            let lookup = client.stock().get_relative_path(&wire).await?;
            let resource_name = lookup.rel_path.replace('\\', "/");
            if !lookup.error_string.is_empty()
                || !registered_path(&resource_name)
                    .is_some_and(|path| path.eq_ignore_ascii_case(relative.as_str()))
            {
                return Err(Err::Registration {
                    binding: native.clone(),
                    reason: if lookup.error_string.is_empty() {
                        resource_name
                    } else {
                        lookup.error_string
                    },
                });
            }

            stage = "rechecking the native World binding";
            let current_binding: NamedWorldBinding =
                helper.call_unverified("EWC_WorldBinding", ()).await?;
            stage = "rechecking the helper generation";
            let current_ping = WbPing::try_ping(&client).await?;
            if current_binding != binding
                || current_ping.runtime_generation() != ping.runtime_generation()
                || current_ping.helper_source_tag() != ping.helper_source_tag()
                || current_ping.mode() != ping.mode()
            {
                return Err(Err::BindingChanged);
            }
            stage = "rechecking the original editor window";
            self.checked(require_same_world_window(uia, window))
                .await??;
            Ok(NamedWorld {
                binding: binding.into(),
                canonical_path: canonical,
                resource_name,
                dirty,
                ping: current_ping,
            })
        })
        .await
        .map_err(|_| Err::Deadline { stage })?;

        if Instant::now() >= deadline {
            return Err(Err::Deadline { stage });
        }
        observed
    }
}

#[derive(Debug, Eq, PartialEq, Deserialize)]
#[serde(rename_all = "camelCase")]
struct NamedWorldBinding {
    editor_world_path: String,
    game_world_file: String,
    #[serde(with = "crate::IntBool")]
    has_world_editor: bool,
    #[serde(with = "crate::IntBool")]
    has_api: bool,
    #[serde(with = "crate::IntBool")]
    has_world: bool,
    #[serde(with = "crate::IntBool")]
    has_game: bool,
    #[serde(with = "crate::IntBool")]
    in_play_mode: bool,
    #[serde(with = "crate::IntBool")]
    is_prefab_edit_mode: bool,
}

impl NamedWorldBinding {
    const fn is_named_world_in_edit_mode(&self) -> bool {
        self.has_world_editor
            && self.has_api
            && self.has_world
            && self.has_game
            && !self.in_play_mode
            && !self.is_prefab_edit_mode
            && !self.editor_world_path.is_empty()
    }

    fn project_relative(&self, expected_project: &str) -> Option<ResourceRelativePath> {
        let (project, path) = self.editor_world_path.strip_prefix('$')?.split_once(':')?;
        if project != expected_project {
            return None;
        }
        let path = ResourceRelativePath::new(path.replace('\\', "/")).ok()?;
        path.as_path()
            .extension()
            .is_some_and(|extension| extension.eq_ignore_ascii_case("ent"))
            .then_some(path)
    }

    async fn canonical_path(
        &self,
        root: &Path,
        relative: &ResourceRelativePath,
    ) -> Result<PathBuf, NamedWorldObservationErr> {
        let requested = root.join(relative.as_path());
        let path_io = |source| NamedWorldObservationErr::PathIo {
            path: EnginePath::plain(&requested),
            source,
        };
        let canonical = fs::canonicalize(&requested).await.map_err(path_io)?;
        let observed = canonical
            .strip_prefix(root)
            .ok()
            .and_then(|path| ResourceRelativePath::from_path(path).ok());
        if observed.is_some_and(|path| path.as_str().eq_ignore_ascii_case(relative.as_str()))
            && fs::metadata(&canonical).await.map_err(path_io)?.is_file()
        {
            Ok(canonical)
        } else {
            Err(NamedWorldObservationErr::BindingPath {
                binding: self.editor_world_path.clone(),
            })
        }
    }
}

impl From<NamedWorldBinding> for WorldBindingResponse {
    fn from(binding: NamedWorldBinding) -> Self {
        let NamedWorldBinding {
            editor_world_path,
            game_world_file,
            has_world_editor,
            has_api,
            has_world,
            has_game,
            in_play_mode,
            is_prefab_edit_mode,
        } = binding;
        Self {
            editor_world_path,
            game_world_file,
            is_prefab_edit_mode,
            has_world_editor,
            has_api,
            has_world,
            has_game,
            in_play_mode,
        }
    }
}

async fn require_same_world_window(
    uia: &WorkbenchUia,
    expected: &WindowSnapshot,
) -> Result<(), NamedWorldObservationErr> {
    let current = uia.observe_windows().await?;
    let mut worlds = current
        .iter()
        .filter(|window| window.automation_id() == ROOT_ID);
    if worlds.next() != Some(expected) || worlds.next().is_some() {
        return Err(NamedWorldObservationErr::WindowChanged);
    }
    Ok(())
}

fn registered_path(resource_name: &str) -> Option<&str> {
    let (guid, path) = resource_name.strip_prefix('{')?.split_once('}')?;
    (guid.len() == 16
        && guid != "0000000000000000"
        && guid.bytes().all(|byte| byte.is_ascii_hexdigit()))
    .then_some(path)
}
