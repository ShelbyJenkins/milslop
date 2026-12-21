#![expect(
    clippy::expect_used,
    clippy::panic,
    clippy::print_stdout,
    clippy::print_stderr,
    reason = "the deferred live-validation suite uses fail-fast test oracles and prints qualification evidence for the operator"
)]

//! enfusion-logistics - Live launch drivers
//! ========================================
//!
//! The live half of this crate's verification: each test spawns a real
//! Reforger binary through the public session API and reads the verdict
//! back from the run's own evidence. Extracted from the MCP-era live
//! drivers so the launch coverage lives with the crate that owns
//! launching; what stayed behind there is the MCP tool contract, not
//! the engine behavior.
//!
//! Every test is `#[ignore]`d and additionally gated on
//! [`LIVE_GATE_VAR`], the same gate the repository's other
//! live suites use, so an ordinary `cargo test` never reaches a real
//! binary. The gate, the one-boot-at-a-time lock, and the scratch
//! profiles come from [`enfusion_logistics::testkit`]; the launch
//! targets are scratch copies installed by [`enfusion_logistics::testkit::fixtures`]
//! guards — never the checked-in tree, which the engine would write
//! resource databases into.
//!
//! ## Requirements
//!
//! - Windows, with the game client, dedicated server, and Workbench
//!   installed through Steam.
//! - The dedicated driver additionally needs at least one Workshop
//!   add-on in the client's download directory to vendor and pin.
//! - [`LIVE_GATE_VAR`] set to `1`.
//!
//! ```text
//! DUCT_TALE_RUN_LIVE_WORKBENCH=1 \
//! cargo test -p enfusion-logistics --features testkit --test live_launch -- --ignored --nocapture --test-threads=1
//! ```

#![cfg(windows)]

use std::{num::NonZeroU16, path::Path, sync::MutexGuard, time::Duration};

use enfusion_logistics::{
    Acquire, AddonProvenance, AddonStore, EndpointAttribution, EndpointConfig, EndpointSource,
    EngineRole, GameOutcome, LaunchErr, LaunchOrigin, LaunchPlan, LaunchProfile, PortHolder,
    PreflightErr, ProcessState, ProjectRef, ReadinessErr, ReadinessTimeout, StopOutcome,
    WorkbenchEndpoints,
    launch::{
        arguments::workbench::{self as wb, navmesh_generator_main},
        dedicated::DedicatedSession,
        game::{ClientTarget, GameMode, GameSession, MissionRef},
        runtime::{host, log::LogSignal},
        workbench::{
            ModuleLoad, ModuleOpen, NavmeshJob, PackJob, ValidateJob, ValidateVerdict,
            WorkbenchSession,
        },
    },
    testkit::{
        LIVE_GATE_VAR,
        fixtures::{self, ScratchFixture},
        live_enabled, live_serial, scratch_profile,
    },
};

/// The base game's own campaign scenario — the reference the
/// planning layer's acquisition path hosts against, live-proven there
/// and in this crate's ledger runs.
const BASE_SCENARIO: &str = "{ECC61978EDCC2B5A}Missions/23_Campaign.conf";

fn skip(reason: &str) {
    eprintln!("skipping: {reason}");
}

/// Apply the suite's two independent execution guards in one place:
/// explicit operator opt-in, then one engine boot at a time.
fn live_guard(driver: &str) -> Option<MutexGuard<'static, ()>> {
    if live_enabled() {
        Some(live_serial())
    } else {
        skip(&format!("set {LIVE_GATE_VAR}=1 to run the {driver} driver"));
        None
    }
}

fn workbench_session(plan: &LaunchPlan) -> Result<WorkbenchSession<'_>, PreflightErr> {
    WorkbenchSession::new(plan, LaunchOrigin::Cli)
}

