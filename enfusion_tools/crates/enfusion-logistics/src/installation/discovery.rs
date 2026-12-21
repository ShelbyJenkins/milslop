//! enfusion-logistics - Executable discovery
//! ==============================================
//!
//! Typed Reforger binary roles validate Steam discovery evidence and retain
//! immutable paths to the game, dedicated server, and Workbench.

use std::{
    io::ErrorKind,
    num::NonZeroU32,
    path::{Path, PathBuf},
};

use steamapps_scan::{
    AppInstall, ContentSignalErr, Diagnostic, DiagnosticKind, Discovery, DiscoveryStage,
    ExecutablePath, ExecutableQuery, ExecutableTarget, FileVersion, MatchReport,
    SteamContentSignal, VersionErr,
};

use crate::EngineRole;

use super::model::InstallErr;

/// Steam app containing the Arma Reforger game client.
pub const REFORGER_APP_ID: NonZeroU32 = NonZeroU32::new(1_874_880).unwrap();

/// Steam app containing the Arma Reforger dedicated server.
///
/// A separate app with its own installation directory, not a component of
/// [`REFORGER_APP_ID`]. Verified against a live install 2026-08-12:
/// `common/Arma Reforger Server/steam_appid.txt` reads `1874900` while the
/// game beside it reads `1874880`, and the server executables exist only
/// under the former.
pub const REFORGER_SERVER_APP_ID: NonZeroU32 = NonZeroU32::new(1_874_900).unwrap();

/// Steam app containing Arma Reforger Tools and Enfusion Workbench.
pub const REFORGER_TOOLS_APP_ID: NonZeroU32 = NonZeroU32::new(1_874_910).unwrap();

/// Arma Reforger game executable role.
///
/// `EXECUTABLES` is an *installation discovery* list: every file name that
/// answers "is a copy of the game present", not "is this executable safe
/// to launch". Only `ArmaReforgerSteamDiag.exe` — the first entry — is
/// live-qualified for launching downstream, in
/// `enfusion-workbench-client`'s `GameProcessKind::of_executable` and
/// `duct-ops-enfusion`'s status enumeration. A [`GameBinary`] that resolved
/// to one of the other three is a real, installed game; it is still
/// refused by the launch backend, because "installed" and "launch-tested"
/// are different claims and only the first one has live evidence behind
/// it (`docs/LAUNCH_ARGS.md` §8, in `enfusion-logistics`). Widening
/// this list does not widen what can launch.
pub struct ReforgerGame;

impl ExecutableTarget for ReforgerGame {
    const APP_ID: NonZeroU32 = REFORGER_APP_ID;
    const EXECUTABLES: &'static [&'static str] = &[
        "ArmaReforgerSteamDiag.exe",
        "ArmaReforgerDiag.exe",
        "ArmaReforgerSteam.exe",
        "ArmaReforger.exe",
    ];
}

/// Arma Reforger dedicated-server executable role.
///
/// Steam installs the server app's own platform build, so each platform
/// lists only the executables that build ships: the Windows names carry
/// `.exe`, the Linux depot ships a release and a diag build without one.
pub struct ReforgerServer;

impl ExecutableTarget for ReforgerServer {
    const APP_ID: NonZeroU32 = REFORGER_SERVER_APP_ID;
    #[cfg(windows)]
    const EXECUTABLES: &'static [&'static str] = &[
        "ArmaReforgerServerSteamDiag.exe",
        "ArmaReforgerServerDiag.exe",
        "ArmaReforgerServerSteam.exe",
        "ArmaReforgerServer.exe",
    ];
    #[cfg(not(windows))]
    const EXECUTABLES: &'static [&'static str] = &["ArmaReforgerServer", "ArmaReforgerServerDiag"];
}

/// Arma Reforger Tools / Enfusion Workbench executable role.
pub struct ReforgerWorkbench;

impl ExecutableTarget for ReforgerWorkbench {
    const APP_ID: NonZeroU32 = REFORGER_TOOLS_APP_ID;
    const EXECUTABLES: &'static [&'static str] = &[
        "Workbench/ArmaReforgerWorkbenchSteamDiag.exe",
        "ArmaReforgerWorkbenchSteamDiag.exe",
    ];
}

/// Resolved Arma Reforger dedicated-server binary.
///
/// This is the binary acquisition drives: the one sanctioned Workshop
/// downloader that runs without the game client.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ServerBinary {
    app: AppInstall,
    executable: ExecutablePath,
}

