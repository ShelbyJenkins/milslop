//! enfusion-logistics - Acquisition coordination
//! ==================================================
//!
//! [`Downloader`] validates requests and resolves direct and transitive
//! Workshop requirements before starting one supervised acquisition run.

use std::{
    collections::{BTreeMap, BTreeSet},
    path::{Path, PathBuf},
    time::Duration,
};

use crate::{
    AddonVersion, ClientWorkshop, Freshness, InstalledAddon, Inventory, MetadataLookup, ModId,
    WorkshopClient,
};

use super::{
    model::{AcquisitionErr, AcquisitionReport, AddonRequest, DurationRole},
    run::{AcquisitionRun, DownloadTarget},
};

const DEFAULT_TIMEOUT: Duration = Duration::from_secs(15 * 60);
const DEFAULT_POLL_INTERVAL: Duration = Duration::from_millis(250);
pub const MAX_POLL_INTERVAL: Duration = Duration::from_secs(60);

/// Dedicated-server-backed Workshop downloader.
#[derive(Clone, Debug)]
pub struct Downloader {
    server_executable: PathBuf,
    scratch_root: PathBuf,
    workshop: WorkshopClient,
    timeout: Duration,
    poll_interval: Duration,
}

impl Downloader {
    /// Validate an explicit dedicated-server executable and scratch root.
    ///
    /// The scratch root is created when missing. Every run creates one direct
    /// child below it for configuration, profile, and captured process output.
    pub fn new(
        server_executable: impl AsRef<Path>,
        scratch_root: impl AsRef<Path>,
    ) -> Result<Self, AcquisitionErr> {
        let server_executable = DownloadTarget::canonical_server_file(server_executable.as_ref())?;
        let scratch_root = DownloadTarget::prepare_scratch(scratch_root.as_ref())?;
        let workshop = WorkshopClient::new().map_err(AcquisitionErr::Metadata)?;
        Ok(Self {
            server_executable,
            scratch_root,
            workshop,
            timeout: DEFAULT_TIMEOUT,
            poll_interval: DEFAULT_POLL_INTERVAL,
        })
    }

    /// Use a caller-selected compatible Workshop metadata client.
    #[must_use]
    pub fn with_workshop_client(mut self, workshop: WorkshopClient) -> Self {
        self.workshop = workshop;
        self
    }

    /// Set the maximum time the server may spend acquiring the request.
    pub fn with_timeout(mut self, timeout: Duration) -> Result<Self, AcquisitionErr> {
        if timeout.is_zero() {
            return Err(AcquisitionErr::InvalidDuration {
                role: DurationRole::Timeout,
                value: timeout,
            });
        }
        self.timeout = timeout;
        Ok(self)
    }

    /// Set how frequently completed manifests and process state are sampled.
    pub fn with_poll_interval(mut self, poll_interval: Duration) -> Result<Self, AcquisitionErr> {
        if poll_interval.is_zero() || poll_interval > MAX_POLL_INTERVAL {
            return Err(AcquisitionErr::InvalidDuration {
                role: DurationRole::PollInterval,
                value: poll_interval,
            });
        }
        self.poll_interval = poll_interval;
        Ok(self)
    }

    /// Canonical dedicated-server executable used for acquisitions.
    #[must_use]
    pub fn server_executable(&self) -> &Path {
        &self.server_executable
    }

    /// Canonical root reserved for per-run scratch directories.
    #[must_use]
    pub fn scratch_root(&self) -> &Path {
        &self.scratch_root
    }

    /// Acquire into the conventional game-client Workshop directory.
    ///
    /// Client-directory discovery is explicit in this convenience method and
    /// can report ambiguous redirected Documents locations. [`Self::acquire`]
    /// remains the path-explicit core operation.
    pub fn acquire_client<I: IntoIterator<Item = AddonRequest>>(
        &self,
        one: AddonRequest,
        additional: I,
    ) -> Result<AcquisitionReport, AcquisitionErr> {
        let client = ClientWorkshop::discover().map_err(AcquisitionErr::ClientPath)?;
        self.acquire(client.download_directory(), one, additional)
    }

