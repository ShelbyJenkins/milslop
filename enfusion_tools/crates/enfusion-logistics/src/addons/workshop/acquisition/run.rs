//! enfusion-logistics - Supervised acquisition run
//! ===================================================
//!
//! Validates the download target and operation-owned scratch directory,
//! writes the server configuration, and supervises one acquisition process.

use std::{
    fs::{self, File},
    io::{self, Read},
    net::{IpAddr, Ipv4Addr},
    num::NonZeroU16,
    path::{Path, PathBuf},
    process::{Child, Command, ExitStatus, Stdio},
    sync::atomic::{AtomicU64, Ordering},
    time::{Duration, Instant},
};

use crate::{
    Inventory,
    launch::{
        dedicated::{
            Admins,
            config::{
                ServerConfig, ServerEndpoint, ServerGameConfig, ServerGameProperties,
                ServerModConfig,
            },
            udp::UdpReservation,
        },
        engine_path::EnginePath,
    },
};

use super::{
    acquire::{RequirementResolution, ResolvedRequests},
    model::{AcquisitionErr, AcquisitionReport, AcquisitionState, AddonRequest, TargetRole},
};

const BASE_SCENARIO: &str = "{ECC61978EDCC2B5A}Missions/23_Campaign.conf";
const OUTPUT_TAIL_BYTES: usize = 4096;
#[cfg(windows)]
const CREATE_NO_WINDOW: u32 = 0x0800_0000;
static RUN_COUNTER: AtomicU64 = AtomicU64::new(0);

/// Canonical download target and its pre-run inventory evidence.
pub struct DownloadTarget {
    pub download_directory: PathBuf,
    pub addons_dir: PathBuf,
    pub before: Inventory,
    pub before_resolution: RequirementResolution,
}

impl DownloadTarget {
    pub fn prepare(
        download_directory: &Path,
        scratch_root: &Path,
        requirements: &[AddonRequest],
    ) -> Result<Self, AcquisitionErr> {
        let download_directory =
            Self::prepare_direct_directory(download_directory, TargetRole::Download)?;
        if download_directory.starts_with(scratch_root)
            || scratch_root.starts_with(&download_directory)
        {
            return Err(AcquisitionErr::OverlappingRoots {
                download_directory,
                scratch_root: scratch_root.to_path_buf(),
            });
        }
        let addons_dir = Self::prepare_addons_directory(&download_directory)?;
        let before = Inventory::scan(&addons_dir);
        let before_resolution = RequirementResolution::resolve(requirements, &before);
        Ok(Self {
            download_directory,
            addons_dir,
            before,
            before_resolution,
        })
    }

    pub fn prepare_scratch(path: &Path) -> Result<PathBuf, AcquisitionErr> {
        Self::prepare_direct_directory(path, TargetRole::Scratch)
    }

    pub fn into_complete_report(self, requests: ResolvedRequests) -> AcquisitionReport {
        debug_assert!(requests.can_skip_server);
        debug_assert!(self.before_resolution.is_complete());
        AcquisitionReport {
            state: AcquisitionState::Complete,
            requested: requests.requested,
            resolved: requests.resolved,
            download_directory: self.download_directory,
            addons_dir: self.addons_dir,
            process_started: false,
            process_status: None,
            installed: self.before_resolution.installed,
            arrived: Vec::new(),
            pending: Vec::new(),
            inventory_issues: self.before.issues().to_vec(),
            artifacts: None,
            message: None,
        }
    }

    pub fn canonical_server_file(path: &Path) -> Result<PathBuf, AcquisitionErr> {
        let metadata = fs::symlink_metadata(path).map_err(|source| AcquisitionErr::ServerPath {
            path: path.to_path_buf(),
            source: Some(source),
            message: "could not inspect dedicated-server executable".to_owned(),
        })?;
        if metadata.file_type().is_symlink() || !metadata.is_file() {
            return Err(AcquisitionErr::ServerPath {
                path: path.to_path_buf(),
                source: None,
                message: "dedicated-server executable is not a direct regular file".to_owned(),
            });
        }
        fs::canonicalize(path).map_err(|source| AcquisitionErr::ServerPath {
            path: path.to_path_buf(),
            source: Some(source),
            message: "could not resolve dedicated-server executable".to_owned(),
        })
    }