impl ServerBinary {
    /// Generic Steam installation evidence backing this role.
    #[must_use]
    pub const fn app(&self) -> &AppInstall {
        &self.app
    }

    /// Canonical installation directory containing the binary.
    #[must_use]
    pub fn install_dir(&self) -> &Path {
        self.app.path()
    }

    /// Preferred validated dedicated-server executable.
    #[must_use]
    pub fn path(&self) -> &Path {
        self.executable.path()
    }

    /// Installed build identity for this role's Steam app.
    ///
    /// See [`GameBinary::build`] for what this does and does not identify.
    pub fn build(&self) -> Result<SteamContentSignal, ContentSignalErr> {
        self.app.content_signal()
    }

    /// Product version advertised by the executable itself.
    ///
    /// See [`GameBinary::version`].
    pub fn version(&self) -> Result<Option<FileVersion>, VersionErr> {
        self.executable.version()
    }
}

/// Resolved Arma Reforger game binary and the installation around it.
///
/// Carries no dedicated-server binary: the server is a separate Steam app
/// with its own installation directory, resolved through
/// [`Installation::server`].
///
/// Despite the generic name, this can resolve to any of
/// [`ReforgerGame::EXECUTABLES`] — see that type's doc for why only one of
/// them is currently launch-qualified downstream. Resolving one here is
/// not a guarantee it can be launched.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct GameBinary {
    app: AppInstall,
    addons_dir: PathBuf,
    executable: ExecutablePath,
}

impl GameBinary {
    /// Generic Steam installation evidence backing this role.
    #[must_use]
    pub const fn app(&self) -> &AppInstall {
        &self.app
    }

    /// Canonical game installation directory.
    #[must_use]
    pub fn install_dir(&self) -> &Path {
        self.app.path()
    }

    /// Validated base-game add-ons directory with a contained resolved target.
    ///
    /// Every Enfusion project depends on the base game, so this directory
    /// provides the add-on GUIDs that dependency resolution must treat as
    /// already satisfied.
    #[must_use]
    pub fn addons_dir(&self) -> &Path {
        &self.addons_dir
    }

    /// Preferred validated game executable.
    #[must_use]
    pub fn path(&self) -> &Path {
        self.executable.path()
    }

    /// Installed build identity for this role's Steam app.
    ///
    /// Derived from the Steam app manifest's build and installed-depot IDs.
    /// It changes on every update to *this* app, so it detects that the app
    /// changed — but build IDs are per-app counters, so comparing one role's
    /// against another's is meaningless. Use [`Self::version`] to compare
    /// roles.
    ///
    /// Rereads the manifest, so it fails while Steam is mid-update rather
    /// than reporting a build that is being replaced.
    pub fn build(&self) -> Result<SteamContentSignal, ContentSignalErr> {
        self.app.content_signal()
    }

    /// Product version advertised by the executable itself.
    ///
    /// The version Bohemia publishes, read from the file on disk without
    /// running it, and the value that is comparable across the three roles:
    /// game, server, and Workbench ship the same product version even
    /// though their Steam build IDs are unrelated. It is also the format
    /// installed add-ons record as the game version they target.
    pub fn version(&self) -> Result<Option<FileVersion>, VersionErr> {
        self.executable.version()
    }
}

/// Resolved Enfusion Workbench binary and the installation around it.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkbenchBinary {
    app: AppInstall,
    executable: ExecutablePath,
}

impl WorkbenchBinary {
    /// Generic Steam installation evidence backing this role.
    #[must_use]
    pub const fn app(&self) -> &AppInstall {
        &self.app
    }

    /// Canonical Tools installation directory.
    #[must_use]
    pub fn install_dir(&self) -> &Path {
        self.app.path()
    }

    /// Preferred validated Enfusion Workbench executable.
    #[must_use]
    pub fn path(&self) -> &Path {
        self.executable.path()
    }

    /// Installed build identity for this role's Steam app.
    ///
    /// Tracks the Tools app, which Steam updates independently of the game.
    /// See [`GameBinary::build`] for what it does and does not identify.
    pub fn build(&self) -> Result<SteamContentSignal, ContentSignalErr> {
        self.app.content_signal()
    }

    /// Product version advertised by the executable itself.
    ///
    /// Comparing this against [`GameBinary::version`] is how Workbench/game
    /// skew is detected; their Steam build IDs cannot be compared.
    pub fn version(&self) -> Result<Option<FileVersion>, VersionErr> {
        self.executable.version()
    }
}