/// The fixture world, in the bare addon-relative form the engine
/// live-resolved (2026-08-16): `-load` with this spelling loaded
/// `$DuctFixtureAssets:Worlds/DTF_SaveTarget.ent` five seconds into
/// the boot.
const FIXTURE_WORLD: &str = fixtures::SAVE_TARGET_WORLD_REL;

/// Install the named fixture project under a scratch root with the
/// companions its launch has to resolve. Only the assets project
/// declares a fixture dependency; the broken project leans on the
/// base game alone.
fn scratch_fixture(label: &str, project: &str) -> ScratchFixture {
    let companions: &[&str] = if project == fixtures::ASSETS_PROJECT_ID {
        &fixtures::ASSETS_DEPENDENCIES
    } else {
        &[]
    };
    ScratchFixture::install_with_companions(label, project, companions)
        .expect("install the fixture project under a scratch root")
}

/// A plan against a fresh scratch install of the assets fixture, in the
/// role's default profile. The guard rides along in the return: the
/// engine reads the root for the whole run, so the plan must never
/// outlive it.
fn fixture_plan(label: &str, role: EngineRole) -> (ScratchFixture, AddonStore, LaunchPlan) {
    let fixture = scratch_fixture(label, fixtures::ASSETS_PROJECT_ID);
    let mut store = AddonStore::discover().expect("discover the store and installation");
    let plan = store
        .prepare(
            role,
            ProjectRef::Gproj(fixture.gproj().to_path_buf()),
            Acquire::Refuse,
        )
        .expect("the fixture project resolves against this host");
    (fixture, store, plan)
}

/// [`fixture_plan`] with an explicit profile and launch target. Same
/// guard rule: hold the returned fixture for the life of the run.
fn fixture_plan_in_profile(
    label: &str,
    role: EngineRole,
    profile: &Path,
    project: &str,
) -> (ScratchFixture, LaunchPlan) {
    let fixture = scratch_fixture(label, project);
    let mut store = AddonStore::discover().expect("discover the store and installation");
    let plan = store
        .prepare_in_profile(
            role,
            ProjectRef::Gproj(fixture.gproj().to_path_buf()),
            Acquire::Refuse,
            profile.to_path_buf(),
        )
        .expect("the fixture project resolves against this host");
    (fixture, plan)
}

