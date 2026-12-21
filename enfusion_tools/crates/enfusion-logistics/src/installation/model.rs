//! enfusion-logistics - Installation details
//! ==============================================
//!
//! Role detail snapshots preserve resolved evidence and each independent
//! failure instead of collapsing an installation into present or absent.

use std::{
    num::NonZeroU32,
    path::{Path, PathBuf},
};

use steamapps_scan::{
    ContentSignalErr, FileVersion, MatchErr, QueryErr, SteamContentSignal, VersionErr,
};
use thiserror::Error;

use crate::EngineRole;

use super::discovery::{
    Installation, REFORGER_APP_ID, REFORGER_SERVER_APP_ID, REFORGER_TOOLS_APP_ID,
};

/// One Reforger role reporting on itself: whether it resolved, and what it
/// could and could not tell us once it had.
///
/// Every part carries either its value or the failure that prevented reading
/// it, so "the Workbench is not installed", "it is installed but Steam is
/// mid-update", and "it is installed and publishes no version resource" stay
/// three distinct answers instead of collapsing into one absent value.
///
/// Deliberately not part of the [`Installation`] snapshot. [`GameBinary::build`]
/// rereads the Steam manifest so that it fails mid-update rather than
/// reporting a build being replaced; retaining its result would trade that
/// freshness check for a cached copy of one. These values are as fresh as
/// the [`Installation::detail`] call that produced them, and no fresher.
///
/// [`GameBinary::build`]: crate::GameBinary::build
#[derive(Debug)]
pub struct RoleDetail {
    target: EngineRole,
    app_id: NonZeroU32,
    role: Result<ResolvedRole, InstallErr>,
}

impl RoleDetail {
    /// Product role this detail describes.
    #[must_use]
    pub const fn target(&self) -> EngineRole {
        self.target
    }

    /// Steam app containing the role, whether or not it resolved.
    #[must_use]
    pub const fn app_id(&self) -> NonZeroU32 {
        self.app_id
    }

    /// The resolved role, or why reducing the report to one binary failed.
    pub const fn resolved(&self) -> Result<&ResolvedRole, &InstallErr> {
        self.role.as_ref()
    }
}

/// Identity and freshly read detail for a role that resolved to one binary.
#[derive(Debug)]
pub struct ResolvedRole {
    install_dir: PathBuf,
    path: PathBuf,
    addons_dir: Option<PathBuf>,
    build: Result<SteamContentSignal, ContentSignalErr>,
    version: Result<Option<FileVersion>, VersionErr>,
}

impl ResolvedRole {
    /// Canonical installation directory containing the binary.
    #[must_use]
    pub fn install_dir(&self) -> &Path {
        &self.install_dir
    }

    /// Preferred validated executable for the role.
    #[must_use]
    pub fn path(&self) -> &Path {
        &self.path
    }

    /// Validated base-game add-ons directory.
    ///
    /// Present only for [`EngineRole::Game`]: it is the only role whose
    /// product validation resolves an add-ons directory, because it is the
    /// only role that ships base-game content.
    #[must_use]
    pub fn addons_dir(&self) -> Option<&Path> {
        self.addons_dir.as_deref()
    }

    /// Installed build identity, or why the app manifest could not be
    /// reread. See [`GameBinary::build`] for what it does and does not
    /// identify.
    ///
    /// [`GameBinary::build`]: crate::GameBinary::build
    pub const fn build(&self) -> Result<&SteamContentSignal, &ContentSignalErr> {
        self.build.as_ref()
    }

    /// Product version advertised by the executable, or why the version
    /// resource could not be read.
    ///
    /// `Ok(None)` is not a failure: the resource is a Windows convention and
    /// an optional one, so an executable publishing none is reported as
    /// having none rather than as unreadable.
    pub fn version(&self) -> Result<Option<&FileVersion>, &VersionErr> {
        self.version.as_ref().map(Option::as_ref)
    }
}

/// Failure to construct a static role query or reduce one role to a usable
/// installation.
#[derive(Debug, Error)]
#[non_exhaustive]
pub enum InstallErr {
    /// A static executable query is invalid.
    #[error("invalid {target} query: {source}")]
    Query {
        /// Product role being queried.
        target: EngineRole,
        /// Generic query validation failure.
        source: QueryErr,
    },
    /// A role had zero or multiple executable matches.
    #[error("could not select {target}: {source}")]
    Match {
        /// Product role being reduced.
        target: EngineRole,
        /// Generic match cardinality failure.
        source: MatchErr,
    },
    /// Executable matches existed, but none passed product path validation.
    #[error(
        "could not select {target}: all {matches} executable matches failed install validation"
    )]
    NoUsableInstall {
        /// Product role being reduced.
        target: EngineRole,
        /// Executable matches rejected during product validation.
        matches: usize,
    },
    /// More than one installation passed product path validation.
    #[error("could not select {target}: {matches} usable installations")]
    AmbiguousInstall {
        /// Product role being reduced.
        target: EngineRole,
        /// Number of usable installations.
        matches: usize,
    },
}

impl Installation {
    /// Read one role's identity, build, and product version together.
    ///
    /// [`Self::game`], [`Self::server`], and [`Self::workbench`] answer
    /// whether a role resolved. This answers what a role reports about
    /// itself, and when part of it cannot be read, which part and why.
    ///
    /// Performs blocking filesystem work for a role that resolves: one
    /// manifest reread and one version-resource read.
    #[must_use]
    pub fn detail(&self, target: EngineRole) -> RoleDetail {
        let (app_id, role) = match target {
            EngineRole::Game => (
                REFORGER_APP_ID,
                self.game().map(|game| ResolvedRole {
                    install_dir: game.install_dir().to_path_buf(),
                    path: game.path().to_path_buf(),
                    addons_dir: Some(game.addons_dir().to_path_buf()),
                    build: game.build(),
                    version: game.version(),
                }),
            ),
            EngineRole::Dedicated => (
                REFORGER_SERVER_APP_ID,
                self.server().map(|server| ResolvedRole {
                    install_dir: server.install_dir().to_path_buf(),
                    path: server.path().to_path_buf(),
                    addons_dir: None,
                    build: server.build(),
                    version: server.version(),
                }),
            ),
            EngineRole::Workbench => (
                REFORGER_TOOLS_APP_ID,
                self.workbench().map(|workbench| ResolvedRole {
                    install_dir: workbench.install_dir().to_path_buf(),
                    path: workbench.path().to_path_buf(),
                    addons_dir: None,
                    build: workbench.build(),
                    version: workbench.version(),
                }),
            ),
        };
        RoleDetail {
            target,
            app_id,
            role,
        }
    }

    /// Read every role's detail once.
    ///
    /// This is the canonical ordering for reports that include every role.
    #[must_use]
    pub fn details(&self) -> Vec<RoleDetail> {
        [
            EngineRole::Game,
            EngineRole::Dedicated,
            EngineRole::Workbench,
        ]
        .into_iter()
        .map(|target| self.detail(target))
        .collect()
    }
}
