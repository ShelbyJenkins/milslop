//! duct-ops-enfusion - Workshop updates
//! ====================================
//!
//! Each call packs fresh data. Only the Workshop can confirm publication.

use super::*;
use crate::{
    report::path_text,
    state::{self, ProjectProfile, WorkbenchUse},
};
use enfusion_logistics::{
    Acquire, AddonMetadata, AddonStore, EngineRole, Freshness, GprojCandidates, GprojIdentity,
    LaunchErr, LaunchPlan, MetadataLookup, ProjectRef, SERVER_DATA_FILE_NAME, WORKSHOP_URL,
    WorkshopClient, find_gproj_candidates,
    launch::{LaunchId, PackJob, PublishJob, arguments::workbench as wb, runtime::host},
    read_gproj_text,
};
use sha2::{Digest, Sha256};
use std::{
    fmt::Display,
    fs,
    io::{self, BufRead},
    path::{Path, PathBuf},
    thread,
    time::{Duration, Instant},
};

#[cfg_attr(feature = "cli", derive(clap::Args))]
pub struct Publish {
    /// Source .gproj whose GUID selects the Workshop listing.
    #[cfg_attr(feature = "cli", arg(long, value_name = "FILE"))]
    pub gproj: AbsolutePath,
    /// A newer major.minor.patch version.
    #[cfg_attr(feature = "cli", arg(long))]
    pub version: AddonVersion,
    /// Nonblank release notes of up to 30000 characters.
    #[cfg_attr(feature = "cli", arg(long))]
    pub change_note: String,
    /// JPG or PNG file for the listing's cover. Omitting it keeps the current cover.
    #[cfg_attr(feature = "cli", arg(long, value_name = "FILE"))]
    pub preview_image: Option<AbsolutePath>,
    /// Folder of JPG or PNG files that replace the listing's screenshots. Omitting it keeps them.
    #[cfg_attr(feature = "cli", arg(long, value_name = "DIR"))]
    pub screenshots: Option<AbsolutePath>,
    /// Stop after validation and packing. Omitting this flag requests an upload.
    #[cfg_attr(feature = "cli", arg(long))]
    pub dry_run: bool,
}

#[derive(Serialize)]
pub struct PublishReport {
    #[serde(flatten)]
    outcome: Outcome,
    project: String,
    mod_id: ModId,
    previous_version: AddonVersion,
    version: AddonVersion,
    workshop_url: String,
    package_bytes: u64,
    package_sha256: String,
    profile: String,
}

#[derive(Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
enum Outcome {
    DryRun,
    Published,
    Unresolved { message: String },
}

struct Staging(PathBuf);

impl Publish {
    pub fn run(self, cancelled: impl FnOnce() -> bool) -> Result<PublishReport, Refusal> {
        let requested = Self::numbers(&self.version)?;
        if self.change_note.trim().is_empty()
            || self.change_note.contains('\0')
            || self.change_note.chars().count() > 30_000
        {
            return Err(Self::refuse(
                "Provide nonblank change notes of at most 30000 characters without NULs",
            ));
        }
        let preview_image: Option<wb::PublishAddonPreviewImage> =
            Self::media(self.preview_image.as_ref())?;
        let screenshots: Option<wb::PublishAddonScreenshots> =
            Self::media(self.screenshots.as_ref())?;
        let (plan, profile, game_addons) = self.plan()?;
        let project = plan
            .target()
            .name
            .as_ref()
            .filter(|id| !id.trim().is_empty())
            .ok_or_else(|| Self::refuse("The project must declare an ID"))?;
        let mod_id = plan.target().id;
        let _locks = WorkbenchUse::Publish.lock(&plan)?;
        let workshop = WorkshopClient::new()?;
        let previous = Self::listing(&workshop, mod_id)?.current_version;
        if requested <= Self::numbers(&previous)? {
            return Err(Self::refuse(format!(
                "Version {} must be newer than {previous} for {project} ({mod_id})",
                self.version
            )));
        }
        // The launcher's BaseGame classification also includes private profile add-ons.
        for dependency in plan.resolved() {
            if dependency.root != game_addons {
                Self::listing(&workshop, dependency.id)?;
            }
        }

        Self::check_project(&plan)?;
        let stage = Staging::new(&plan.target().path)?;
        let dir = stage.0.join("packed");
        fs::create_dir(&dir).map_err(Self::refuse)?;
        let output = wb::PackAddonDir::try_from(path_text(&dir)?).map_err(Self::refuse)?;
        let pack = PackJob::new(&plan)
            .map_err(Self::refuse)?
            .with_output_dir(output.clone())
            .run()
            .map_err(Self::refuse)?;
        if !pack.succeeded {
            return Err(Self::refuse(format!(
                "Workbench failed to pack {project}. Check logs in {profile}"
            )));
        }
        let GprojCandidates::One(packed) = find_gproj_candidates(&dir).map_err(Self::refuse)?
        else {
            return Err(Self::refuse("Expected one .gproj in the packed add-on"));
        };
        Self::check_identity(&plan, &packed)?;
        let (package_bytes, package_sha256) = Staging::inspect(&dir).map_err(Self::refuse)?;
        let note = stage.0.join("change-note.txt");
        fs::write(&note, &self.change_note).map_err(Self::refuse)?;
        let mut job = PublishJob::new(&plan)
            .map_err(Self::refuse)?
            .with_dir(wb::PublishAddonDir(output.0))
            .with_version(wb::PublishAddonVersion(self.version.clone()))
            .with_change_note_file(
                wb::PublishAddonChangeNoteFile::try_from(path_text(&note)?)
                    .map_err(Self::refuse)?,
            );
        if let Some(image) = preview_image {
            job = job.with_preview_image(image);
        }
        if let Some(dir) = screenshots {
            job = job.with_screenshots(dir);
        }
        if Self::listing(&workshop, mod_id)?.current_version != previous {
            return Err(Self::refuse(
                "Workshop version changed during packing. Review the latest revision before retrying.",
            ));
        }
        Self::check_project(&plan)?;
        if cancelled() {
            return Err(Self::refuse("Publish request cancelled before upload"));
        }
        let outcome = if self.dry_run {
            Outcome::DryRun
        } else {
            self.submit(&job, &workshop, mod_id)?
        };
        Ok(PublishReport {
            outcome,
            project: project.clone(),
            mod_id,
            previous_version: previous,
            version: self.version,
            workshop_url: format!("{WORKSHOP_URL}{mod_id}"),
            package_bytes,
            package_sha256,
            profile,
        })
    }