/// The client boots the fixture checkout to the menu **in a scratch
/// profile**, from the fixture checkout, and is
/// stopped clean.
///
/// Ledger item 3 as a repeatable driver, now also driving the
/// profile-in-the-plan flow live: the plan records the scratch
/// directory, the session reads `-profile` off it, and the fresh
/// profile contributes no implicit root.
#[test]
#[ignore = "starts a real game client; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
fn client_boots_the_fixture_to_the_menu_in_a_scratch_profile() {
    let Some(_serial) = live_guard("client") else {
        return;
    };

    let profile = scratch_profile("menu");
    let (fixture, plan) = fixture_plan_in_profile(
        "menu",
        EngineRole::Game,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    assert_eq!(
        plan.profile(),
        &LaunchProfile::Directory(profile.clone()),
        "the plan records the profile it was resolved for"
    );
    let fixture_root =
        std::fs::canonicalize(fixture.addons_root()).expect("canonical fixture root");
    #[cfg(feature = "workshop")]
    let expected = vec![fixture_root];
    #[cfg(not(feature = "workshop"))]
    let expected = vec![
        fixture_root,
        std::fs::canonicalize(AddonStore::discover().expect("store").root())
            .expect("canonical store"),
    ];
    assert_eq!(
        plan.roots(),
        expected,
        "the fixture has no Workshop dependencies and the fresh profile adds no roots"
    );

    let report = GameSession::new(
        &plan,
        GameMode::Client(ClientTarget::Menu),
        LaunchOrigin::Cli,
    )
    .expect("a game plan with the qualified client image is accepted")
    .run()
    .expect("the menu boot settles inside its budget");

    assert_eq!(report.outcome, GameOutcome::WorldLoadedNoGameMode);
    assert!(
        report.console_log.starts_with(&profile),
        "the verdict's log lives under the scratch profile: {}",
        report.console_log.display()
    );
    let stop = report.stop.expect("run() settles the child");
    println!("client stop outcome: {stop:?}");
    assert!(
        !matches!(stop, StopOutcome::TimedOut { .. }),
        "the settle escalates instead of timing out: {stop:?}"
    );
    let _ = std::fs::remove_dir_all(&profile);
}

/// A mission reference that names nothing fails *after* spawn with the
/// evidence preserved.
///
/// The engine gives a bad relative mission `.conf` no specific outcome
/// line — no `Unable to set world file`, which is what a bad `.ent`
/// path earns — only the terminal `Unable to initialize the game`
/// before `Game destroyed.` (live 2026-08-15). The session therefore
/// condemns the run on that signal, and the failure carries the log
/// that condemned it.
#[test]
#[ignore = "starts a real game client; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
fn a_mission_that_names_nothing_fails_after_spawn_with_evidence() {
    let Some(_serial) = live_guard("failure") else {
        return;
    };

    let (_fixture, _store, plan) = fixture_plan("badmission", EngineRole::Game);
    let mission = MissionRef::explicit("Missions/DuctNoSuchMission.conf").expect("lexically valid");
    let error = GameSession::new(
        &plan,
        GameMode::Client(ClientTarget::Mission(mission)),
        LaunchOrigin::Cli,
    )
    .expect("construction accepts the plan; the mission is the engine's to judge")
    .run()
    .expect_err("a mission that does not resolve is not a started launch");

    let LaunchErr::Readiness(ReadinessErr::FatalLogSignal {
        finding,
        console_log,
        ..
    }) = error
    else {
        panic!("expected the terminal init-failure signal, got {error}");
    };
    assert_eq!(finding.signal, LogSignal::GameInitFailed);
    assert!(
        finding.line.contains("Unable to initialize the game"),
        "the finding quotes the condemning line: {}",
        finding.line
    );
    assert!(
        console_log.is_file(),
        "the failure preserves the log that condemned the run"
    );
}

/// The dedicated server reaches its ready marker hosting a Workshop
/// add-on off the vendored store, with the config pinned to the exact
/// installed revision. Ledger item 2 as a repeatable driver, now with
/// the profile carried on the plan.
#[test]
#[ignore = "starts a real dedicated server; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
fn dedicated_reaches_ready_hosting_off_the_vendored_store() {
    let Some(_serial) = live_guard("dedicated") else {
        return;
    };

    let profile = scratch_profile("ds");
    let mut store = AddonStore::discover().expect("discover the store and installation");
    // Any Workshop add-on this host holds will do; the first one whose
    // graph resolves becomes the target. Which add-ons exist is machine
    // state, not a fixture — a dedicated hosting claim needs published
    // content with a revision to pin.
    let candidates: Vec<_> = store
        .host_inventory()
        .addons()
        .iter()
        .map(enfusion_logistics::InstalledAddon::id)
        .collect();
    let mut prepared = None;
    for id in candidates.into_iter().take(20) {
        if let Ok(plan) = store.prepare_in_profile(
            EngineRole::Dedicated,
            ProjectRef::Guid(id),
            Acquire::Refuse,
            profile.clone(),
        ) {
            prepared = Some(plan);
            break;
        }
    }
    let plan = prepared.expect(
        "no installed Workshop add-on resolved; this driver needs at least one add-on in the \
         client's download directory",
    );
    assert!(
        matches!(plan.target().provenance, AddonProvenance::Store(_)),
        "the hosted target loads from the vendored store: {:?}",
        plan.target().provenance
    );
    assert!(
        plan.target().version.is_some(),
        "a Workshop target carries the exact revision the config pins"
    );

    let scenario = MissionRef::explicit(BASE_SCENARIO).expect("the base scenario is valid");
    let report = DedicatedSession::new(&plan, scenario, LaunchOrigin::Cli)
        .expect("a dedicated plan with the qualified server image and a profile is accepted")
        .run()
        .expect("the server reaches its ready marker inside the budget");

    println!("dedicated ready after: {:?}", report.waited);
    assert!(report.output_log.is_file());
    let log = std::fs::read(&report.ready_log).expect("read the server log");
    let output = String::from_utf8_lossy(&log);
    assert!(
        output.contains(LogSignal::GAME_MISSION_LOADED_MARKER),
        "the hosted mission reached its playing state"
    );
    assert!(
        !output.contains("Downloading"),
        "a launch off the vendored store downloads nothing"
    );
    let _ = std::fs::remove_dir_all(&profile);
}

/// The Workbench initializes against the fixture plan, whose emitted
/// roots include the game install's `addons` — the corrected form of
/// the refuted implicit-root assumption. Ledger item 4 as a repeatable
/// driver.
#[test]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
fn workbench_initializes_with_the_emitted_base_root() {
    let Some(_serial) = live_guard("Workbench") else {
        return;
    };

    let (_fixture, store, plan) = fixture_plan("wbinit", EngineRole::Workbench);
    let game_addons = std::fs::canonicalize(
        store
            .installation()
            .game()
            .expect("the game resolves")
            .addons_dir(),
    )
    .expect("canonical game addons dir");
    assert!(
        plan.roots().contains(&game_addons),
        "the Workbench plan emits the game's addons root; the engine does not find it alone"
    );

    let report = workbench_session(&plan)
        .expect("a Workbench plan with the qualified image is accepted")
        .run()
        .expect("the Workbench reports startup inside the budget");

    assert!(report.console_log.is_file());
    let log = std::fs::read_to_string(&report.console_log).expect("read the run's log");
    assert!(
        log.contains("Workbench startup took:"),
        "the verdict's marker is in the log it was read from"
    );
    assert!(
        !log.contains("can't be added"),
        "no dependency refused initialization"
    );
    println!("workbench stop outcome: {:?}", report.stop);
}

/// A managed-endpoints launch writes its isolated configuration and the host
/// can eventually attribute both listeners to the retained process. While it
/// holds its ports, a second launch refuses before spawning.
///
/// This does not define Workbench readiness: protocol callability is proved by
/// `enfusion-workbench-client` after this session returns its retained run.
#[test]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
#[expect(
    clippy::too_many_lines,
    reason = "the live test keeps one launch lifecycle and its attributed evidence in execution order"
)]
fn managed_endpoint_configuration_is_attributable_after_process_startup() {
    let Some(_serial) = live_guard("endpoint") else {
        return;
    };

    // The registry read answers whatever this machine holds; its value
    // is the machine's, so it is printed rather than asserted.
    let defaults =
        host::workbench_machine_defaults().expect("the Workbench settings registry reads");
    println!("machine defaults: {defaults:?}");

    // Persistent profile for resource-database warmth, like the
    // wb-validate drivers; the first run pays the cold rebuild, so the
    // budget sits above the session default.
    let profile = std::env::temp_dir().join("dt-wbe-assets");
    let (_fixture, plan) = fixture_plan_in_profile(
        "wbe",
        EngineRole::Workbench,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );

    let net_port = NonZeroU16::new(5991).expect("nonzero");
    let lsp_port = NonZeroU16::new(5992).expect("nonzero");
    let endpoints = WorkbenchEndpoints::new(
        EndpointConfig::EnabledOnPort(net_port),
        EndpointConfig::EnabledOnPort(lsp_port),
    )
    .expect("distinct explicit ports are a valid pair");

    let session = workbench_session(&plan)
        .expect("a Workbench plan with the qualified image is accepted")
        .with_endpoints(endpoints)
        .with_budget(
            ReadinessTimeout::new(Duration::from_secs(600)).expect("inside floor and ceiling"),
        );
    let (report, mut held) = session
        .run_held()
        .expect("the Workbench reaches process startup inside the budget");
    println!("process startup after: {:?}", report.startup_waited);

    // Endpoint status is diagnosis, not session readiness. Wait here only to
    // validate that the generated configuration becomes attributable.
    let deadline = std::time::Instant::now() + Duration::from_secs(180);
    let row = loop {
        let rows = host::workbench_endpoint_status().expect("endpoint status reads");
        if let Some(row) = rows.into_iter().find(|row| {
            row.pid == report.pid
                && row.net_api == EndpointAttribution::Serving { port: net_port }
                && row.lsp == EndpointAttribution::Serving { port: lsp_port }
        }) {
            break row;
        }
        assert_eq!(
            held.state().expect("the child remains inspectable"),
            ProcessState::Running
        );
        assert!(
            std::time::Instant::now() < deadline,
            "the configured listeners did not become attributable"
        );
        std::thread::sleep(Duration::from_millis(500));
    };
    let EndpointSource::ManagedFile(settings) = &row.source else {
        panic!(
            "a managed launch attributes from its own file, got {:?}",
            row.source
        );
    };
    assert!(
        settings.starts_with(&profile),
        "the settings file lives in the launch's profile"
    );
    assert!(
        settings
            .file_name()
            .and_then(|name| name.to_str())
            .is_some_and(|name| name.starts_with("duct-forcesettings-")),
        "the settings file is the generated one"
    );
    // The engine rewrote the generated file in place, preserving the
    // requested endpoints among its own additions.
    let rewritten = std::fs::read_to_string(settings).expect("the rewritten settings read");
    assert!(
        rewritten.contains("NetAPI_Port=5991"),
        "rewrite carries the NET API port"
    );
    assert!(
        rewritten.contains("LSP_Port=5992"),
        "rewrite carries the LSP port"
    );

    // Exactly one generated file: prior runs' leftovers were swept.
    let generated = std::fs::read_dir(&profile)
        .expect("profile dir")
        .flatten()
        .filter(|entry| {
            entry
                .file_name()
                .to_str()
                .is_some_and(|name| name.starts_with("duct-forcesettings-"))
        })
        .count();
    assert_eq!(generated, 1, "stale generated settings files are swept");

    // A second managed launch on the held port refuses before spawn.
    assert_second_launch_refuses_the_held_port(net_port, report.pid);

    // End the run through the emergency by-pid path — the escape hatch
    // for a run nothing holds a spawn handle to, proven here against a
    // real Workbench while our own handle corroborates the outcome.
    let stopped = host::stop_engine_pid(report.pid, Some(Duration::from_secs(10)))
        .expect("the emergency stop verifies the image and acts");
    println!("emergency stop: {stopped:?}");
    assert!(
        stopped
            .image
            .eq_ignore_ascii_case("ArmaReforgerWorkbenchSteamDiag.exe"),
        "the verified image is the Workbench: {}",
        stopped.image
    );
    assert!(
        matches!(stopped.outcome, StopOutcome::ClosedGracefully { .. }),
        "an idle Workbench honors the close: {:?}",
        stopped.outcome
    );
    let corroborated = held.stop().expect("the held child remains observable");
    assert_eq!(
        corroborated,
        StopOutcome::AlreadyExited,
        "the held handle agrees the process is gone"
    );
}