    fn prepare_direct_directory(path: &Path, role: TargetRole) -> Result<PathBuf, AcquisitionErr> {
        fs::create_dir_all(path).map_err(|source| AcquisitionErr::Directory {
            role,
            path: path.to_path_buf(),
            source: Some(source),
            message: "could not create directory".to_owned(),
        })?;
        let metadata = fs::symlink_metadata(path).map_err(|source| AcquisitionErr::Directory {
            role,
            path: path.to_path_buf(),
            source: Some(source),
            message: "could not inspect directory".to_owned(),
        })?;
        if metadata.file_type().is_symlink() || !metadata.is_dir() {
            return Err(AcquisitionErr::Directory {
                role,
                path: path.to_path_buf(),
                source: None,
                message: "path is not a direct directory".to_owned(),
            });
        }
        fs::canonicalize(path).map_err(|source| AcquisitionErr::Directory {
            role,
            path: path.to_path_buf(),
            source: Some(source),
            message: "could not resolve directory".to_owned(),
        })
    }

    fn prepare_addons_directory(download_directory: &Path) -> Result<PathBuf, AcquisitionErr> {
        let requested = download_directory.join("addons");
        let addons_dir = Self::prepare_direct_directory(&requested, TargetRole::Addons)?;
        if addons_dir.parent() != Some(download_directory) || addons_dir == download_directory {
            return Err(AcquisitionErr::Directory {
                role: TargetRole::Addons,
                path: requested,
                source: None,
                message: "add-ons directory resolves outside the download directory".to_owned(),
            });
        }
        Ok(addons_dir)
    }
}

/// Inputs proven ready for the process-owning acquisition stage.
pub struct AcquisitionRun<'a> {
    server_executable: &'a Path,
    scratch_root: &'a Path,
    timeout: Duration,
    poll_interval: Duration,
    requests: ResolvedRequests,
    target: DownloadTarget,
}

impl<'a> AcquisitionRun<'a> {
    pub const fn new(
        server_executable: &'a Path,
        scratch_root: &'a Path,
        timeout: Duration,
        poll_interval: Duration,
        requests: ResolvedRequests,
        target: DownloadTarget,
    ) -> Self {
        Self {
            server_executable,
            scratch_root,
            timeout,
            poll_interval,
            requests,
            target,
        }
    }