    fn media<T: TryFrom<String, Error: Display>>(
        path: Option<&AbsolutePath>,
    ) -> Result<Option<T>, Refusal> {
        path.map(|path| {
            let path = path.as_ref();
            let found = path
                .canonicalize()
                .map_err(|error| Self::refuse(format!("{}: {error}", EnginePath::plain(path))))?;
            T::try_from(path_text(&found)?).map_err(Self::refuse)
        })
        .transpose()
    }

    fn plan(&self) -> Result<(LaunchPlan, String, PathBuf), Refusal> {
        let path = self
            .gproj
            .as_ref()
            .canonicalize()
            .map_err(|source| Refusal::ProjectRead {
                path: EnginePath::plain(self.gproj.as_ref()),
                source: source.into(),
            })?;
        if !path
            .extension()
            .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj"))
        {
            return Err(Self::refuse("Expected a .gproj file"));
        }
        if path
            .with_file_name(SERVER_DATA_FILE_NAME)
            .try_exists()
            .map_err(Self::refuse)?
        {
            return Err(Self::refuse(
                "Select the source project. This folder contains a Workshop installation.",
            ));
        }
        let profile = ProjectProfile::Workbench.directory(&path)?;
        let mut store = AddonStore::discover_for_project(&path).map_err(Refusal::Inventory)?;
        let game_addons = store
            .installation()
            .game()?
            .addons_dir()
            .canonicalize()
            .map_err(Self::refuse)?;
        let plan = store
            .prepare_in_profile(
                EngineRole::Workbench,
                ProjectRef::Gproj(path),
                Acquire::Refuse,
                profile.clone(),
            )
            .map_err(Self::refuse)?;
        Ok((plan, path_text(&profile)?, game_addons))
    }

    fn submit(
        &self,
        job: &PublishJob<'_>,
        workshop: &WorkshopClient,
        id: ModId,
    ) -> Result<Outcome, Refusal> {
        let failure = match job.run() {
            Err(error @ (LaunchErr::Preflight(_) | LaunchErr::Spawn(_))) => {
                return Err(Self::refuse(error));
            }
            Err(error) => Some(crate::logs::redact(&error.to_string())),
            Ok(report) if report.succeeded => None,
            Ok(report) => Some(format!("Workbench exit code {:?}", report.exit_code)),
        };
        // The upload may have reached the backend even if the process timed out.
        let start = Instant::now();
        let expected_note = self.change_note.replace("\r\n", "\n");
        let reason = loop {
            let observed = Self::listing(workshop, id);
            let detail = match observed {
                Ok(item) if item.current_version == self.version => {
                    if item.changelog.replace("\r\n", "\n") == expected_note {
                        if failure.is_some() {
                            break "Workshop lists the expected update despite the Workbench failure".to_owned();
                        }
                        return Ok(Outcome::Published);
                    }
                    "The published change notes differ".to_owned()
                }
                Ok(item) => format!("Workshop still lists {}", item.current_version),
                Err(error) => error.to_string(),
            };
            if start.elapsed() >= Duration::from_secs(60) {
                break detail;
            }
            thread::sleep(Duration::from_secs(3));
        };
        let result = failure
            .as_deref()
            .unwrap_or("Workbench exited successfully");
        Ok(Outcome::Unresolved {
            message: format!(
                "{result}. {reason}. Inspect addons.info and Workbench logs before retrying."
            ),
        })
    }

