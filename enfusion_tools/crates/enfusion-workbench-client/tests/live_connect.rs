#![cfg(all(windows, feature = "test-fixtures"))]
#![expect(
    clippy::expect_used,
    clippy::panic,
    clippy::print_stderr,
    reason = "the gated live qualification uses fail-fast assertions and reports its opt-in gate"
)]

//! Live qualification for the retained-run callability boundary.
//!
//! ```text
//! DUCT_TALE_RUN_LIVE_WORKBENCH=1 \
//! cargo test -p enfusion-workbench-client --features test-fixtures --test live_connect -- --ignored --nocapture --test-threads=1
//! ```

use std::{
    net::{Ipv4Addr, TcpListener},
    num::NonZeroU16,
    time::Duration,
};

use enfusion_logistics::{
    Acquire, AddonStore, EndpointConfig, EngineRole, LaunchOrigin, ProcessState, ProjectRef,
    ReadinessTimeout, WorkbenchEndpoints,
    launch::{
        EnginePath,
        arguments::addons::Addons,
        runtime::RunningRun,
        workbench::{WorkbenchOptions, WorkbenchSession},
    },
    testkit::{
        LIVE_GATE_VAR,
        fixtures::{self, ScratchFixture},
        live_enabled, live_serial,
    },
};
use enfusion_workbench_client::{
    ADDON_DIR_NAME, ConnectErr, HELPER_ADDON_GUID, InspectErr, Readiness, ReadinessErr,
    ReadinessTier, ReadinessTiming, WorkbenchConnect, install_helper,
};

struct LiveRun(RunningRun);

impl Drop for LiveRun {
    fn drop(&mut self) {
        let _ = self.0.stop_force();
    }
}

#[tokio::test(flavor = "multi_thread")]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
async fn retained_startup_connects_to_an_identity_guarded_callable_workbench() {
    if !live_enabled() {
        eprintln!("skipping: set {LIVE_GATE_VAR}=1 to run the Workbench connect driver");
        return;
    }
    let _serial = live_serial();

    let fixture = ScratchFixture::install_with_companions(
        "wbc",
        fixtures::ASSETS_PROJECT_ID,
        &fixtures::ASSETS_DEPENDENCIES,
    )
    .expect("install the Workbench client fixture under a scratch root");
    let helper = fixture.addons_root().join(ADDON_DIR_NAME);
    assert!(install_helper(&helper).expect("install the embedded helper beside the fixture"));
    let profile = tempfile::Builder::new()
        .prefix("dt-wbc-")
        .tempdir()
        .expect("create a private Workbench profile");
    let mut store = AddonStore::discover().expect("discover the store and installation");
    let plan = store
        .prepare_in_profile(
            EngineRole::Workbench,
            ProjectRef::Gproj(fixture.gproj().to_path_buf()),
            Acquire::Refuse,
            profile.path().to_path_buf(),
        )
        .expect("resolve the fixture Workbench plan");

    let endpoints = private_endpoints();
    let mut options = WorkbenchOptions {
        addons: Some(
            Addons::try_from(vec![HELPER_ADDON_GUID.to_string()])
                .expect("the embedded helper has a valid add-on GUID"),
        ),
        ..Default::default()
    };
    options.presentation.force_update = true;
    let origin = LaunchOrigin::library("workbench-client-live-test")
        .expect("the custom library role is a valid launch marker");
    let session = WorkbenchSession::new(&plan, origin)
        .expect("the Workbench plan is launch-qualified")
        .with_options(options)
        .with_endpoints(endpoints)
        .with_budget(
            ReadinessTimeout::new(Duration::from_secs(600))
                .expect("the launch budget is within the supported range"),
        );
    let (report, running) = session
        .run_held()
        .expect("the Workbench reaches its process-startup milestone");
    let mut running = LiveRun(running);
    assert_eq!(report.process, ProcessState::Running);
    assert_eq!(report.pid, running.0.pid());
    assert_eq!(report.launch_id, running.0.launch_id());

    let timing = ReadinessTiming::new(
        Duration::from_secs(600),
        Duration::from_secs(1),
        Duration::from_secs(15),
    )
    .expect("valid callability timing");
    assert_other_project_refused(&mut running.0, endpoints, timing).await;

    let connect = WorkbenchConnect::new(
        endpoints,
        fixtures::ASSETS_PROJECT_ID,
        fixture.gproj(),
        ReadinessTier::Stock,
        timing,
    )
    .expect("an enabled NET API is a valid callability configuration")
    .with_client_id("workbench-client-live-test")
    .expect("valid protocol client id");
    let (workbench, readiness) = connect
        .connect(&mut running.0)
        .await
        .expect("the retained Workbench becomes callable");
    assert!(matches!(readiness, Readiness::Stock { .. }));
    assert_eq!(workbench.identity().pid(), report.pid);
    assert_eq!(workbench.identity().launch_id(), report.launch_id);

    // This public call goes through the same client the Workbench exposes, so
    // the retained endpoint identity is rechecked on both sides of dispatch.
    let status = workbench
        .client()
        .native()
        .is_workbench_running()
        .await
        .expect("the identity-guarded native call succeeds");
    assert!(status.is_running);
    assert!(status.scripts_compiled);

    drop(workbench);
    assert_helper_reconnects(&mut running.0, &fixture, endpoints, timing).await;
    running
        .0
        .stop()
        .expect("the retained Workbench stops cleanly");
}