    #[expect(
        clippy::too_many_lines,
        reason = "process supervision keeps cleanup and final evidence adjacent"
    )]
    pub fn execute(self) -> Result<AcquisitionReport, AcquisitionErr> {
        let Self {
            server_executable,
            scratch_root,
            timeout,
            poll_interval,
            requests,
            target,
        } = self;
        let ResolvedRequests {
            requested,
            resolved,
            requirements,
            ..
        } = requests;
        let DownloadTarget {
            download_directory,
            addons_dir,
            before,
            ..
        } = target;

        let run = RunDirectory::create(scratch_root)?;
        let binding_reservation = UdpReservation::reserve(IpAddr::V4(Ipv4Addr::LOCALHOST), None)
            .map_err(AcquisitionErr::AllocatePort)?;
        let bind_port = binding_reservation.port();
        run.write_config(&resolved, bind_port)?;
        let stdout =
            File::create(&run.stdout_path).map_err(|source| AcquisitionErr::CreateOutput {
                path: run.stdout_path.clone(),
                source,
            })?;
        let stderr =
            File::create(&run.stderr_path).map_err(|source| AcquisitionErr::CreateOutput {
                path: run.stderr_path.clone(),
                source,
            })?;
        let mut server_output =
            ServerOutput::open(&run.stdout_path).map_err(|source| AcquisitionErr::OpenOutput {
                path: run.stdout_path.clone(),
                source,
            })?;

        let mut command = Command::new(server_executable);
        let Some(server_directory) = server_executable.parent() else {
            return Err(AcquisitionErr::ServerPath {
                path: server_executable.to_path_buf(),
                source: None,
                message: "resolved dedicated-server executable has no parent directory".to_owned(),
            });
        };
        command
            .current_dir(server_directory)
            .arg("-config")
            .arg(EnginePath::plain(&run.config_path))
            .arg("-profile")
            .arg(EnginePath::plain(&run.profile_root))
            .arg("-addonDownloadDir")
            .arg(EnginePath::plain(&download_directory))
            .arg("-maxFPS")
            .arg("30")
            .arg("-noThrow")
            .arg("-disableCrashReporter")
            .stdin(Stdio::null())
            .stdout(Stdio::from(stdout))
            .stderr(Stdio::from(stderr));
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            command.creation_flags(CREATE_NO_WINDOW);
        }
        drop(binding_reservation);
        let child = command.spawn().map_err(|source| AcquisitionErr::Spawn {
            executable: server_executable.to_path_buf(),
            source,
        })?;
        let mut child = ChildGuard::new(child);
        let started = Instant::now();
        let (state, process_status, final_inventory, final_resolution, supervision_message) = loop {
            let inventory = Inventory::scan(&addons_dir);
            let resolution = RequirementResolution::resolve(&requirements, &inventory);
            let download_ready = match server_output.refresh() {
                Ok(download_ready) => download_ready,
                Err(source) => {
                    break (
                        AcquisitionState::SupervisionFailed,
                        None,
                        inventory,
                        resolution,
                        Some(format!(
                            "could not read dedicated-server output '{}': {source}",
                            run.stdout_path.display()
                        )),
                    );
                }
            };
            if download_ready && resolution.is_complete() {
                break (
                    AcquisitionState::Complete,
                    None,
                    inventory,
                    resolution,
                    None,
                );
            }
            if let Some(message) = resolution.conflict.clone() {
                break (
                    AcquisitionState::RequirementConflict,
                    None,
                    inventory,
                    resolution,
                    Some(message),
                );
            }
            match child.try_wait() {
                Ok(Some(status)) => {
                    break (
                        AcquisitionState::ServerExited,
                        status.code(),
                        inventory,
                        resolution,
                        Some(format!("dedicated server exited with {status}")),
                    );
                }
                Ok(None) => {}
                Err(source) => {
                    break (
                        AcquisitionState::SupervisionFailed,
                        None,
                        inventory,
                        resolution,
                        Some(format!(
                            "could not inspect dedicated-server state: {source}"
                        )),
                    );
                }
            }
            if started.elapsed() >= timeout {
                break (
                    AcquisitionState::TimedOut,
                    None,
                    inventory,
                    resolution,
                    Some(format!(
                        "dedicated server did not complete acquisition within {timeout:?}"
                    )),
                );
            }
            std::thread::sleep(poll_interval);
        };

        let termination_message = child
            .terminate()
            .err()
            .map(|source| format!("could not terminate dedicated server cleanly: {source}"));
        let arrived = final_inventory
            .addons()
            .iter()
            .filter(|addon| {
                !before.addons().iter().any(|existing| {
                    existing.id() == addon.id()
                        && existing.version() == addon.version()
                        && existing.path() == addon.path()
                })
            })
            .cloned()
            .collect();
        let message = Self::join_messages(supervision_message, termination_message);

        let (artifacts, message) = if state == AcquisitionState::Complete {
            match run.remove() {
                Ok(()) => (None, message),
                Err(source) => (
                    Some(run.path),
                    Self::join_messages(
                        message,
                        Some(format!(
                            "acquisition completed, but scratch cleanup failed: {source}"
                        )),
                    ),
                ),
            }
        } else {
            (Some(run.path), message)
        };

        Ok(AcquisitionReport {
            state,
            requested,
            resolved,
            download_directory,
            addons_dir,
            process_started: true,
            process_status,
            installed: final_resolution.installed,
            arrived,
            pending: final_resolution.pending,
            inventory_issues: final_inventory.issues().to_vec(),
            artifacts,
            message,
        })
    }

    fn join_messages(left: Option<String>, right: Option<String>) -> Option<String> {
        match (left, right) {
            (Some(left), Some(right)) => Some(format!("{left}; {right}")),
            (Some(message), None) | (None, Some(message)) => Some(message),
            (None, None) => None,
        }
    }
}

struct ServerOutput {
    file: File,
    tail: Vec<u8>,
    download_ready: bool,
}

