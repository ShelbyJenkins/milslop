//! enfusion-workbench-client - Register project resources
//! ======================================================
//!
//! Admit loose source files in one Workbench call and verify each one's new
//! metadata and registry entry.

use std::{
    collections::BTreeSet,
    fmt::Write as _,
    fs::{self, File, OpenOptions},
    io::{self, Read},
    num::NonZeroI64,
    os::windows::fs::OpenOptionsExt,
    path::{Component, Path, PathBuf},
    time::{Duration, Instant, SystemTime},
};

use enfusion_logistics::{
    launch::{EnginePath, arguments::path::LaunchPath},
    resource::ResourceRelativePath,
};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use thiserror::Error;

use super::resource_file::{is_reparse, metadata_resource_name, resource_name_parts};
use crate::{
    CallErr, InspectErr, WorkbenchInspection,
    primitives::uia::modals::PromptAnswer,
    workbench::operation::{
        AnswersPrompt, Change, ChangeErr, Evidence, Facts, Outcome, Planned, PromptPolicy, Requires,
    },
};

/// Sources Workbench builds into a `.edds` texture beside them.
const TEXTURE_SOURCES: [&str; 6] = ["png", "dds", "tga", "tif", "hdr", "jpg"];

#[derive(Debug, Error)]
pub enum RegisterResourceErr {
    #[error(transparent)]
    Change(#[from] ChangeErr),
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    Connection(#[from] CallErr),
    #[error("the resource operation requires a valid GUID in the selected project file")]
    ProjectGuid,
    #[error(transparent)]
    Source(#[from] ResourceSourceErr),
}

/// Why a source was not sent to Workbench.
#[derive(Debug, Error)]
pub enum ResourceSourceErr {
    #[error("expected a regular project resource inside the selected project at '{path}'", path = EnginePath::plain(.path))]
    InvalidPath { path: PathBuf },
    #[error("expected {expected} at '{path}'", path = EnginePath::plain(.path))]
    UnsupportedSource {
        path: PathBuf,
        expected: &'static str,
    },
    #[error("could not inspect '{path}': {source}", path = EnginePath::plain(.path))]
    Io {
        path: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("the source '{path}' is empty", path = EnginePath::plain(.path))]
    EmptySource { path: PathBuf },
    #[error("the metadata path '{path}' is already occupied", path = EnginePath::plain(.path))]
    ExistingMetadata { path: PathBuf },
    #[error("the resource output '{path}' is already occupied", path = EnginePath::plain(.path))]
    ExistingOutput { path: PathBuf },
    #[error("the request already names '{path}'", path = EnginePath::plain(.path))]
    Duplicate { path: PathBuf },
}

impl ResourceSourceErr {
    const fn code(&self) -> &'static str {
        match self {
            Self::InvalidPath { .. } => "invalid-path",
            Self::UnsupportedSource { .. } => "unsupported-resource-path",
            Self::Io { .. } => "unreadable",
            Self::EmptySource { .. } => "empty-source",
            Self::ExistingMetadata { .. } => "metadata-exists",
            Self::ExistingOutput { .. } => "output-exists",
            Self::Duplicate { .. } => "duplicate-path",
        }
    }
}

/// The resource names Workbench now reads the sources under, in request order.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ResourceRegistered {
    Registered {
        resources: Vec<String>,
    },
    Incomplete {
        resources: Vec<String>,
        failed: Vec<UnregisteredSource>,
    },
}

impl ResourceRegistered {
    fn new(results: impl IntoIterator<Item = Result<String, UnregisteredSource>>) -> Self {
        let mut resources = Vec::new();
        let mut failed = Vec::new();
        for result in results {
            match result {
                Ok(resource) => resources.push(resource),
                Err(source) => failed.push(source),
            }
        }
        if failed.is_empty() {
            Self::Registered { resources }
        } else {
            Self::Incomplete { resources, failed }
        }
    }
}

/// A requested source that Workbench does not read as a new resource.
#[derive(Clone, Debug, Serialize)]
pub struct UnregisteredSource {
    /// The path as requested.
    path: String,
    code: String,
    message: String,
}

impl UnregisteredSource {
    fn new(path: &str, code: &str, message: String) -> Self {
        Self {
            path: path.to_owned(),
            code: code.to_owned(),
            message,
        }
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
#[expect(
    clippy::struct_field_names,
    reason = "these field names are the helper request schema"
)]
pub struct ProjectBinding {
    expected_runtime_generation: NonZeroI64,
    expected_project_id: String,
    expected_project_guid: String,
    expected_project_file: String,
}

impl ProjectBinding {
    pub fn new(project_guid: &str, facts: &Facts) -> Self {
        Self {
            expected_runtime_generation: facts.generation(),
            expected_project_id: facts.project_id().to_owned(),
            expected_project_guid: project_guid.to_owned(),
            expected_project_file: facts.project_file().to_owned(),
        }
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct RegisterRequest {
    #[serde(flatten)]
    binding: ProjectBinding,
    relative_paths: Vec<String>,
    resource_paths: Vec<String>,
}

#[derive(Deserialize)]
struct RegisterReply {
    registrations: Vec<SourceReply>,
}

/// `code` and `message` describe a registration the Resource Manager did
/// not complete.
#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct SourceReply {
    status: ReplyStatus,
    code: String,
    message: String,
    resource_name: String,
}

impl SourceReply {
    /// The helper passed the source to the Resource Manager.
    fn dispatched(&self) -> bool {
        self.status == ReplyStatus::Ok
    }
}

#[derive(Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
enum ReplyStatus {
    Ok,
    Error,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum SourceKind {
    Material,
    Model,
    Texture,
    Other,
}

impl SourceKind {
    /// The extension of the resource Workbench builds beside the source.
    const fn output_extension(self) -> Option<&'static str> {
        match self {
            Self::Model => Some("xob"),
            Self::Texture => Some("edds"),
            Self::Material | Self::Other => None,
        }
    }
}

#[derive(Clone)]
pub struct ResourceSource {
    pub kind: SourceKind,
    resource_relative: String,
    pub path: PathBuf,
    pub relative: String,
    sidecar: PathBuf,
    pub absolute_wire: String,
}

struct Batch {
    sources: Vec<Requested>,
    /// How long the call, and then the wait for its results, may take.
    timeout: Duration,
}

struct Requested {
    /// The path as the caller wrote it.
    path: String,
    source: Result<ResourceSource, ResourceSourceErr>,
}

/// Each requested source as it was before the request, in request order.
struct Registration {
    project_guid: String,
    sources: Vec<Result<HeldSource, UnregisteredSource>>,
}

/// A source sent to Workbench. The open file keeps it in place.
struct HeldSource {
    requested: String,
    source: ResourceSource,
    digest: [u8; 32],
    /// The model's Data folder before the import.
    materials: BTreeSet<PathBuf>,
    _file: File,
}

impl WorkbenchInspection<'_> {
    /// Register loose project sources in one Workbench call. Models and
    /// textures are imported with Workbench's default settings. Results that
    /// take longer than `timeout` are reported unresolved.
    ///
    /// # Panics
    ///
    /// When `paths` is empty.
    pub async fn register_resources(
        &self,
        paths: &[PathBuf],
        timeout: Duration,
    ) -> Result<Outcome<ResourceRegistered>, RegisterResourceErr> {
        assert!(!paths.is_empty(), "registration needs at least one source");
        let mut seen = BTreeSet::new();
        let sources = paths
            .iter()
            .map(|requested| Requested {
                path: EnginePath::plain(requested),
                source: ResourceSource::resolve(self.project_root(), requested).and_then(
                    |source| {
                        if seen.insert(source.path.clone()) {
                            Ok(source)
                        } else {
                            Err(ResourceSourceErr::Duplicate {
                                path: requested.clone(),
                            })
                        }
                    },
                ),
            })
            .collect();
        self.change(&Batch { sources, timeout }).await
    }
}

impl ResourceSource {
    pub fn resolve(root: &Path, requested: &Path) -> Result<Self, ResourceSourceErr> {
        let invalid = || ResourceSourceErr::InvalidPath {
            path: requested.into(),
        };
        let plain = EnginePath::plain(requested);
        if requested.as_os_str().is_empty()
            || plain.ends_with(['\\', '/'])
            || requested.components().any(|component| {
                matches!(component, Component::ParentDir | Component::CurDir)
                    || (!requested.is_absolute() && !matches!(component, Component::Normal(_)))
            })
        {
            return Err(invalid());
        }
        LaunchPath::parse_windows("resource source path", &plain).map_err(|_| invalid())?;
        let absolute = root.join(requested);
        let path = absolute
            .canonicalize()
            .map_err(|source| at_path(&absolute, source))?;
        let relative = path
            .strip_prefix(root)
            .ok()
            .and_then(|relative| ResourceRelativePath::from_path(relative).ok())
            .ok_or_else(invalid)?;
        let extension = path
            .extension()
            .and_then(|value| value.to_str())
            .unwrap_or_default()
            .to_ascii_lowercase();
        let kind = match extension.as_str() {
            "" | "meta" => {
                return Err(ResourceSourceErr::UnsupportedSource {
                    path: requested.into(),
                    expected: "a resource source with a file extension",
                });
            }
            "emat" => SourceKind::Material,
            "fbx" => SourceKind::Model,
            texture if TEXTURE_SOURCES.contains(&texture) => SourceKind::Texture,
            _ => SourceKind::Other,
        };
        let metadata =
            fs::symlink_metadata(&absolute).map_err(|source| at_path(&absolute, source))?;
        if !metadata.is_file() || is_reparse(&metadata) {
            return Err(invalid());
        }
        let relative = relative.as_str().to_owned();
        let resource_relative = kind.output_extension().map_or_else(
            || relative.clone(),
            |extension| {
                Path::new(&relative)
                    .with_extension(extension)
                    .to_string_lossy()
                    .into_owned()
            },
        );
        let sidecar = root.join(format!("{resource_relative}.meta"));
        Ok(Self {
            absolute_wire: EnginePath::plain(&path).replace('\\', "/"),
            path,
            kind,
            relative,
            resource_relative,
            sidecar,
        })
    }