/// The endpoint driver's second half: a fresh managed launch on a port
/// the first Workbench holds refuses before spawn, naming the live
/// holder.
fn assert_second_launch_refuses_the_held_port(
    net_port: NonZeroU16,
    holder_pid: std::num::NonZeroU32,
) {
    let second_profile = scratch_profile("wbe2");
    std::fs::create_dir_all(&second_profile).expect("second profile");
    let (_fixture, second_plan) = fixture_plan_in_profile(
        "wbe2",
        EngineRole::Workbench,
        &second_profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    let second = workbench_session(&second_plan)
        .expect("the second plan is accepted")
        .with_endpoints(
            WorkbenchEndpoints::new(
                EndpointConfig::EnabledOnPort(net_port),
                EndpointConfig::Disabled,
            )
            .expect("one enabled feature cannot collide"),
        );
    let error = second.run().expect_err("a held port refuses the launch");
    let LaunchErr::Preflight(PreflightErr::PortOccupied { port, holder, .. }) = error else {
        panic!("expected PortOccupied, got {error:?}");
    };
    assert_eq!(port, net_port.get());
    assert!(
        matches!(holder, PortHolder::Workbench { pid } if pid == holder_pid),
        "the classified holder is the live Workbench: {holder:?}"
    );
    let _ = std::fs::remove_dir_all(&second_profile);
}

/// An interactive module open: the Workbench boots straight into the
/// World Editor with the fixture world loaded, and readiness settles on
/// the World Editor's own world-loaded line rather than the startup
/// marker.
#[test]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
fn world_editor_opens_the_fixture_world_and_settles_on_the_load() {
    let Some(_serial) = live_guard("module-open") else {
        return;
    };

    let profile = std::env::temp_dir().join("dt-wbe-assets");
    let (_fixture, plan) = fixture_plan_in_profile(
        "world",
        EngineRole::Workbench,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );

    let mut open = ModuleOpen::new(wb::WbModule::WorldEditor);
    open.load = Some(ModuleLoad::World(
        wb::Load::try_from(FIXTURE_WORLD.to_string()).expect("a lexical path"),
    ));
    let report = workbench_session(&plan)
        .expect("a Workbench plan with the qualified image is accepted")
        .with_module(open)
        .with_budget(
            ReadinessTimeout::new(Duration::from_secs(600)).expect("inside floor and ceiling"),
        )
        .run()
        .expect("the world loads inside the budget");

    // The world-load marker lands in the session's error.log, not
    // console.log (live 2026-08-16) — the readiness rung read it from
    // there, and this pins the exact line it read.
    let error_log = report
        .console_log
        .parent()
        .expect("the console log sits in its session directory")
        .join("error.log");
    let log = std::fs::read_to_string(&error_log).expect("read the session's error log");
    assert!(
        log.contains("Entities load '$DuctFixtureAssets:Worlds/DTF_SaveTarget.ent'"),
        "the world the block named is the one that loaded"
    );
    println!(
        "world editor open settled after {:?}, stop: {:?}",
        report.startup_waited, report.stop
    );
}

/// The pack job packs the fixture project into PAKs and exits on its
/// own, like the build-data job it sits beside.
#[test]
#[ignore = "starts a real headless Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn pack_job_packs_the_fixture_into_paks() {
    let Some(_serial) = live_guard("pack") else {
        return;
    };

    let profile = std::env::temp_dir().join("dt-wbj-assets");
    let out = scratch_profile("paks");
    std::fs::create_dir_all(&out).expect("output dir");
    let (_fixture, plan) = fixture_plan_in_profile(
        "pack",
        EngineRole::Workbench,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );

    let report = PackJob::new(&plan)
        .expect("a Workbench plan in an explicit profile is accepted")
        .with_output_dir(
            wb::PackAddonDir::try_from(out.to_string_lossy().into_owned()).expect("a lexical path"),
        )
        .run()
        .expect("the pack runs to an exit inside the budget");

    println!(
        "pack exit: {:?} after {:?}",
        report.exit_code, report.waited
    );
    assert!(
        report.succeeded,
        "the pack exits zero: {:?}",
        report.exit_code
    );
    let produced: Vec<_> = std::fs::read_dir(&out)
        .expect("output dir reads")
        .flatten()
        .map(|entry| entry.file_name().to_string_lossy().into_owned())
        .collect();
    println!("pack produced: {produced:?}");
    assert!(
        !produced.is_empty(),
        "a zero exit leaves packed output in the named directory"
    );
    let _ = std::fs::remove_dir_all(&out);
}