/// Immutable snapshot of the Reforger software installed on this machine.
///
/// Carries complete generic Steam evidence alongside product-specific
/// executable reports, so a consumer can report exactly why a role failed
/// to resolve rather than only that it did.
#[derive(Clone, Debug)]
pub struct Installation {
    steam: Discovery,
    game: MatchReport,
    server: MatchReport,
    workbench: MatchReport,
    validated_games: Vec<ValidatedGame>,
    install_diagnostics: Vec<Diagnostic>,
}

#[derive(Clone, Debug)]
struct ValidatedGame {
    app: AppInstall,
    executable: ExecutablePath,
    addons_dir: PathBuf,
}

impl Installation {
    /// Locate Steam automatically and evaluate all Reforger roles.
    ///
    /// Performs blocking filesystem work. Call it again to refresh; the
    /// returned value never changes on its own.
    pub fn resolve() -> Result<Self, InstallErr> {
        Self::from_steam(Discovery::discover())
    }

    /// Load explicit Steam roots and evaluate all Reforger roles.
    pub fn resolve_from<I, P>(roots: I) -> Result<Self, InstallErr>
    where
        I: IntoIterator<Item = P>,
        P: Into<PathBuf>,
    {
        Self::from_steam(Discovery::discover_from(roots))
    }

    /// Evaluate Reforger roles against an already loaded Steam inventory.
    pub fn from_steam(steam: Discovery) -> Result<Self, InstallErr> {
        let game_query = Self::query::<ReforgerGame>(EngineRole::Game)?;
        let server_query = Self::query::<ReforgerServer>(EngineRole::Dedicated)?;
        let workbench_query = Self::query::<ReforgerWorkbench>(EngineRole::Workbench)?;
        let game = steam.resolve_executable(&game_query);
        let server = steam.resolve_executable(&server_query);
        let workbench = steam.resolve_executable(&workbench_query);
        let (validated_games, install_diagnostics) = validate_games(&game);

        Ok(Self {
            steam,
            game,
            server,
            workbench,
            validated_games,
            install_diagnostics,
        })
    }

    /// Generic Steam inventory, attempts, and scan diagnostics.
    #[must_use]
    pub const fn steam(&self) -> &Discovery {
        &self.steam
    }

    /// Arma Reforger game executable report.
    #[must_use]
    pub const fn game_report(&self) -> &MatchReport {
        &self.game
    }

    /// Optional dedicated-server executable report.
    #[must_use]
    pub const fn server_report(&self) -> &MatchReport {
        &self.server
    }

    /// Enfusion Workbench executable report.
    #[must_use]
    pub const fn workbench_report(&self) -> &MatchReport {
        &self.workbench
    }

    /// Product-specific path diagnostics produced after executable matching.
    #[must_use]
    pub fn install_diagnostics(&self) -> &[Diagnostic] {
        &self.install_diagnostics
    }

    /// Iterate over all generic, role-query, and product-path diagnostics once.
    pub fn diagnostics(&self) -> impl Iterator<Item = &Diagnostic> {
        self.steam
            .diagnostics()
            .iter()
            .chain(self.game.query_diagnostics())
            .chain(self.server.query_diagnostics())
            .chain(self.workbench.query_diagnostics())
            .chain(self.install_diagnostics.iter())
    }

    /// Iterate over diagnostics relevant to selecting a game installation.
    pub fn game_diagnostics(&self) -> impl Iterator<Item = &Diagnostic> {
        self.steam
            .diagnostics()
            .iter()
            .chain(self.game.query_diagnostics())
            .chain(self.install_diagnostics.iter())
    }

    /// Reduce the game report to one usable binary.
    ///
    /// Scan diagnostics may still describe failed siblings. The selected
    /// match remains usable when its own paths validate.
    pub fn game(&self) -> Result<GameBinary, InstallErr> {
        if self.game.matches().is_empty() {
            let Err(source) = self.game.unique() else {
                return Err(InstallErr::NoUsableInstall {
                    target: EngineRole::Game,
                    matches: 0,
                });
            };
            return Err(InstallErr::Match {
                target: EngineRole::Game,
                source,
            });
        }
        let validated = match self.validated_games.as_slice() {
            [] => {
                return Err(InstallErr::NoUsableInstall {
                    target: EngineRole::Game,
                    matches: self.game.matches().len(),
                });
            }
            [validated] => validated,
            matches => {
                return Err(InstallErr::AmbiguousInstall {
                    target: EngineRole::Game,
                    matches: matches.len(),
                });
            }
        };
        Ok(GameBinary {
            app: validated.app.clone(),
            addons_dir: validated.addons_dir.clone(),
            executable: validated.executable.clone(),
        })
    }