    /// The resource Workbench builds from the source, when it is another file.
    pub fn output(&self) -> Option<PathBuf> {
        self.kind
            .output_extension()
            .map(|extension| self.path.with_extension(extension))
    }

    fn hold(&self, requested: &str) -> Result<HeldSource, ResourceSourceErr> {
        self.require_new_outputs()?;
        let materials = if self.kind == SourceKind::Model {
            self.material_files()?
        } else {
            BTreeSet::new()
        };
        let mut file = open_regular(&self.path)?;
        let digest = source_digest(&self.path, &mut file)?;
        self.require_new_outputs()?;
        Ok(HeldSource {
            requested: requested.to_owned(),
            source: self.clone(),
            digest,
            materials,
            _file: file,
        })
    }

    fn require_new_outputs(&self) -> Result<(), ResourceSourceErr> {
        let check = |path: &Path, occupied| match fs::symlink_metadata(path) {
            Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(()),
            Err(source) => Err(at_path(path, source)),
            Ok(_) => Err(occupied),
        };
        check(
            &self.sidecar,
            ResourceSourceErr::ExistingMetadata {
                path: self.sidecar.clone(),
            },
        )?;
        let intermediate =
            (self.kind == SourceKind::Model).then(|| self.path.with_extension("txo"));
        for path in self.output().into_iter().chain(intermediate) {
            check(
                &path,
                ResourceSourceErr::ExistingOutput { path: path.clone() },
            )?;
        }
        Ok(())
    }