/// The navmesh job runs the fixture world to an exit. The fixture
/// configures no navmesh projects, so this pins the honest headless
/// behavior of an empty generation rather than a produced navmesh:
/// native exit `-1` in ~8 s (live 2026-08-16, with `-run` — without it
/// the module never engaged at all).
#[test]
#[ignore = "starts a real headless Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn navmesh_job_runs_the_fixture_world_to_exit() {
    let Some(_serial) = live_guard("navmesh") else {
        return;
    };

    let profile = std::env::temp_dir().join("dt-wbj-assets");
    let (_fixture, plan) = fixture_plan_in_profile(
        "navmesh",
        EngineRole::Workbench,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );

    let generate =
        navmesh_generator_main::Autogenerate::try_from((FIXTURE_WORLD.to_string(), None))
            .expect("a parsed request");
    // The fixture world is tiny and the profile warm; a generation that
    // takes longer than this is not generating.
    let report = NavmeshJob::new(&plan, generate)
        .expect("a Workbench plan in an explicit profile is accepted")
        .with_budget(
            ReadinessTimeout::new(Duration::from_secs(180)).expect("inside floor and ceiling"),
        )
        .run()
        .expect("the generation runs to an exit inside the budget");

    println!(
        "navmesh exit: {:?} after {:?}",
        report.exit_code, report.waited
    );
    assert_eq!(
        report.exit_code,
        Some(-1),
        "a world with no navmesh projects fails the generation with the native -1"
    );
    assert!(!report.succeeded, "the report never dresses a failure up");
}

