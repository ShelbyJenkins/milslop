//! What a launch did, as a vocabulary.
//!
//! Separate from [`crate::launch::error`] on purpose: an outcome is not a
//! failure. [`GameOutcome::WorldNotFound`] is a thing the engine *did*, and
//! whether that counts as an error is the caller's judgement — a diagnostic
//! tool wants the verdict, a launch command wants a refusal. Keeping the
//! vocabulary on the success side lets both read the same value.
//!
//! The evidence base is the 2026-08-12 live pass (`LAUNCH_ARGS.md` §8.5, §9)
//! and the `console.log` captures it left behind. Every variant here
//! corresponds to a signature observed there; none is speculative.

use crate::launch::runtime::log::{LogFinding, LogSignal};

/// What a run of the **game side** did, read back from the log.
///
/// Covers the game client, a listen server, and the dedicated server — one
/// type rather than three because they are one engine emitting one set of
/// signals. `LAUNCH_ARGS.md` §9.3 established that live: the dedicated
/// server writes the same `CLI Params:` echo into the same
/// `<root>/logs/logs_<ts>/console.log` layout, and the client's whole
/// find-the-log-and-classify path generalizes to it unchanged. §9.1's
/// observed server failure — base add-on `58D0FB3206B6F859` missing when the
/// working directory is wrong — is [`Self::AddonMissingFatal`], the same
/// variant a client reaches for the same reason.
///
/// Where the roles *do* diverge is how long each may take to get here, which
/// is [`crate::launch::readiness::ReadinessTimeout`]'s concern, not this
/// type's.
///
/// Explicitly **not** the Workbench, which reaches a different kind of
/// success entirely — see [`WorkbenchStartup`].
///
/// # Qualification
///
/// All four variants are evidenced for the game client (§8.5, ten captures).
/// The dedicated server is evidenced for the log path and for
/// [`Self::AddonMissingFatal`], but no capture pins its success line. The
/// listen server's own engine selector is not qualified at all. Both gaps
/// are about whether a role *reaches* these outcomes, not about the outcomes
/// being wrong.
///
/// Deliberately narrower than "every state the engine can reach". These are
/// the four terminal states a run settles into; a run that has not settled
/// is represented by the absence of one rather than by a fifth variant.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum GameOutcome {
    /// The mission reached its playing state. Measurably slower than a menu
    /// boot (~15 s vs ~4.5 s), which is why readiness budgets differ by
    /// target rather than sharing one number.
    MissionLoaded,
    /// A world loaded but has no game mode. The expected end state of a menu
    /// boot. Reached after a mission was requested, it is an anomaly rather
    /// than an engine failure — the mission's own world has no game mode
    /// wired, which is a content bug worth surfacing distinctly.
    WorldLoadedNoGameMode,
    /// The requested world or mission does not resolve. Terminal; the
    /// process exits on its own.
    WorldNotFound,
    /// The requested add-on does not resolve. Terminal; the process exits on
    /// its own. Kept distinct from [`Self::WorldNotFound`] because the log
    /// line names which input was bad, and collapsing them throws that away.
    AddonMissingFatal,
}

impl GameOutcome {
    /// The outcome a settling log signal announces; `None` for every
    /// signal that is not a game-side terminal outcome.
    ///
    /// The one spelling of the signal→outcome mapping: the sessions'
    /// supervision loop and the post-hoc [`Self::classify`] both read
    /// it, so the two paths cannot disagree about what a line means.
    #[must_use]
    pub const fn from_signal(signal: LogSignal) -> Option<Self> {
        match signal {
            LogSignal::GameMissionLoaded => Some(Self::MissionLoaded),
            // Two signals, one outcome: the engine states the condition
            // directly ("No GameMode present…") and then reports its
            // consequence ("Entered main menu."). Completed runs emit
            // both; accepting either is what lets a run stopped between
            // them still classify.
            LogSignal::GameNoGameMode | LogSignal::GameEnteredMenu => {
                Some(Self::WorldLoadedNoGameMode)
            }
            LogSignal::GameWorldNotFound => Some(Self::WorldNotFound),
            LogSignal::GameAddonMissing => Some(Self::AddonMissingFatal),
            // Spelled out rather than wildcarded so that adding a signal
            // to the triage table forces a decision here: is the new
            // line a terminal game outcome, or evidence of something
            // else? A wildcard would silently answer "something else".
            LogSignal::CliParams
            | LogSignal::WorldLoaded
            | LogSignal::UnknownApiFunc
            | LogSignal::ApiCallFailed
            | LogSignal::AddonDependencyFailure
            | LogSignal::ScriptModuleCompileFailure
            | LogSignal::GamelibInitFailure
            | LogSignal::Crashed
            | LogSignal::CrashReporterStarted
            | LogSignal::ScriptError
            | LogSignal::StartupComplete
            | LogSignal::ServerAddonsReady
            | LogSignal::MilSlopHostStarted
            | LogSignal::JoinConnectFailed
            | LogSignal::JoinAddressMissing
            | LogSignal::GameInitFailed => None,
        }
    }