    fn material_files(&self) -> Result<BTreeSet<PathBuf>, ResourceSourceErr> {
        let dir = self.path.with_file_name("Data");
        match fs::read_dir(&dir) {
            Ok(entries) => entries
                .map(|entry| {
                    entry
                        .map(|entry| entry.path())
                        .map_err(|err| at_path(&dir, err))
                })
                .collect(),
            Err(err) if err.kind() == io::ErrorKind::NotFound => Ok(BTreeSet::new()),
            Err(err) => Err(at_path(&dir, err)),
        }
    }

    /// The files a failed registration left, which stop another attempt.
    fn leftovers(&self, materials: &BTreeSet<PathBuf>) -> String {
        let mut found = String::new();
        let intermediate =
            (self.kind == SourceKind::Model).then(|| self.path.with_extension("txo"));
        for path in [Some(self.sidecar.clone()), self.output(), intermediate]
            .into_iter()
            .flatten()
            .filter(|path| path.is_file())
        {
            let _ = write!(found, ". Found '{}'", EnginePath::plain(&path));
        }
        if self.kind == SourceKind::Model {
            match self.material_files() {
                Ok(after) => {
                    for path in after.difference(materials) {
                        let _ = write!(found, ". Found '{}'", EnginePath::plain(path));
                    }
                }
                Err(error) => {
                    let _ = write!(found, ". {error}");
                }
            }
        }
        found
    }