/// A listen server hosts and plays the base campaign in one process:
/// the `-server` mode's first runtime qualification in this repository.
///
/// The settle is the mission's own playing state — a listen server does
/// not merely bind, it loads the world and enters the game like the
/// client it also is.
#[test]
#[ignore = "starts a real game client as a listen server; set DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn listen_server_hosts_the_base_scenario_to_its_playing_state() {
    let Some(_serial) = live_guard("listen") else {
        return;
    };

    let profile = scratch_profile("listen");
    let (_fixture, plan) = fixture_plan_in_profile(
        "listen",
        EngineRole::Game,
        &profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    let mission = MissionRef::explicit(BASE_SCENARIO).expect("the base scenario is valid");
    let report = GameSession::new(
        &plan,
        GameMode::ListenServer {
            mission,
            options: enfusion_logistics::launch::game::ListenOptions::default(),
        },
        LaunchOrigin::Cli,
    )
    .expect("a game plan with the qualified client image is accepted")
    .run()
    .expect("the listen server reaches the playing state inside its budget");

    assert_eq!(report.outcome, GameOutcome::MissionLoaded);
    println!(
        "listen server ready after: {:?}, stop: {:?}",
        report.waited, report.stop
    );
    let log = std::fs::read_to_string(&report.console_log).expect("read the run's log");
    assert!(
        log.contains("Starting local multiplayer server"),
        "the engine announces the listen-server mode it parsed"
    );
    let _ = std::fs::remove_dir_all(&profile);
}