    /// Reduce the dedicated-server report to one usable binary.
    ///
    /// Independent of [`Installation::game`] in both directions: the server
    /// is its own Steam app, so it can be installed without the game and the
    /// game can be installed without it. Acquisition needs this binary
    /// regardless of whether the game installation validates.
    pub fn server(&self) -> Result<ServerBinary, InstallErr> {
        let matched = self.server.unique().map_err(|source| InstallErr::Match {
            target: EngineRole::Dedicated,
            source,
        })?;
        Ok(ServerBinary {
            app: matched.app().clone(),
            executable: matched.executable().clone(),
        })
    }

    /// Reduce the Workbench report to one usable binary.
    ///
    /// Scan diagnostics may still describe failed siblings. The selected
    /// match remains usable when its own path validates.
    pub fn workbench(&self) -> Result<WorkbenchBinary, InstallErr> {
        let matched = self
            .workbench
            .unique()
            .map_err(|source| InstallErr::Match {
                target: EngineRole::Workbench,
                source,
            })?;
        Ok(WorkbenchBinary {
            app: matched.app().clone(),
            executable: matched.executable().clone(),
        })
    }

    fn query<T: ExecutableTarget>(target: EngineRole) -> Result<ExecutableQuery, InstallErr> {
        ExecutableQuery::for_target::<T>().map_err(|source| InstallErr::Query { target, source })
    }
}

fn validate_games(report: &MatchReport) -> (Vec<ValidatedGame>, Vec<Diagnostic>) {
    let mut validated = Vec::new();
    let mut diagnostics = Vec::new();
    for matched in report.matches() {
        match validate_addons_dir(matched.app()) {
            Ok(addons_dir) => validated.push(ValidatedGame {
                app: matched.app().clone(),
                executable: matched.executable().clone(),
                addons_dir,
            }),
            Err(diagnostic) => diagnostics.push(*diagnostic),
        }
    }
    (validated, diagnostics)
}

fn validate_addons_dir(app: &AppInstall) -> Result<PathBuf, Box<Diagnostic>> {
    let canonical_install = std::fs::canonicalize(app.path()).map_err(|source| {
        Box::new(
            Diagnostic::error(
                DiscoveryStage::ValidateInstall,
                io_diagnostic_kind(&source),
                format!(
                    "could not resolve game installation '{}': {source}",
                    app.path().display()
                ),
            )
            .with_path(app.path())
            .with_app_id(app.app_id()),
        )
    })?;
    let candidate = app.path().join("addons");
    let canonical_addons = std::fs::canonicalize(&candidate).map_err(|source| {
        Box::new(
            Diagnostic::error(
                DiscoveryStage::ValidateInstall,
                io_diagnostic_kind(&source),
                format!(
                    "could not resolve add-ons directory '{}': {source}",
                    candidate.display()
                ),
            )
            .with_path(candidate.clone())
            .with_app_id(app.app_id()),
        )
    })?;
    if !canonical_addons.is_dir() {
        return Err(Box::new(
            Diagnostic::error(
                DiscoveryStage::ValidateInstall,
                DiagnosticKind::InvalidData,
                format!("'{}' is not an add-ons directory", candidate.display()),
            )
            .with_path(candidate)
            .with_app_id(app.app_id()),
        ));
    }
    if canonical_addons == canonical_install || !canonical_addons.starts_with(&canonical_install) {
        return Err(Box::new(
            Diagnostic::error(
                DiscoveryStage::ValidateInstall,
                DiagnosticKind::OutsideBoundary,
                format!(
                    "add-ons directory '{}' resolves outside game installation '{}'",
                    canonical_addons.display(),
                    canonical_install.display()
                ),
            )
            .with_path(canonical_addons)
            .with_app_id(app.app_id()),
        ));
    }
    Ok(candidate)
}

fn io_diagnostic_kind(source: &std::io::Error) -> DiagnosticKind {
    if source.kind() == ErrorKind::NotFound {
        DiagnosticKind::NotFound
    } else {
        DiagnosticKind::Io
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "Steam fixture construction and role assertions stop with product-specific context"
)]
mod tests {
    use super::*;
    use crate::{REFORGER_APP_ID, REFORGER_SERVER_APP_ID, REFORGER_TOOLS_APP_ID};
    use std::{
        fs,
        path::{Path, PathBuf},
    };
    use steamapps_scan::{ContentSignalErr, DiagnosticKind, DiscoveryStage};