impl ServerOutput {
    fn open(path: &Path) -> Result<Self, io::Error> {
        Ok(Self {
            file: File::open(path)?,
            tail: Vec::new(),
            download_ready: false,
        })
    }

    fn refresh(&mut self) -> Result<bool, io::Error> {
        let mut appended = Vec::new();
        self.file.read_to_end(&mut appended)?;
        self.tail.extend(appended);
        if !self.download_ready {
            let marker = ServerConfig::ADDONS_READY_MARKER.as_bytes();
            self.download_ready = self
                .tail
                .windows(marker.len())
                .any(|window| window == marker);
        }
        let excess = self.tail.len().saturating_sub(OUTPUT_TAIL_BYTES);
        if excess > 0 {
            self.tail.drain(..excess);
        }
        Ok(self.download_ready)
    }
}

struct RunDirectory {
    path: PathBuf,
    config_path: PathBuf,
    profile_root: PathBuf,
    stdout_path: PathBuf,
    stderr_path: PathBuf,
}

impl RunDirectory {
    fn create(scratch_root: &Path) -> Result<Self, AcquisitionErr> {
        let mut last_source = None;
        for _ in 0..32 {
            let serial = RUN_COUNTER.fetch_add(1, Ordering::Relaxed);
            let path = scratch_root.join(format!("acquire-{}-{serial:016x}", std::process::id()));
            match fs::create_dir(&path) {
                Ok(()) => {
                    let profile_root = path.join("profile-root");
                    if let Err(source) = fs::create_dir(&profile_root) {
                        return Err(AcquisitionErr::CreateRun {
                            scratch_root: scratch_root.to_path_buf(),
                            source,
                        });
                    }
                    return Ok(Self {
                        config_path: path.join("server.json"),
                        profile_root,
                        stdout_path: path.join("stdout.log"),
                        stderr_path: path.join("stderr.log"),
                        path,
                    });
                }
                Err(source) if source.kind() == io::ErrorKind::AlreadyExists => {
                    last_source = Some(source);
                }
                Err(source) => {
                    return Err(AcquisitionErr::CreateRun {
                        scratch_root: scratch_root.to_path_buf(),
                        source,
                    });
                }
            }
        }
        Err(AcquisitionErr::CreateRun {
            scratch_root: scratch_root.to_path_buf(),
            source: last_source.unwrap_or_else(|| io::Error::other("run name space exhausted")),
        })
    }

    fn write_config(
        &self,
        requested: &[AddonRequest],
        bind_port: NonZeroU16,
    ) -> Result<(), AcquisitionErr> {
        let config = ServerConfig::new(
            ServerEndpoint::new(IpAddr::V4(Ipv4Addr::LOCALHOST), bind_port),
            Some(Ipv4Addr::LOCALHOST),
            ServerGameConfig {
                name: "reforger acquisition".to_owned(),
                password: String::new(),
                password_admin: String::new(),
                admins: Admins::default(),
                scenario_id: BASE_SCENARIO.to_owned(),
                max_players: NonZeroU16::MIN,
                visible: false,
                game_properties: ServerGameProperties {
                    fast_validation: true,
                    battleye: false,
                },
                mods: requested
                    .iter()
                    .map(|request| ServerModConfig {
                        mod_id: request.id(),
                        name: request.id().to_string(),
                        version: request.version().cloned(),
                    })
                    .collect(),
            },
        );
        let bytes = serde_json::to_vec_pretty(&config).map_err(AcquisitionErr::SerializeConfig)?;
        fs::write(&self.config_path, bytes).map_err(|source| AcquisitionErr::WriteConfig {
            path: self.config_path.clone(),
            source,
        })
    }

    fn remove(&self) -> Result<(), io::Error> {
        let Some(parent) = self.path.parent() else {
            return Err(io::Error::other("run directory has no parent"));
        };
        if self
            .path
            .file_name()
            .is_none_or(|name| !name.to_string_lossy().starts_with("acquire-"))
        {
            return Err(io::Error::other("refusing unexpected run directory name"));
        }
        debug_assert_ne!(self.path, parent);
        fs::remove_dir_all(&self.path)
    }
}