    pub fn metadata_name(&self) -> Result<String, String> {
        const METADATA_LIMIT: u64 = 1024 * 1024;
        let file = open_regular(&self.sidecar).map_err(|err| err.to_string())?;
        if file
            .metadata()
            .map_err(|err| at_path(&self.sidecar, err).to_string())?
            .len()
            > METADATA_LIMIT
        {
            return Err(format!(
                "metadata exceeds 1 MiB at '{}'",
                EnginePath::plain(&self.sidecar)
            ));
        }
        let mut meta = String::new();
        file.take(METADATA_LIMIT)
            .read_to_string(&mut meta)
            .map_err(|err| at_path(&self.sidecar, err).to_string())?;
        metadata_resource_name(&meta)
            .filter(|name| {
                resource_name_parts(name).is_some_and(|(_, path)| {
                    path.replace('\\', "/")
                        .eq_ignore_ascii_case(&self.resource_relative)
                })
            })
            .map(|name| name.replace('\\', "/"))
            .ok_or_else(|| format!("the sidecar does not identify '{}'", self.resource_relative))
    }

    /// When Workbench last wrote the built resource. An absent or empty file
    /// has no time.
    pub fn output_stamp(&self) -> Result<Option<SystemTime>, ResourceSourceErr> {
        let Some(output) = self.output() else {
            return Ok(None);
        };
        match open_regular(&output) {
            Ok(file) => {
                let metadata = file.metadata().map_err(|err| at_path(&output, err))?;
                if metadata.len() == 0 {
                    return Ok(None);
                }
                metadata
                    .modified()
                    .map(Some)
                    .map_err(|err| at_path(&output, err))
            }
            Err(ResourceSourceErr::Io { source, .. })
                if source.kind() == io::ErrorKind::NotFound =>
            {
                Ok(None)
            }
            Err(err) => Err(err),
        }
    }

    /// Why the built resource was not written at a time other than `before`.
    /// `notices` counts the failed builds Workbench reported meanwhile.
    pub fn output_failure(&self, before: Option<SystemTime>, notices: usize) -> Option<String> {
        let output = EnginePath::plain(&self.output()?);
        match self.output_stamp() {
            Ok(Some(stamp)) if Some(stamp) != before => None,
            Ok(_) if notices > 0 => Some(format!(
                "Workbench reported 'Reimport failed!' and did not write '{output}'"
            )),
            Ok(_) => Some(format!("Workbench did not write '{output}' in time")),
            Err(err) => Some(err.to_string()),
        }
    }

    /// Wait until Workbench writes each built resource at a time other than
    /// its `before`, until each one still missing is matched by a closed
    /// "Reimport failed!" notice, or for `budget`. Returns the number of
    /// notices closed.
    pub async fn wait_for_outputs(
        outputs: &[(&Self, Option<SystemTime>)],
        evidence: &Evidence<'_>,
        budget: Duration,
    ) -> Result<usize, String> {
        let started = Instant::now();
        debug_assert!(outputs.iter().all(|(source, _)| source.output().is_some()));
        let failed = PromptAnswer {
            title: "Reimport resource",
            text: "Reimport failed!".into(),
            button: "OK",
        };
        let mut notices = 0;
        loop {
            // Workbench holds a resource while it writes it, which reads as missing.
            let missing = outputs
                .iter()
                .filter(|(source, before)| {
                    !matches!(source.output_stamp(), Ok(Some(stamp)) if Some(stamp) != *before)
                })
                .count();
            if missing <= notices || started.elapsed() >= budget {
                return Ok(notices);
            }
            match evidence.answer(&failed).await {
                Ok(true) => notices = notices.saturating_add(1),
                Ok(false) => tokio::time::sleep(Duration::from_millis(100)).await,
                Err(err) => {
                    return Err(format!("Workbench reported 'Reimport failed!', and {err}"));
                }
            }
        }
    }
}

impl Requested {
    fn hold(&self, editors_observed: bool) -> Result<HeldSource, UnregisteredSource> {
        let fail = |err: &ResourceSourceErr| {
            UnregisteredSource::new(&self.path, err.code(), err.to_string())
        };
        let source = self.source.as_ref().map_err(fail)?;
        if source.kind == SourceKind::Material && !editors_observed {
            return Err(UnregisteredSource::new(
                &self.path,
                "editors-unverified",
                "Workbench did not establish an editor inventory".into(),
            ));
        }
        source.hold(&self.path).map_err(|err| fail(&err))
    }
}

impl Registration {
    fn held(&self) -> impl Iterator<Item = &HeldSource> + Clone {
        self.sources
            .iter()
            .filter_map(|source| source.as_ref().ok())
    }
}

impl HeldSource {
    /// The resource name Workbench reads the source under.
    async fn verify(
        &self,
        reply: Option<&SourceReply>,
        notices: usize,
        evidence: &Evidence<'_>,
    ) -> Result<String, UnregisteredSource> {
        if let Some(reply) = reply
            && !reply.dispatched()
        {
            return Err(UnregisteredSource::new(
                &self.requested,
                &reply.code,
                reply.message.clone(),
            ));
        }
        self.check(reply, notices, evidence)
            .await
            .map_err(|(code, mut message)| {
                message.push_str(&self.source.leftovers(&self.materials));
                UnregisteredSource::new(&self.requested, &code, message)
            })
    }