fn private_endpoints() -> WorkbenchEndpoints {
    let listeners = [(); 2].map(|()| {
        TcpListener::bind((Ipv4Addr::LOCALHOST, 0)).expect("find a private loopback port")
    });
    let [net_api, lsp] = listeners.map(|listener| {
        NonZeroU16::new(
            listener
                .local_addr()
                .expect("get the listener address")
                .port(),
        )
        .expect("the kernel allocated a nonzero port")
    });
    WorkbenchEndpoints::new(
        EndpointConfig::EnabledOnPort(net_api),
        EndpointConfig::EnabledOnPort(lsp),
    )
    .expect("the explicit ports are distinct")
}

async fn assert_other_project_refused(
    running: &mut RunningRun,
    endpoints: WorkbenchEndpoints,
    timing: ReadinessTiming,
) {
    let other_fixture =
        ScratchFixture::install_with_companions("wbc-other", fixtures::ASSETS_PROJECT_ID, &[])
            .expect("install a second project with the same ID and filename");
    let wrong_project = WorkbenchConnect::new(
        endpoints,
        fixtures::ASSETS_PROJECT_ID,
        other_fixture.gproj(),
        ReadinessTier::Stock,
        timing,
    )
    .expect("valid callability configuration for the other project");
    let refused = wrong_project.connect(running).await;
    assert!(
        matches!(
            refused,
            Err(ConnectErr::Readiness(ReadinessErr::ProjectEvidence(
                InspectErr::ProcessProject { pid }
            ))) if pid == running.pid()
        ),
        "Workbench must refuse the other project, observed {refused:?}"
    );
}

async fn assert_helper_reconnects(
    running: &mut RunningRun,
    fixture: &ScratchFixture,
    endpoints: WorkbenchEndpoints,
    timing: ReadinessTiming,
) {
    let connect = WorkbenchConnect::new(
        endpoints,
        fixture.project_id(),
        fixture.gproj(),
        ReadinessTier::ManagedHelper,
        timing,
    )
    .expect("valid managed-helper connection");
    let (workbench, readiness) = connect
        .clone()
        .connect(running)
        .await
        .expect("the embedded helper is callable");
    let Readiness::ManagedHelper {
        helper_generation, ..
    } = readiness
    else {
        panic!("expected managed-helper readiness, observed {readiness:?}");
    };
    assert_eq!(workbench.identity().pid(), running.pid());
    assert_eq!(workbench.identity().launch_id(), running.launch_id());

    let helper = fixture.addons_root().join(ADDON_DIR_NAME);
    let query = EnginePath::plain(&helper.join("addon.gproj")).replace('\\', "/");
    let loaded = workbench
        .client()
        .stock()
        .locate_project(&query)
        .await
        .expect("locate the live helper in the fixture's add-on root");
    assert_eq!(loaded.project_name, ADDON_DIR_NAME);
    assert_eq!(
        std::fs::canonicalize(loaded.project_path).expect("resolve the loaded helper"),
        helper.canonicalize().expect("resolve the installed helper"),
    );

    let identity = workbench.identity().clone();
    drop(workbench);
    let (workbench, readiness) = connect
        .connect(running)
        .await
        .expect("reconnect to the same retained Workbench");
    assert_eq!(workbench.identity(), &identity);
    assert!(
        matches!(
            readiness,
            Readiness::ManagedHelper { helper_generation: generation, .. }
                if generation == helper_generation
        ),
        "reconnect must retain the reported helper generation, observed {readiness:?}"
    );
    eprintln!("managed helper generation {helper_generation} survived reconnect");
}