    /// Download one required add-on followed by optional additional requests.
    ///
    /// `download_directory` follows the official `-addonDownloadDir`
    /// semantics: installed add-ons are written below its `addons` child.
    /// Requested and manifest-discovered transitive dependencies must all have
    /// complete, non-corrupt local manifests before the run is complete.
    pub fn acquire<I: IntoIterator<Item = AddonRequest>>(
        &self,
        download_directory: impl AsRef<Path>,
        one: AddonRequest,
        additional: I,
    ) -> Result<AcquisitionReport, AcquisitionErr> {
        let requests = ResolvedRequests::resolve(&self.workshop, one, additional)?;
        let target = DownloadTarget::prepare(
            download_directory.as_ref(),
            &self.scratch_root,
            &requests.requirements,
        )?;
        if requests.can_skip_server && target.before_resolution.is_complete() {
            return Ok(target.into_complete_report(requests));
        }
        AcquisitionRun::new(
            &self.server_executable,
            &self.scratch_root,
            self.timeout,
            self.poll_interval,
            requests,
            target,
        )
        .execute()
    }
}

pub struct RequirementResolution {
    pub installed: Vec<InstalledAddon>,
    pub pending: Vec<AddonRequest>,
    pub conflict: Option<String>,
}

/// Caller requests after duplicate rejection and metadata pin resolution.
pub struct ResolvedRequests {
    pub requested: Vec<AddonRequest>,
    pub resolved: Vec<AddonRequest>,
    pub requirements: Vec<AddonRequest>,
    pub can_skip_server: bool,
}

impl ResolvedRequests {
    pub fn resolve<I: IntoIterator<Item = AddonRequest>>(
        workshop: &WorkshopClient,
        one: AddonRequest,
        additional: I,
    ) -> Result<Self, AcquisitionErr> {
        let mut requested = std::iter::once(one).chain(additional).collect::<Vec<_>>();
        requested.sort();
        for pair in requested.windows(2) {
            let [left, right] = pair else {
                continue;
            };
            if left.id() == right.id() {
                return Err(AcquisitionErr::DuplicateRequest { id: left.id() });
            }
        }
        let mut resolved = Self::resolve_metadata(workshop, &requested)?;
        resolved.requested = requested;
        Ok(resolved)
    }

    fn resolve_metadata(
        workshop: &WorkshopClient,
        requested: &[AddonRequest],
    ) -> Result<Self, AcquisitionErr> {
        let mut roots = Vec::with_capacity(requested.len());
        let mut requirements = BTreeMap::new();
        let mut can_skip_server = true;
        for request in requested {
            let Some(version) = request.version() else {
                // A cached "current version" up to `WorkshopClient`'s cache
                // TTL old is still a real, downloadable revision, just not
                // necessarily the newest one, so trusting the cache here is
                // safe, not stale-broken.
                let metadata = match workshop
                    .lookup(request.id(), None, Freshness::Cached)
                    .map_err(AcquisitionErr::Metadata)?
                {
                    MetadataLookup::Found { metadata } => *metadata,
                    MetadataLookup::NotFound { .. } | MetadataLookup::VersionNotFound { .. } => {
                        return Err(AcquisitionErr::UnknownAddon { id: request.id() });
                    }
                };
                let current_version = metadata.current_version;
                Self::insert_requirement(&mut requirements, request.id(), Some(&current_version));
                let root = AddonRequest::pinned(request.id(), current_version);
                // Direct dependencies only, which loses nothing: Enfusion
                // declarations are flat. An add-on names every add-on it
                // needs, transitively, so the published "tree" is always one
                // level deep — measured across ten published add-ons
                // including one with sixty direct entries, every nested list
                // was empty, and across 124 installed add-ons every declared
                // set already contained its own transitive closure
                // (docs/METADATA_API.md). Whatever depth does appear is still
                // re-derived from each add-on's manifest as it lands, in
                // `RequirementResolution::resolve`.
                //
                // Identity only, never the published version pin: the server
                // resolves dependencies on its own behalf and serves
                // revisions the page does not even list, so a pin here is a
                // prediction, not a demand this crate can enforce — demanding
                // it exactly reported `TimedOut` for a successful download
                // (docs/SERVER_DOWNLOADER.md, 2026-08-15). Exact versions are
                // required only where they are enforceable: the caller's own
                // pins and the current-version pins written into the server
                // configuration, plus whatever an installed manifest on disk
                // actually declares.
                for dependency in &metadata.dependencies {
                    Self::insert_requirement(&mut requirements, dependency.id, None);
                }
                roots.push(root);
                continue;
            };

            can_skip_server = false;
            Self::insert_requirement(&mut requirements, request.id(), Some(version));
            roots.push(request.clone());
        }
        Ok(Self {
            requested: Vec::new(),
            resolved: roots,
            requirements: requirements
                .into_iter()
                .map(|(id, version)| {
                    version.map_or_else(
                        || AddonRequest::latest(id),
                        |version| AddonRequest::pinned(id, version),
                    )
                })
                .collect(),
            can_skip_server,
        })
    }