    async fn check(
        &self,
        reply: Option<&SourceReply>,
        notices: usize,
        evidence: &Evidence<'_>,
    ) -> Result<String, (String, String)> {
        let unresolved = |message: String| ("unresolved".to_owned(), message);
        let source = &self.source;
        let name = source.metadata_name().map_err(|err| match reply {
            Some(reply) if !reply.code.is_empty() => (reply.code.clone(), reply.message.clone()),
            _ => unresolved(err),
        })?;
        if let Some(failure) = source.output_failure(None, notices) {
            return Err(unresolved(failure));
        }
        let same = |other: &str| other.replace('\\', "/").eq_ignore_ascii_case(&name);
        if let Some(reply) = reply
            && !reply.resource_name.is_empty()
            && !same(&reply.resource_name)
        {
            return Err(unresolved(
                "the helper and sidecar disagree on the resource identity".into(),
            ));
        }
        let registered = evidence
            .inspection()
            .guarded_client()
            .stock()
            .get_relative_path(&source.absolute_wire)
            .await
            .map_err(|err| unresolved(err.to_string()))?;
        if !same(&registered.rel_path) {
            return Err(unresolved(
                "Workbench does not read the source under its sidecar's resource name".into(),
            ));
        }
        let after = source_digest(
            &source.path,
            &mut open_regular(&source.path).map_err(|err| unresolved(err.to_string()))?,
        )
        .map_err(|err| unresolved(err.to_string()))?;
        if after != self.digest {
            return Err(unresolved(
                "the source bytes changed during registration".into(),
            ));
        }
        Ok(name)
    }
}

impl PromptPolicy<Batch> for AnswersPrompt {
    /// Workbench asks whether each FBX is a model or an animation.
    fn answers(batch: &Batch) -> Vec<PromptAnswer> {
        batch
            .sources
            .iter()
            .filter_map(|requested| requested.source.as_ref().ok())
            .filter(|source| source.kind == SourceKind::Model)
            .map(|source| PromptAnswer {
                title: "Register Resource File(s)",
                text: format!(
                    "File {} is ambiguous. Do you want to register it as a model or as an animation?",
                    source.absolute_wire
                ),
                button: "as Model",
            })
            .collect()
    }
}

impl Change for Batch {
    const HANDLER: &'static str = "EWC_ResourceRegister";
    const REQUIRES: Requires = Requires::Editing;

    type Prompts = AnswersPrompt;
    type Request = RegisterRequest;
    type Reply = RegisterReply;
    type Plan = Registration;
    type Done = ResourceRegistered;
    type Err = RegisterResourceErr;

    fn call_budget(&self) -> Option<Duration> {
        Some(self.timeout)
    }