    fn listing(workshop: &WorkshopClient, id: ModId) -> Result<Box<AddonMetadata>, Refusal> {
        match workshop.lookup(id, None, Freshness::Refresh)? {
            MetadataLookup::Found { metadata } if metadata.blocked => {
                Err(Self::refuse(format!("Workshop add-on {id} is blocked")))
            }
            MetadataLookup::Found { metadata } => Ok(metadata),
            MetadataLookup::NotFound { .. } | MetadataLookup::VersionNotFound { .. } => {
                Err(Refusal::Unpublished(id))
            }
        }
    }

    // AddonVersion orders arbitrary Workshop labels lexically. Only releases use numeric ordering.
    fn numbers(version: &AddonVersion) -> Result<[u16; 3], Refusal> {
        let invalid = || {
            Self::refuse(format!(
                "Expected major.minor.patch with components from 0 to 32000, got '{version}'"
            ))
        };
        let mut parts = version.as_str().split('.');
        let mut numbers = [0; 3];
        for number in &mut numbers {
            *number = parts
                .next()
                .filter(|s| s.bytes().all(|b| b.is_ascii_digit()))
                .and_then(|s| s.parse().ok())
                .filter(|n| *n <= 32_000)
                .ok_or_else(invalid)?;
        }
        if parts.next().is_some() {
            return Err(invalid());
        }
        Ok(numbers)
    }

    fn check_project(plan: &LaunchPlan) -> Result<(), Refusal> {
        for row in host::engine_processes().map_err(Refusal::EngineProcesses)? {
            if !row.process.is_workbench() {
                continue;
            }
            let file = row
                .evidence
                .and_then(|args| args.project_path())
                .and_then(|p| p.canonicalize().ok());
            let Some(file) = file else {
                return Err(Self::refuse(format!(
                    "Cannot identify the project open in Workbench PID {}",
                    row.process.pid
                )));
            };
            if std::iter::once(plan.target())
                .chain(plan.resolved())
                .any(|a| file.parent() == Some(&a.path))
            {
                return Err(Refusal::WorkbenchBusy(EnginePath::plain(&file)));
            }
        }
        Self::check_identity(plan, plan.target_gproj())
    }

    fn check_identity(plan: &LaunchPlan, path: &Path) -> Result<(), Refusal> {
        let text = read_gproj_text(path).map_err(Self::refuse)?;
        if &GprojIdentity::parse(&text) != plan.target_identity() {
            return Err(Self::refuse(format!(
                "Project identity or dependencies changed in {}",
                EnginePath::plain(path)
            )));
        }
        Ok(())
    }

    fn refuse(cause: impl Display) -> Refusal {
        Refusal::Publish(crate::logs::redact(&cause.to_string()))
    }
}

impl Staging {
    fn new(project: &Path) -> Result<Self, Refusal> {
        let state = state::directory().map_err(Refusal::Inventory)?;
        if state
            .canonicalize()
            .map_err(Publish::refuse)?
            .starts_with(project)
        {
            return Err(Publish::refuse(
                "Publishing would pack its own output directory",
            ));
        }
        let root = state.join(format!("publish-{}", LaunchId::generate().token()));
        fs::create_dir(&root).map_err(Publish::refuse)?;
        Ok(Self(root))
    }

    fn inspect(dir: &Path) -> io::Result<(u64, String)> {
        let mut paths = Vec::new();
        let mut pending = vec![PathBuf::new()];
        while let Some(relative) = pending.pop() {
            for entry in fs::read_dir(dir.join(&relative))? {
                let entry = entry?;
                let path = relative.join(entry.file_name());
                let kind = entry.file_type()?;
                if kind.is_dir() {
                    pending.push(path);
                } else if kind.is_file() {
                    paths.push(path);
                } else {
                    return Err(io::Error::other(
                        "Unexpected link or special file in package",
                    ));
                }
            }
        }
        paths.sort();
        let mut sha = Sha256::new();
        let mut bytes = 0u64;
        let mut has_pak = false;
        for path in paths {
            let file = fs::File::open(dir.join(&path))?;
            let size = file.metadata()?.len();
            bytes = bytes
                .checked_add(size)
                .ok_or_else(|| io::Error::other("Package size overflow"))?;
            has_pak |= size > 0
                && path
                    .extension()
                    .is_some_and(|ext| ext.eq_ignore_ascii_case("pak"));
            sha.update(path.as_os_str().as_encoded_bytes());
            sha.update([0]);
            sha.update(size.to_le_bytes());
            let mut reader = io::BufReader::new(file);
            loop {
                let chunk = reader.fill_buf()?;
                if chunk.is_empty() {
                    break;
                }
                sha.update(chunk);
                let len = chunk.len();
                reader.consume(len);
            }
        }
        if !has_pak {
            return Err(io::Error::other("Workbench produced no nonempty PAK file"));
        }
        Ok((bytes, state::hex(sha.finalize())))
    }
}

impl Drop for Staging {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