    struct SteamFixture {
        temp: tempfile::TempDir,
    }

    impl SteamFixture {
        fn new() -> Self {
            Self {
                temp: tempfile::tempdir().expect("create Steam fixture root"),
            }
        }

        fn root(&self) -> &Path {
            self.temp.path()
        }

        fn install_app(&self, app_id: NonZeroU32, install_dir: &str) -> PathBuf {
            let manifest = format!(
                "\"AppState\"\n{{\n\t\"appid\" \"{app_id}\"\n\t\"name\" \"Fixture {app_id}\"\n\t\"installdir\" \"{install_dir}\"\n}}\n"
            );
            self.file(
                &format!("steamapps/appmanifest_{app_id}.acf"),
                manifest.as_bytes(),
            );
            self.directory(&format!("steamapps/common/{install_dir}"))
        }

        /// Install an app whose manifest carries everything a content signal
        /// needs: Steam's fully-installed state, a build ID, and one
        /// installed depot.
        fn install_app_fully(
            &self,
            app_id: NonZeroU32,
            install_dir: &str,
            build_id: u64,
        ) -> PathBuf {
            let manifest = format!(
                "\"AppState\"\n{{\n\t\"appid\" \"{app_id}\"\n\t\"name\" \"Fixture {app_id}\"\n\t\"installdir\" \"{install_dir}\"\n\t\"StateFlags\" \"4\"\n\t\"buildid\" \"{build_id}\"\n\t\"InstalledDepots\"\n\t{{\n\t\t\"3\"\n\t\t{{\n\t\t\t\"manifest\" \"800\"\n\t\t}}\n\t}}\n}}\n"
            );
            self.file(
                &format!("steamapps/appmanifest_{app_id}.acf"),
                manifest.as_bytes(),
            );
            self.directory(&format!("steamapps/common/{install_dir}"))
        }

        fn directory(&self, relative: &str) -> PathBuf {
            let path = self.root().join(relative);
            fs::create_dir_all(&path).expect("create Steam fixture directory");
            path
        }

        fn file(&self, relative: &str, bytes: &[u8]) -> PathBuf {
            let path = self.root().join(relative);
            fs::create_dir_all(path.parent().expect("fixture file has a parent"))
                .expect("create Steam fixture file parent");
            fs::write(&path, bytes).expect("write Steam fixture file");
            path
        }
    }

    #[test]
    fn explicit_steam_evidence_maps_each_product_to_its_own_role() {
        let steam = SteamFixture::new();
        let game_dir = steam.install_app(REFORGER_APP_ID, "Game");
        let game_addons = steam.directory("steamapps/common/Game/addons");
        let game_executable = steam.file("steamapps/common/Game/ArmaReforgerSteamDiag.exe", b"");
        let server_dir = steam.install_app(REFORGER_SERVER_APP_ID, "Server");
        let server_name = ReforgerServer::EXECUTABLES
            .first()
            .expect("the server role lists this platform's executables");
        let server_executable = steam.file(&format!("steamapps/common/Server/{server_name}"), b"");
        let workbench_dir = steam.install_app(REFORGER_TOOLS_APP_ID, "Tools");
        let preferred_workbench = steam.file(
            "steamapps/common/Tools/Workbench/ArmaReforgerWorkbenchSteamDiag.exe",
            b"",
        );
        steam.file(
            "steamapps/common/Tools/ArmaReforgerWorkbenchSteamDiag.exe",
            b"",
        );

        let installation =
            Installation::resolve_from([steam.root()]).expect("resolve explicit Steam fixture");
        let game = installation.game().expect("resolve game role");
        let server = installation.server().expect("resolve server role");
        let workbench = installation.workbench().expect("resolve Workbench role");

        assert_eq!(game.app().app_id(), REFORGER_APP_ID);
        assert_eq!(game.install_dir(), game_dir);
        assert_eq!(game.addons_dir(), game_addons);
        assert_eq!(game.path(), game_executable);
        assert_eq!(server.app().app_id(), REFORGER_SERVER_APP_ID);
        assert_eq!(server.install_dir(), server_dir);
        assert_eq!(server.path(), server_executable);
        assert_eq!(workbench.app().app_id(), REFORGER_TOOLS_APP_ID);
        assert_eq!(workbench.install_dir(), workbench_dir);
        assert_eq!(workbench.path(), preferred_workbench);
    }