    /// The wait for builds ends after `timeout`. The checks after it get as
    /// long again.
    fn verify_budget(&self) -> Duration {
        self.timeout.saturating_mul(2)
    }

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<Registration, ResourceRegistered>, RegisterResourceErr> {
        let inspection = evidence.inspection();
        let project_guid = inspection
            .project_guid()
            .ok_or(RegisterResourceErr::ProjectGuid)?
            .to_string();
        let materials = self.sources.iter().any(|requested| {
            matches!(&requested.source, Ok(source) if source.kind == SourceKind::Material)
        });
        let editors_observed = !materials
            || inspection
                .workbench_editor_inventory()
                .await?
                .all_editors_observed();
        let sources: Vec<_> = self
            .sources
            .iter()
            .map(|requested| requested.hold(editors_observed))
            .collect();
        if sources.iter().all(Result::is_err) {
            return Ok(Planned::Already(ResourceRegistered::Incomplete {
                resources: Vec::new(),
                failed: sources.into_iter().filter_map(Result::err).collect(),
            }));
        }
        Ok(Planned::Send(Registration {
            project_guid,
            sources,
        }))
    }

    fn request(&self, plan: &Registration, facts: &Facts) -> RegisterRequest {
        RegisterRequest {
            binding: ProjectBinding::new(&plan.project_guid, facts),
            relative_paths: plan
                .held()
                .map(|held| held.source.relative.clone())
                .collect(),
            resource_paths: plan
                .held()
                .map(|held| held.source.resource_relative.clone())
                .collect(),
        }
    }

    async fn verify(
        &self,
        plan: &Registration,
        evidence: &Evidence<'_>,
        reply: Option<&RegisterReply>,
    ) -> Result<ResourceRegistered, String> {
        let held: Vec<_> = plan.held().collect();
        let replies: Vec<Option<&SourceReply>> = match reply {
            None => vec![None; held.len()],
            Some(reply) if reply.registrations.len() == held.len() => {
                reply.registrations.iter().map(Some).collect()
            }
            Some(reply) => {
                return Err(format!(
                    "the helper answered for {} of {} sources",
                    reply.registrations.len(),
                    held.len()
                ));
            }
        };
        let built: Vec<_> = held
            .iter()
            .zip(&replies)
            // A source the helper reports unfinished queued no build.
            .filter(|(held, reply)| {
                held.source.output().is_some()
                    && reply
                        .as_ref()
                        .is_none_or(|reply| reply.dispatched() && reply.code.is_empty())
            })
            .map(|(held, _)| (&held.source, None))
            .collect();
        let notices = ResourceSource::wait_for_outputs(&built, evidence, self.timeout).await?;
        let mut replies = replies.into_iter();
        let mut results = Vec::with_capacity(plan.sources.len());
        for source in &plan.sources {
            results.push(match source {
                Err(failed) => Err(failed.clone()),
                Ok(held) => {
                    held.verify(replies.next().flatten(), notices, evidence)
                        .await
                }
            });
        }
        Ok(ResourceRegistered::new(results))
    }
}

pub fn open_regular(path: &Path) -> Result<File, ResourceSourceErr> {
    const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
    const FILE_SHARE_READ: u32 = 1;
    let file = OpenOptions::new()
        .read(true)
        .share_mode(FILE_SHARE_READ)
        .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
        .open(path)
        .map_err(|err| at_path(path, err))?;
    let metadata = file.metadata().map_err(|err| at_path(path, err))?;
    if !metadata.is_file()
        || is_reparse(&metadata)
        || path.canonicalize().map_err(|err| at_path(path, err))? != path
    {
        return Err(ResourceSourceErr::InvalidPath { path: path.into() });
    }
    Ok(file)
}

#[expect(
    clippy::expect_used,
    reason = "Read cannot report more initialized bytes than the buffer it received"
)]
fn source_digest(path: &Path, source: &mut File) -> Result<[u8; 32], ResourceSourceErr> {
    let mut hasher = Sha256::new();
    let mut buffer = [0_u8; 8 * 1024];
    let mut empty = true;
    loop {
        let count = source.read(&mut buffer).map_err(|err| at_path(path, err))?;
        if count == 0 {
            break;
        }
        empty = false;
        hasher.update(
            buffer
                .get(..count)
                .expect("Read returned a count within the supplied buffer"),
        );
    }
    if empty {
        return Err(ResourceSourceErr::EmptySource { path: path.into() });
    }
    Ok(hasher.finalize().into())
}

fn at_path(path: &Path, source: io::Error) -> ResourceSourceErr {
    ResourceSourceErr::Io {
        path: path.into(),
        source,
    }
}