    /// Read a game-side run's verdict out of log content this crate did
    /// not supervise — the re-attachment counterpart of the verdict the
    /// sessions read live, for a run whose spawn handle is gone.
    ///
    /// `None` means nothing conclusive has appeared **yet** — an empty
    /// log, a boot still in progress, or a run stopped before it
    /// settled. That is a real and common state: of the ten captured
    /// live runs behind this vocabulary, three were stopped by hand
    /// mid-boot and legitimately have no terminal signal. A caller
    /// polling toward a deadline should treat `None` as "keep waiting",
    /// and only a deadline with `None` still standing as a failure.
    ///
    /// A verdict is not a triage: a run condemned by a failure signal
    /// (a crash, `GameInitFailed`) settles into no outcome and answers
    /// `None` here — [`crate::launch::runtime::log::session_findings`] is where those
    /// signals surface.
    ///
    /// Scans in reverse so the **last** outcome line wins. The four
    /// outcomes are terminal states of a single run, so the most recent
    /// one is the real verdict. In practice no captured run contains two
    /// competing outcome families at all — the reverse scan matters only
    /// for a log that has been appended to or truncated oddly.
    ///
    /// The finding rides along verbatim because the matched line names
    /// the specific world or add-on involved, and that detail is the
    /// whole reason to surface a verdict at all.
    #[must_use]
    pub fn classify(log_content: &str) -> Option<(Self, LogFinding)> {
        crate::launch::runtime::log::triage(log_content)
            .into_iter()
            .rev()
            .find_map(|finding| Self::from_signal(finding.signal).map(|outcome| (outcome, finding)))
    }
}

/// What a Workbench launch's log says about its startup.
///
/// The log-only half of Workbench readiness. The other half — scripts
/// compiled, projects loaded, helper add-on answering — is a conversation
/// with a running Workbench over its NET API, and is deliberately not
/// modelled in this crate.
///
/// Two variants where [`GameOutcome`] has four, and that asymmetry is the
/// reason the two are separate types rather than one: the game side has
/// non-fatal outcomes nobody asked for, and the Workbench's log has no
/// middle ground between initialized and condemned.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum WorkbenchStartup {
    /// `Workbench startup took: … ms` appeared and nothing condemned the run.
    ///
    /// Emphatically **not** "the Workbench is usable". Application init
    /// completing is the strongest claim a log alone supports; whether
    /// scripts compiled and the requested project loaded is only answerable
    /// by asking the process. Treating this as full readiness is the mistake
    /// this doc comment exists to prevent.
    Initialized,
    /// A terminal signal appeared.
    ///
    /// Expected to outrank [`Self::Initialized`] wherever both are present,
    /// because a Workbench that crashed after initializing did still crash.
    Failed { finding: Box<LogFinding> },
}

/// Whether a launched process outlived the verdict passed on it.
///
/// Carried explicitly rather than inferred from a terminal outcome. A
/// terminal outcome means the engine *will* end the process, not that it
/// already has, and reading the log in that window would record a running
/// process as gone. The two facts come from two different sources — the log
/// and the process handle — so they are two values.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum ProcessState {
    /// The process was still running when its state was last observed.
    Running,
    /// The process had exited. `None` where the platform reported no code,
    /// which is not the same as a zero exit and must not be rendered as one.
    Exited { code: Option<i32> },
}

/// What a stop attempt achieved.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum StopOutcome {
    /// The process had already exited when the stop began. Not a failure.
    AlreadyExited,
    /// A close request was honored and the process exited on its own.
    ClosedGracefully { waited: std::time::Duration },
    /// The grace period elapsed with the process still running. A caller
    /// that gets this back must not treat it as license to kill on the
    /// process's behalf — the process is exactly as it was. Only an explicit
    /// force stop ends it from here, which is why this is not spelled as an
    /// error: nothing malfunctioned.
    ///
    /// Not produced by this crate's own settle, which escalates to
    /// termination when the grace expires; kept for graceful-only stops,
    /// which a holder of a process this crate did not spawn will need.
    TimedOut { waited: std::time::Duration },
    /// The process was terminated outright — including a settle whose
    /// close request went unhonored for the whole grace. Both endings
    /// are live-observed for the game client's menu: `LAUNCH_ARGS.md`
    /// §8.2 measured an ignored close, the 2026-08-16 suite a graceful
    /// one, so neither may be assumed.
    ForceKilled,
    /// The process ended while this stop was waiting, but not because of
    /// a close request — none was ever delivered (no window accepted the
    /// post before the exit).
    ///
    /// Distinct from [`Self::ClosedGracefully`] because that variant claims a
    /// close request was honored and this one proves the opposite: an exit
    /// with no delivered request cannot have honored one. The remaining
    /// ambiguity — a *delivered* request followed by an exit something else
    /// caused — is not observable from one process, and is credited to the
    /// request.
    EndedConcurrently { waited: std::time::Duration },
}