struct ChildGuard {
    child: Option<Child>,
}

impl ChildGuard {
    const fn new(child: Child) -> Self {
        Self { child: Some(child) }
    }

    fn try_wait(&mut self) -> Result<Option<ExitStatus>, io::Error> {
        self.child
            .as_mut()
            .ok_or_else(|| io::Error::other("child was already terminated"))?
            .try_wait()
    }

    fn terminate(&mut self) -> Result<(), io::Error> {
        let Some(mut child) = self.child.take() else {
            return Ok(());
        };
        let inspection_failure = match child.try_wait() {
            Ok(Some(_)) => return Ok(()),
            Ok(None) => None,
            Err(source) => Some(source),
        };
        if let Err(source) = child.kill() {
            if matches!(child.try_wait(), Ok(Some(_))) {
                return inspection_failure.map_or(Ok(()), Err);
            }
            self.child = Some(child);
            return Err(source);
        }
        let wait_result = child.wait().map(|_| ());
        inspection_failure.map_or(wait_result, Err)
    }
}

impl Drop for ChildGuard {
    fn drop(&mut self) {
        if let Some(mut child) = self.child.take() {
            let _ = child.kill();
            let _ = child.wait();
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "fixture setup and assertions stop immediately with acquisition-specific context"
)]
mod tests {
    use std::collections::BTreeMap;

    use super::{super::acquire::MAX_POLL_INTERVAL, *};
    use crate::{
        AddonMetadata, ByteSize, Downloader, DurationRole, InstalledAddon, MetadataLookup, ModId,
        WorkshopAuthor, WorkshopClient, WorkshopDependency,
        testkit::unit::{id, version as ver, write_installed_revision},
    };

    /// Published metadata for one add-on with one pinned direct dependency,
    /// carrying only the fields request resolution reads.
    fn published(root: ModId, current: &str, dep: ModId, dep_version: &str) -> AddonMetadata {
        AddonMetadata {
            id: root,
            name: "fixture".to_owned(),
            summary: String::new(),
            description: String::new(),
            license: String::new(),
            author: WorkshopAuthor {
                id: String::new(),
                username: "fixture".to_owned(),
            },
            requested_version: None,
            current_version: ver(current),
            version_size: ByteSize::b(0),
            changelog: String::new(),
            game_version: String::new(),
            scenarios: Vec::new(),
            recent_versions: vec![ver(current)],
            dependencies: vec![WorkshopDependency {
                id: dep,
                name: None,
                version: Some(ver(dep_version)),
                total_file_size: None,
            }],
            download_total: 0,
            created_at: String::new(),
            updated_at: String::new(),
            tags: Vec::new(),
            blocked: false,
            private: false,
            unlisted: false,
            obsolete: false,
        }
    }

    /// Write a complete installed-revision manifest below `root`, optionally
    /// corrupted and declaring pinned dependencies.
    fn write_addon(
        root: &Path,
        guid: &str,
        version: &str,
        corrupted: bool,
        dependencies: &[(&str, &str)],
    ) {
        write_installed_revision(root, "Addon", guid, version, corrupted, dependencies);
    }

    /// A downloader over a plain placeholder file: everything up to the spawn
    /// validates without a real dedicated server.
    fn downloader(temp: &Path) -> Downloader {
        let server = temp.join("ArmaReforgerServerDiag.exe");
        fs::write(&server, b"placeholder").expect("write fake server executable");
        Downloader::new(&server, temp.join("scratch"))
            .expect("a plain file and a fresh scratch root validate")
    }

    fn append(path: &Path, bytes: &[u8]) {
        use std::io::Write;
        let mut file = fs::OpenOptions::new()
            .append(true)
            .open(path)
            .expect("open capture for append");
        file.write_all(bytes).expect("append to capture");
    }

    #[test]
    fn resolve_reports_missing_wrong_version_and_corrupted_copies_as_pending() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_addon(temp.path(), "1111111111111111", "1.0.0", false, &[]);
        write_addon(temp.path(), "2222222222222222", "1.0.0", true, &[]);
        write_addon(temp.path(), "4444444444444444", "2.0.0", false, &[]);
        let inventory = Inventory::scan(temp.path());
        let requested = [
            AddonRequest::pinned(id("1111111111111111"), ver("1.0.0")),
            AddonRequest::pinned(id("2222222222222222"), ver("1.0.0")),
            AddonRequest::latest(id("3333333333333333")),
            AddonRequest::pinned(id("4444444444444444"), ver("1.0.0")),
        ];