    #[test]
    fn a_game_executable_without_an_addons_directory_is_not_usable() {
        let steam = SteamFixture::new();
        steam.install_app(REFORGER_APP_ID, "Game");
        steam.file("steamapps/common/Game/ArmaReforgerSteamDiag.exe", b"");
        let installation =
            Installation::resolve_from([steam.root()]).expect("resolve explicit Steam fixture");

        let error = installation
            .game()
            .expect_err("product validation requires the base-game add-ons directory");

        assert!(matches!(
            error,
            InstallErr::NoUsableInstall {
                target: EngineRole::Game,
                matches: 1
            }
        ));
        assert!(installation.install_diagnostics().iter().any(|diagnostic| {
            diagnostic.stage == DiscoveryStage::ValidateInstall
                && diagnostic.kind == DiagnosticKind::NotFound
                && diagnostic.app_id == Some(REFORGER_APP_ID)
        }));
    }

    /// The three states a role can be in are three different answers, and a
    /// caller has to be able to tell them apart: resolved and fully read,
    /// resolved with a part it could not read, and not resolved at all.
    #[test]
    fn role_detail_separates_resolution_failure_from_detail_failure() {
        let steam = SteamFixture::new();
        let game_dir = steam.install_app_fully(REFORGER_APP_ID, "Game", 23_758_462);
        steam.directory("steamapps/common/Game/addons");
        let game_executable = steam.file("steamapps/common/Game/ArmaReforgerSteamDiag.exe", b"");
        // A manifest with no build ID: installed, resolvable, and unreadable
        // as a content signal — what Steam leaves behind mid-update.
        steam.install_app(REFORGER_TOOLS_APP_ID, "Tools");
        steam.file(
            "steamapps/common/Tools/Workbench/ArmaReforgerWorkbenchSteamDiag.exe",
            b"",
        );
        // No dedicated server is installed at all.
        let installation =
            Installation::resolve_from([steam.root()]).expect("resolve explicit Steam fixture");

        let details = installation.details();

        assert_eq!(details.len(), 3);
        let role = |target| {
            details
                .iter()
                .find(|detail| detail.target() == target)
                .expect("every role is reported")
        };

        let game = role(EngineRole::Game);
        assert_eq!(game.target(), EngineRole::Game);
        assert_eq!(game.app_id(), REFORGER_APP_ID);
        let resolved = game.resolved().expect("the game role resolves");
        assert_eq!(resolved.install_dir(), game_dir);
        assert_eq!(resolved.path(), game_executable);
        assert_eq!(
            resolved.addons_dir(),
            Some(game_dir.join("addons").as_path())
        );
        assert_eq!(
            resolved
                .build()
                .expect("a fully installed manifest yields a signal")
                .value(),
            format!("appid={REFORGER_APP_ID};buildid=23758462;depots=3:800")
        );
        // A fixture executable carries no version resource, which is the
        // absence the API reports as `Ok(None)` rather than as a failure.
        assert_eq!(
            resolved
                .version()
                .expect("an executable with no version resource is not an error"),
            None
        );

        let workbench = role(EngineRole::Workbench);
        let resolved = workbench
            .resolved()
            .expect("the Workbench role still resolves");
        assert!(
            resolved.addons_dir().is_none(),
            "only the game validates one"
        );
        let error = resolved
            .build()
            .expect_err("a manifest with no build ID is not a content signal");
        assert!(matches!(error, ContentSignalErr::Parse { .. }), "{error}");

        let server = role(EngineRole::Dedicated);
        assert_eq!(server.app_id(), REFORGER_SERVER_APP_ID);
        let error = server
            .resolved()
            .expect_err("no dedicated server is installed");
        assert!(
            matches!(
                error,
                InstallErr::Match {
                    target: EngineRole::Dedicated,
                    ..
                }
            ),
            "{error}"
        );
    }

    #[test]
    fn two_valid_game_installations_are_ambiguous() {
        let first = SteamFixture::new();
        let second = SteamFixture::new();
        for steam in [&first, &second] {
            steam.install_app(REFORGER_APP_ID, "Game");
            steam.directory("steamapps/common/Game/addons");
            steam.file("steamapps/common/Game/ArmaReforgerSteamDiag.exe", b"");
        }
        let installation = Installation::resolve_from([first.root(), second.root()])
            .expect("resolve both explicit Steam fixtures");

        let error = installation
            .game()
            .expect_err("two usable game installs must not be guessed between");

        assert!(matches!(
            error,
            InstallErr::AmbiguousInstall {
                target: EngineRole::Game,
                matches: 2
            }
        ));
    }
}