#[cfg(test)]
mod tests {
    use super::*;

    // Every fixture below is a verbatim line from the 2026-08-12 capture in
    // the game profile's log directory, copied off disk rather than retyped
    // from prose.

    const MISSION_LOADED: &str = "\
17:13:46.716 DEFAULT      : [SaveGameManager] Starting new playthrough nr.0 '' for mission '{ECC61978EDCC2B5A}Missions/23_Campaign.conf'.\n\
17:13:47.312 WORLD        : Entities load '$ArmaReforger:worlds/MP/CTI_Campaign_Eden.ent'\n\
17:13:58.332   SCRIPT       : SCR_BaseGameMode::OnGameStateChanged = GAME\n";

    const MENU_BOOT: &str = "\
16:54:45.317  WORLD        : WORLD        : Entities load 'worlds/MainMenuWorld/MainMenuWorld.ent'\n\
16:54:45.813 DEFAULT      : Entered main menu.\n\
16:54:45.915 DEFAULT   (W): No GameMode present in the world, using fallback logic!\n";

    const WORLD_NOT_FOUND: &str = "\
17:22:53.486 ENGINE    (E): Unable to set world file to 'worlds/DoesNotExist_Bogus123.ent'. File not found!\n";

    const ADDON_MISSING: &str = "\
16:45:55.661 ENGINE    (E): Game addon '58D0FB3206B6F859' not found\n";

    /// The four captured terminal states classify to their outcomes, and
    /// the finding carries the condemning line verbatim.
    #[test]
    fn each_captured_terminal_state_classifies_to_its_outcome() {
        let classify = |log: &str| GameOutcome::classify(log).map(|(outcome, _)| outcome);
        assert_eq!(classify(MISSION_LOADED), Some(GameOutcome::MissionLoaded));
        assert_eq!(
            classify(MENU_BOOT),
            Some(GameOutcome::WorldLoadedNoGameMode)
        );
        assert_eq!(classify(WORLD_NOT_FOUND), Some(GameOutcome::WorldNotFound));
        assert_eq!(
            classify(ADDON_MISSING),
            Some(GameOutcome::AddonMissingFatal)
        );

        let finding = GameOutcome::classify(ADDON_MISSING).map(|(_, finding)| finding);
        assert!(
            finding
                .as_ref()
                .is_some_and(|finding| finding.line.contains("58D0FB3206B6F859")),
            "the finding names the bad input: {finding:?}"
        );
    }

    /// `logs_2026-08-12_17-24-08`: an explicit `MainMenuWorld` path loaded,
    /// reported no game mode, and was stopped before any `Entered main
    /// menu.` appeared. Matching only the menu line would report "nothing
    /// happened" about a world that demonstrably loaded.
    #[test]
    fn a_world_that_loaded_without_the_menu_line_still_classifies() {
        let log = "\
17:24:12.321  WORLD        : WORLD        : Entities load '$ArmaReforger:worlds/MainMenuWorld/MainMenuWorld.ent'\n\
17:24:12.620 DEFAULT   (W): No GameMode present in the world, using fallback logic!\n";
        assert_eq!(
            GameOutcome::classify(log).map(|(outcome, _)| outcome),
            Some(GameOutcome::WorldLoadedNoGameMode)
        );
    }

    /// `None` is "nothing conclusive yet", never a default verdict: an
    /// unsettled boot (`logs_2026-08-12_17-21-08` truncated to its real
    /// prefix), an empty log, and the baseline `(E)`-tagged noise every
    /// clean run emits (`LAUNCH_ARGS.md` §8.6) all stay unclassified.
    #[test]
    fn inconclusive_logs_classify_as_nothing_yet() {
        let unsettled = "\
17:21:08.586 ENGINE       : CLI Params: -noSplash -noThrow -addons 58D0FB3206B6F859 -world Missions/23_Campaign.conf\n\
17:21:12.601 WORLD        : Entities load '$ArmaReforger:worlds/MP/CTI_Campaign_Eden.ent'\n";
        assert_eq!(GameOutcome::classify(unsettled), None);
        assert_eq!(GameOutcome::classify(""), None);

        let noise = "\
GUI (E): Unknown class 'SCR_WidgetExportRuleRoot' at offset 12\n\
PATHFINDING(E): Incorrect tile position calculated for idx: 4\n";
        assert_eq!(GameOutcome::classify(noise), None);
    }

    #[test]
    fn the_last_outcome_wins_over_an_earlier_one() {
        let mut log = String::from(MENU_BOOT);
        log.push_str(WORLD_NOT_FOUND);
        assert_eq!(
            GameOutcome::classify(&log).map(|(outcome, _)| outcome),
            Some(GameOutcome::WorldNotFound),
            "a later terminal signal must override an earlier one"
        );
    }
}