        let resolution = RequirementResolution::resolve(&requested, &inventory);

        assert!(!resolution.is_complete());
        assert!(resolution.conflict.is_none());
        assert_eq!(
            resolution
                .installed
                .iter()
                .map(InstalledAddon::id)
                .collect::<Vec<_>>(),
            vec![id("1111111111111111")],
            "only a complete, uncorrupted copy at the pinned revision counts"
        );
        assert_eq!(
            resolution.pending,
            vec![
                AddonRequest::pinned(id("2222222222222222"), ver("1.0.0")),
                AddonRequest::latest(id("3333333333333333")),
                AddonRequest::pinned(id("4444444444444444"), ver("1.0.0")),
            ]
        );
    }

    #[test]
    fn resolve_discovers_transitive_requirements_from_installed_manifests() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_addon(
            temp.path(),
            "AAAAAAAAAAAAAAAA",
            "1.0.0",
            false,
            &[("BBBBBBBBBBBBBBBB", "2.0.0")],
        );
        let inventory = Inventory::scan(temp.path());
        let requested = [AddonRequest::pinned(id("AAAAAAAAAAAAAAAA"), ver("1.0.0"))];

        let resolution = RequirementResolution::resolve(&requested, &inventory);

        assert!(!resolution.is_complete());
        assert_eq!(
            resolution.pending,
            vec![AddonRequest::pinned(id("BBBBBBBBBBBBBBBB"), ver("2.0.0"))],
            "a dependency named only by an installed manifest still gates completion"
        );
    }

    /// An unpinned requirement satisfied by any installed copy stops being
    /// satisfied when a manifest pins it to a revision that is not on disk.
    #[test]
    fn a_manifest_pin_re_resolves_an_unpinned_requirement() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_addon(
            temp.path(),
            "AAAAAAAAAAAAAAAA",
            "1.0.0",
            false,
            &[("BBBBBBBBBBBBBBBB", "1.0.0")],
        );
        write_addon(temp.path(), "BBBBBBBBBBBBBBBB", "2.0.0", false, &[]);
        let inventory = Inventory::scan(temp.path());
        let requested = [
            AddonRequest::pinned(id("AAAAAAAAAAAAAAAA"), ver("1.0.0")),
            AddonRequest::latest(id("BBBBBBBBBBBBBBBB")),
        ];

        let resolution = RequirementResolution::resolve(&requested, &inventory);

        assert!(!resolution.is_complete());
        assert_eq!(
            resolution
                .installed
                .iter()
                .map(InstalledAddon::id)
                .collect::<Vec<_>>(),
            vec![id("AAAAAAAAAAAAAAAA")]
        );
        assert_eq!(
            resolution.pending,
            vec![AddonRequest::pinned(id("BBBBBBBBBBBBBBBB"), ver("1.0.0"))],
            "the manifest's pin supersedes the any-version match"
        );
    }

    #[test]
    fn incompatible_manifest_pins_surface_a_conflict() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_addon(
            temp.path(),
            "AAAAAAAAAAAAAAAA",
            "1.0.0",
            false,
            &[("CCCCCCCCCCCCCCCC", "1.0.0")],
        );
        write_addon(
            temp.path(),
            "BBBBBBBBBBBBBBBB",
            "1.0.0",
            false,
            &[("CCCCCCCCCCCCCCCC", "2.0.0")],
        );
        let inventory = Inventory::scan(temp.path());
        let requested = [
            AddonRequest::pinned(id("AAAAAAAAAAAAAAAA"), ver("1.0.0")),
            AddonRequest::pinned(id("BBBBBBBBBBBBBBBB"), ver("1.0.0")),
        ];

        let resolution = RequirementResolution::resolve(&requested, &inventory);

        assert!(!resolution.is_complete());
        let conflict = resolution
            .conflict
            .expect("two pins of one identity conflict");
        assert!(
            conflict.contains("1.0.0") && conflict.contains("2.0.0"),
            "the conflict must name both revisions: {conflict}"
        );
    }

    /// The 2026-08-15 defect (`docs/SERVER_DOWNLOADER.md`): the server
    /// installs dependency revisions the page does not list, so a published
    /// dependency pin must gate identity, not version. A target already
    /// holding the root at its current version and the dependency at a
    /// *newer* revision than the published pin is a finished acquisition,
    /// not a fifteen-minute timeout.
    #[test]
    fn a_dependency_newer_than_its_published_pin_still_completes() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = id("659A19D7D74A48C0");
        let dep = id("6556458885927F2F");

        let target = temp.path().join("target");
        write_addon(
            &target.join("addons"),
            "659A19D7D74A48C0",
            "1.0.0",
            false,
            &[],
        );
        write_addon(
            &target.join("addons"),
            "6556458885927F2F",
            "0.11.3",
            false,
            &[],
        );

        // The page predicts the dependency at 0.10.3; disk holds 0.11.3.
        let workshop = WorkshopClient::with_base_url("http://127.0.0.1:1/workshop/")
            .expect("a syntactically valid base builds");
        crate::addons::workshop::WorkshopFixture::prime(
            &workshop,
            root,
            None,
            MetadataLookup::Found {
                metadata: Box::new(published(root, "1.0.0", dep, "0.10.3")),
            },
        );

        let report = downloader(temp.path())
            .with_workshop_client(workshop)
            .acquire(&target, AddonRequest::latest(root), std::iter::empty())
            .expect("resolution needs nothing beyond the primed cache");

        assert_eq!(report.state, AcquisitionState::Complete);
        assert!(
            !report.process_started,
            "everything already on disk must not start a server"
        );
        assert_eq!(report.installed.len(), 2);
        assert!(report.pending.is_empty(), "{:?}", report.pending);
    }

    /// An exact pin and an identity-only entry for the same add-on merge to
    /// the pin, whichever arrives first.
    #[test]
    fn an_exact_pin_stands_over_identity_only_requirements() {
        let a = id("AAAAAAAAAAAAAAAA");
        let b = id("BBBBBBBBBBBBBBBB");
        let mut requirements = BTreeMap::new();

        ResolvedRequests::insert_requirement(&mut requirements, a, None);
        ResolvedRequests::insert_requirement(&mut requirements, a, Some(&ver("1.0.0")));
        ResolvedRequests::insert_requirement(&mut requirements, b, Some(&ver("2.0.0")));
        ResolvedRequests::insert_requirement(&mut requirements, b, None);

        assert_eq!(requirements.get(&a), Some(&Some(ver("1.0.0"))));
        assert_eq!(requirements.get(&b), Some(&Some(ver("2.0.0"))));
    }

    #[test]
    fn zero_and_oversized_supervision_durations_are_rejected() {
        let temp = tempfile::tempdir().expect("temp dir");
        let downloader = downloader(temp.path());

        assert!(matches!(
            downloader.clone().with_timeout(Duration::ZERO),
            Err(AcquisitionErr::InvalidDuration {
                role: DurationRole::Timeout,
                ..
            })
        ));
        assert!(matches!(
            downloader.clone().with_poll_interval(Duration::ZERO),
            Err(AcquisitionErr::InvalidDuration {
                role: DurationRole::PollInterval,
                ..
            })
        ));
        assert!(matches!(
            downloader
                .clone()
                .with_poll_interval(MAX_POLL_INTERVAL + Duration::from_secs(1)),
            Err(AcquisitionErr::InvalidDuration {
                role: DurationRole::PollInterval,
                ..
            })
        ));
        assert!(
            downloader.with_poll_interval(MAX_POLL_INTERVAL).is_ok(),
            "the boundary itself is a valid interval"
        );
    }

    #[test]
    fn a_duplicate_request_is_rejected_before_any_work() {
        let temp = tempfile::tempdir().expect("temp dir");
        let downloader = downloader(temp.path());

        let error = downloader
            .acquire(
                temp.path().join("target"),
                AddonRequest::pinned(id("1111111111111111"), ver("1.0.0")),
                [AddonRequest::pinned(id("1111111111111111"), ver("2.0.0"))],
            )
            .expect_err("one identity twice is not a request");

        assert!(matches!(
            error,
            AcquisitionErr::DuplicateRequest { id: found } if found == id("1111111111111111")
        ));
        assert!(
            !temp.path().join("target").exists(),
            "rejection must precede any directory creation"
        );
    }

    #[test]
    fn overlapping_download_and_scratch_roots_are_rejected() {
        let temp = tempfile::tempdir().expect("temp dir");
        let downloader = downloader(temp.path());

        let error = downloader
            .acquire(
                temp.path().join("scratch").join("inside"),
                AddonRequest::pinned(id("1111111111111111"), ver("1.0.0")),
                std::iter::empty(),
            )
            .expect_err("a download target inside the scratch root would mix artifacts");

        assert!(matches!(error, AcquisitionErr::OverlappingRoots { .. }));
    }

    #[test]
    fn indirect_executables_and_scratch_files_are_rejected() {
        let temp = tempfile::tempdir().expect("temp dir");

        assert!(
            matches!(
                Downloader::new(temp.path().join("missing.exe"), temp.path().join("s1")),
                Err(AcquisitionErr::ServerPath { .. })
            ),
            "an absent executable cannot drive acquisition"
        );

        let decoy = temp.path().join("dir.exe");
        fs::create_dir(&decoy).expect("create decoy directory");
        assert!(
            matches!(
                Downloader::new(&decoy, temp.path().join("s2")),
                Err(AcquisitionErr::ServerPath { .. })
            ),
            "a directory is not a runnable executable"
        );

        let server = temp.path().join("server.exe");
        fs::write(&server, b"placeholder").expect("write fake server");
        let scratch_file = temp.path().join("scratch-file");
        fs::write(&scratch_file, b"").expect("write file where a directory must be");
        assert!(
            matches!(
                Downloader::new(&server, &scratch_file),
                Err(AcquisitionErr::Directory {
                    role: TargetRole::Scratch,
                    ..
                })
            ),
            "a scratch root that is a file cannot hold run directories"
        );
    }

    #[test]
    fn the_ready_marker_is_found_across_tail_truncation() {
        let temp = tempfile::tempdir().expect("temp dir");
        let path = temp.path().join("stdout.log");
        fs::write(&path, b"").expect("create empty capture");
        let mut output = ServerOutput::open(&path).expect("open capture");

        append(&path, &vec![b'x'; OUTPUT_TAIL_BYTES + 512]);
        assert!(
            !output.refresh().expect("read junk"),
            "junk alone is not readiness"
        );

        let marker = ServerConfig::ADDONS_READY_MARKER.as_bytes();
        let (head, rest) = marker.split_at(10);
        append(&path, head);
        assert!(!output.refresh().expect("read first half"));
        append(&path, rest);
        assert!(
            output.refresh().expect("read second half"),
            "a marker split across reads must still be found"
        );

        append(&path, &vec![b'y'; OUTPUT_TAIL_BYTES + 512]);
        assert!(
            output.refresh().expect("read trailing junk"),
            "readiness is sticky once observed"
        );
    }

    #[test]
    fn run_cleanup_removes_its_own_directory_and_refuses_others() {
        let temp = tempfile::tempdir().expect("temp dir");
        let scratch = temp.path().join("scratch");
        fs::create_dir(&scratch).expect("create scratch root");

        let run = RunDirectory::create(&scratch).expect("allocate a run directory");
        assert!(run.path.is_dir());
        run.remove()
            .expect("a run directory it created removes cleanly");
        assert!(!run.path.exists());

        let kept = temp.path().join("keep");
        fs::create_dir(&kept).expect("create unrelated directory");
        let impostor = RunDirectory {
            config_path: kept.join("server.json"),
            profile_root: kept.join("profile-root"),
            stdout_path: kept.join("stdout.log"),
            stderr_path: kept.join("stderr.log"),
            path: kept.clone(),
        };
        assert!(
            impostor.remove().is_err(),
            "an unexpected name must not be deleted"
        );
        assert!(kept.is_dir(), "the refused directory must remain");
    }
}