#[test]
#[ignore = "starts a real server and client; set DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn client_joins_the_dedicated_checkout_on_loopback() {
    let Some(_serial) = live_guard("join") else {
        return;
    };

    let server_profile = scratch_profile("join-host");
    let (_server_fixture, server_plan) = fixture_plan_in_profile(
        "join-host",
        EngineRole::Dedicated,
        &server_profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    let scenario = MissionRef::explicit(BASE_SCENARIO).expect("the base scenario is valid");
    let (server_report, mut server) =
        DedicatedSession::new(&server_plan, scenario.clone(), LaunchOrigin::Cli)
            .expect("the dedicated plan is accepted")
            .run_held()
            .expect("the server reaches its ready marker");
    println!(
        "join host ready after {:?} on port {}",
        server_report.waited, server_report.bind_port
    );

    // While the host is live, a second launch into the same profile is
    // refused by the occupancy preflight — the live proof that the
    // preflight sees a real process's own -profile claim.
    let second = DedicatedSession::new(&server_plan, scenario, LaunchOrigin::Cli)
        .expect("construction does not touch the host")
        .run();
    let refused = matches!(
        &second,
        Err(LaunchErr::Preflight(PreflightErr::ProfileOccupied { pid, .. }))
            if *pid == server_report.pid
    );
    assert!(
        refused,
        "a second launch into a held profile refuses with the holder's pid: {second:?}"
    );

    let client_profile = scratch_profile("join-client");
    let (_client_fixture, client_plan) = fixture_plan_in_profile(
        "join-client",
        EngineRole::Game,
        &client_profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    let endpoint = std::net::SocketAddr::from(([127, 0, 0, 1], server_report.bind_port.get()));
    let join = GameSession::new(
        &client_plan,
        GameMode::Join {
            target: enfusion_logistics::launch::arguments::session::ConnectTarget::Endpoint(
                endpoint,
            ),
            options: enfusion_logistics::launch::game::JoinOptions::default(),
        },
        LaunchOrigin::Cli,
    )
    .expect("a game plan with the qualified client image is accepted")
    .run();

    server.stop().expect("stop the dedicated host");
    let report = join.expect("the client joins the running mission");
    assert_eq!(report.outcome, GameOutcome::MissionLoaded);
    let server_log = std::fs::read(&server_report.ready_log).expect("read the host's log");
    assert!(String::from_utf8_lossy(&server_log).contains("Player connected: connectionID="));

    let _ = std::fs::remove_dir_all(&server_profile);
    let _ = std::fs::remove_dir_all(&client_profile);
}

/// The headless validate job's exit-code contract, driven both ways:
/// the compiling fixture exits 0, and the deliberately broken fixture
/// exits with the compile-failure code and leaves its diagnostic in
/// `script.log`.
#[test]
#[ignore = "starts a real headless Workbench twice; set DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn wb_validate_passes_the_fixture_and_condemns_the_broken_one() {
    let Some(_serial) = live_guard("validate") else {
        return;
    };

    // Persistent per-project scratch profiles: the job writes its
    // resource-database cache into the profile, and reusing it keeps
    // repeat runs warm.
    let assets_profile = std::env::temp_dir().join("dt-wbv-assets");
    let (_fixture, plan) = fixture_plan_in_profile(
        "wbv-a",
        EngineRole::Workbench,
        &assets_profile,
        fixtures::ASSETS_PROJECT_ID,
    );
    let report = ValidateJob::new(&plan)
        .expect("a Workbench plan in an explicit profile is accepted")
        .run()
        .expect("the validate job runs to its exit");
    println!(
        "validate(DuctFixtureAssets): exit {:?} after {:?}",
        report.exit_code, report.waited
    );
    assert_eq!(
        report.verdict,
        ValidateVerdict::Compiled,
        "the compiling fixture validates clean"
    );

    let broken_profile = std::env::temp_dir().join("dt-wbv-broken");
    let (_fixture, plan) = fixture_plan_in_profile(
        "wbv-b",
        EngineRole::Workbench,
        &broken_profile,
        fixtures::BROKEN_PROJECT_ID,
    );
    let report = ValidateJob::new(&plan)
        .expect("a Workbench plan in an explicit profile is accepted")
        .run()
        .expect("the validate job runs to its exit even when compilation fails");
    println!(
        "validate(DuctFixtureBroken): exit {:?} after {:?}",
        report.exit_code, report.waited
    );
    let ValidateVerdict::CompileFailed { script_log } = &report.verdict else {
        panic!(
            "the broken fixture must fail compilation: {:?}",
            report.verdict
        );
    };
    if let Some(script_log) = script_log {
        let diagnostic = std::fs::read_to_string(script_log).expect("read script.log");
        println!(
            "compile diagnostic: {}",
            diagnostic.lines().last().unwrap_or_default()
        );
    }
}