    /// Record one requirement, letting an exact pin stand over an
    /// identity-only entry for the same add-on.
    ///
    /// Exact pins come only from roots, and the duplicate-request rejection
    /// guarantees root identities are unique, so two exact pins for one
    /// identity is a programming defect rather than a caller mistake.
    pub fn insert_requirement(
        requirements: &mut BTreeMap<ModId, Option<AddonVersion>>,
        id: ModId,
        version: Option<&AddonVersion>,
    ) {
        match requirements.entry(id) {
            std::collections::btree_map::Entry::Vacant(entry) => {
                entry.insert(version.cloned());
            }
            std::collections::btree_map::Entry::Occupied(mut entry) => {
                match (entry.get(), version) {
                    (Some(existing), Some(version)) => {
                        debug_assert_eq!(
                            existing, version,
                            "add-on {id} received two exact pins despite unique roots"
                        );
                    }
                    (None, Some(version)) => {
                        entry.insert(Some(version.clone()));
                    }
                    (_, None) => {}
                }
            }
        }
    }
}

impl RequirementResolution {
    pub fn resolve(requested: &[AddonRequest], inventory: &Inventory) -> Self {
        let mut requirements = requested
            .iter()
            .map(|request| (request.id(), request.version().cloned()))
            .collect::<BTreeMap<_, _>>();
        let mut queue = requirements
            .iter()
            .map(|(&id, version)| (id, version.clone()))
            .collect::<Vec<_>>();
        let mut visited = BTreeSet::new();
        let mut installed = BTreeMap::new();
        let mut pending = BTreeMap::new();
        let mut conflict = None;

        while let Some((id, expected)) = queue.pop() {
            if !visited.insert(id) {
                continue;
            }
            let matched = inventory.locations(id).find(|addon| {
                !addon.is_corrupted()
                    && expected
                        .as_ref()
                        .is_none_or(|version| addon.version() == version)
            });
            let Some(addon) = matched else {
                installed.remove(&id);
                let request = expected.map_or_else(
                    || AddonRequest::latest(id),
                    |version| AddonRequest::pinned(id, version),
                );
                pending.insert(id, request);
                continue;
            };
            pending.remove(&id);
            installed.insert(id, addon.clone());
            for dependency in addon.dependencies() {
                match requirements.get(&dependency.id()) {
                    Some(Some(existing)) if existing != dependency.version() => {
                        conflict = Some(format!(
                            "add-on {} requires {} {}, but another requirement needs {}",
                            addon.id(),
                            dependency.id(),
                            dependency.version(),
                            existing
                        ));
                        break;
                    }
                    Some(None) => {
                        requirements.insert(dependency.id(), Some(dependency.version().clone()));
                        visited.remove(&dependency.id());
                        queue.push((dependency.id(), Some(dependency.version().clone())));
                    }
                    Some(Some(_)) => {}
                    None => {
                        requirements.insert(dependency.id(), Some(dependency.version().clone()));
                        queue.push((dependency.id(), Some(dependency.version().clone())));
                    }
                }
            }
            if conflict.is_some() {
                break;
            }
        }
        Self {
            installed: installed.into_values().collect(),
            pending: pending.into_values().collect(),
            conflict,
        }
    }

    pub const fn is_complete(&self) -> bool {
        self.pending.is_empty() && self.conflict.is_none()
    }
}
