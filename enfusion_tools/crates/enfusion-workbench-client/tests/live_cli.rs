#![cfg(all(windows, feature = "test-fixtures"))]
#![expect(
    clippy::await_holding_lock,
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::panic,
    clippy::print_stderr,
    reason = "the gated live suite fails fast, reads JSON by key and holds the one-boot lock for a whole run"
)]

//! Every `enfusion-workbench` command against a private Workbench.
//!
//! `enfusion_tools/tools/Run-LiveCliSuite.cmd` builds the suite and runs it
//! on a desktop of its own. The commands that change Workbench read its
//! windows, and Play takes the input of the desktop it runs on.

use std::{
    collections::BTreeSet,
    fs,
    net::{Ipv4Addr, TcpListener},
    num::NonZeroU16,
    path::{Path, PathBuf},
    process::Command,
    time::Duration,
};

use enfusion_logistics::{
    Acquire, AddonStore, EndpointConfig, EngineRole, LaunchOrigin, ProjectRef, ReadinessTimeout,
    WorkbenchEndpoints,
    launch::{
        EnginePath,
        arguments::{addons::Addons, workbench as wb},
        runtime::RunningRun,
        workbench::{ModuleLoad, ModuleOpen, WorkbenchOptions, WorkbenchSession},
    },
    testkit::{
        LIVE_GATE_VAR,
        fixtures::{self, ScratchFixture},
        live_enabled, live_serial,
    },
};
use enfusion_workbench_client::{
    ADDON_DIR_NAME, HELPER_ADDON_GUID, ReadinessTier, ReadinessTiming, Workbench, WorkbenchConnect,
    install_helper,
};
use serde_json::{Value, json};

/// One CLI call: its exit code, the `result` of its JSON line and stderr.
struct Ran {
    code: Option<i32>,
    result: Value,
    stderr: String,
}

impl Ran {
    fn state(&self) -> &str {
        self.result["state"].as_str().unwrap_or_default()
    }
}

/// A private Workbench on the scratch fixture, stopped when dropped.
struct Session {
    running: RunningRun,
    workbench: Workbench,
    fixture: ScratchFixture,
    port: NonZeroU16,
    profile: tempfile::TempDir,
}

impl Drop for Session {
    fn drop(&mut self) {
        let _ = self.running.stop_force();
    }
}

impl Session {
    async fn start(label: &str, world: bool) -> Self {
        let fixture = ScratchFixture::install_with_companions(
            label,
            fixtures::ASSETS_PROJECT_ID,
            &fixtures::ASSETS_DEPENDENCIES,
        )
        .expect("install the fixture under a scratch root");
        let helper = fixture.addons_root().join(ADDON_DIR_NAME);
        assert!(install_helper(&helper).expect("install the embedded helper beside the fixture"));
        let profile = tempfile::Builder::new()
            .prefix("dt-cli-")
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

        let listeners = [(); 2].map(|()| {
            TcpListener::bind((Ipv4Addr::LOCALHOST, 0)).expect("find a private loopback port")
        });
        let [port, lsp] = listeners.map(|listener| {
            NonZeroU16::new(listener.local_addr().expect("a listener address").port())
                .expect("the kernel allocated a nonzero port")
        });
        let endpoints = WorkbenchEndpoints::new(
            EndpointConfig::EnabledOnPort(port),
            EndpointConfig::EnabledOnPort(lsp),
        )
        .expect("the explicit ports are distinct");
        let mut options = WorkbenchOptions {
            addons: Some(
                Addons::try_from(vec![HELPER_ADDON_GUID.to_string()])
                    .expect("the embedded helper has a valid add-on GUID"),
            ),
            ..Default::default()
        };
        options.presentation.force_update = true;
        let mut session = WorkbenchSession::new(
            &plan,
            LaunchOrigin::library("workbench-cli-live-test").expect("a valid launch marker"),
        )
        .expect("the Workbench plan is launch-qualified");
        if world {
            let children: String = (0..200)
                .map(|index| format!("  GenericEntity DTF_Select{index:03} {{}}\n"))
                .collect();
            fs::write(
                fixture.project_file("Worlds/DTF_SaveTarget_default.layer"),
                format!("GenericEntity DTF_Batch {{\n {{\n{children} }}\n}}\n"),
            )
            .expect("author one full selection page in the scratch layer");
            fs::write(
                fixture.project_file("Worlds/DTF_LayerParent.ent"),
                "SubScene {\n Parent \"{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent\"\n}\n",
            )
            .expect("load flat terrain beneath the fixture layers");
            fs::write(
                fixture.project_file(fixtures::SAVE_TARGET_WORLD_REL),
                "SubScene {\n Parent \"{76AE2D30E18295BD}Worlds/DTF_LayerParent.ent\"\n}\nLayer default {\n Index 0\n}\n",
            )
            .expect("load the fixture layers in the scratch World");
            fs::write(
                helper.join("Scripts/WorkbenchGame/EWC/DTF_LayerFixture.c"),
                include_str!("fixtures/DTF_LayerFixture.c"),
            )
            .expect("install the layer fixture in the scratch helper");
            fs::write(
                helper.join("Scripts/WorkbenchGame/EWC/DTF_QueryFixture.c"),
                include_str!("fixtures/DTF_QueryFixture.c"),
            )
            .expect("install the spatial query fixture");
            // Exercise edits past the 256-item wire page without booting another World.
            let prefab = fixture.project_file(fixtures::PREFAB_CHILD_REL);
            let text = fs::read_to_string(&prefab).expect("fixture prefab");
            let (before, items) = text.split_once("m_aItems {").expect("fixture object array");
            let extra: String = (0..256)
                .map(|i| format!("\n    DTF_FixtureItem \"{{652B791EE926{i:04X}}}\" {{}}"))
                .collect();
            fs::write(prefab, format!("{before}m_aItems {{{extra}{items}"))
                .expect("populate the scratch array");
            let mut module = ModuleOpen::new(wb::WbModule::WorldEditor);
            module.load = Some(ModuleLoad::World(
                wb::Load::try_from(format!(
                    "${}:{}",
                    fixtures::ASSETS_PROJECT_ID,
                    fixtures::SAVE_TARGET_WORLD_REL
                ))
                .expect("a valid world load argument"),
            ));
            session = session.with_module(module);
        }
        let (_, mut running) = session
            .with_options(options)
            .with_endpoints(endpoints)
            .with_budget(
                ReadinessTimeout::new(Duration::from_secs(120)).expect("a supported launch budget"),
            )
            .run_held()
            .expect("the Workbench reaches its process-startup milestone");
        let connected = WorkbenchConnect::new(
            endpoints,
            fixtures::ASSETS_PROJECT_ID,
            fixture.gproj(),
            ReadinessTier::ManagedHelper,
            ReadinessTiming::new(
                Duration::from_secs(120),
                Duration::from_millis(250),
                Duration::from_secs(10),
            )
            .expect("valid callability timing"),
        )
        .expect("a valid managed-helper connection")
        .connect(&mut running)
        .await;
        let workbench = match connected {
            Ok((workbench, _)) => workbench,
            Err(error) => {
                let _ = running.stop_force();
                panic!("the fixture Workbench did not become callable: {error}");
            }
        };
        Self {
            running,
            workbench,
            fixture,
            port,
            profile,
        }
    }

    fn cli(&self, arguments: &[&str]) -> Ran {
        let output = Command::new(env!("CARGO_BIN_EXE_enfusion-workbench"))
            .args(["--pid", &self.running.pid().to_string()])
            .args(["--port", &self.port.to_string()])
            .args(["--project-id", fixtures::ASSETS_PROJECT_ID, "--gproj"])
            .arg(EnginePath::plain(self.fixture.gproj()))
            .args(arguments)
            .output()
            .expect("run the CLI");
        let stdout = String::from_utf8_lossy(&output.stdout);
        let stderr = String::from_utf8_lossy(&output.stderr).into_owned();
        eprintln!(
            "{arguments:?}: exit={:?} stdout={} stderr={}",
            output.status.code(),
            stdout.trim(),
            stderr.trim()
        );
        Ran {
            code: output.status.code(),
            result: serde_json::from_str::<Value>(stdout.trim())
                .map_or(Value::Null, |line| line["result"].clone()),
            stderr,
        }
    }

    async fn open_module(&self, module: &str) {
        self.workbench
            .client()
            .fixture_call("EWC_WbModOpen", json!({"moduleName":module}), None)
            .await
            .expect("open the fixture editor");
    }

    async fn menu(&self, module: &str, menu: [&str; 2]) {
        let reply = self
            .workbench
            .client()
            .fixture_call(
                "EWC_ModExecuteAction",
                json!({"moduleName":module,"menuPath":menu,"keepFocus":true}),
                None,
            )
            .await
            .expect("invoke the editor menu action");
        assert_eq!(reply["nativeReturn"], 1, "{module} {menu:?}");
    }

    /// The command succeeds and reports `state`.
    fn done(&self, arguments: &[&str], state: &str) -> Value {
        let ran = self.cli(arguments);
        assert_eq!(
            (ran.code, ran.state()),
            (Some(0), state),
            "{arguments:?} did not end '{state}'"
        );
        ran.result
    }

    /// The only requested source does not register, with `code`. Returns
    /// its message.
    fn unregistered(&self, arguments: &[&str], code: &str) -> String {
        let ran = self.cli(arguments);
        let failed = &ran.result["failed"];
        assert_eq!(
            (
                ran.code,
                ran.state(),
                failed[0]["code"].as_str(),
                failed[1].is_null()
            ),
            (Some(1), "incomplete", Some(code), true),
            "{arguments:?} did not fail with '{code}'"
        );
        failed[0]["message"]
            .as_str()
            .expect("failure message")
            .to_owned()
    }

    /// The command fails with `refused` and `code`.
    fn refused(&self, arguments: &[&str], code: &str) -> Value {
        let ran = self.cli(arguments);
        assert_eq!(
            (ran.code, ran.state(), ran.result["code"].as_str()),
            (Some(1), "refused", Some(code)),
            "{arguments:?} was not refused with '{code}'"
        );
        ran.result
    }

    fn project(&self, relative: &str) -> std::path::PathBuf {
        self.fixture.project_dir().join(relative)
    }

    fn refuse_entity_edits(&self, code: &str) {
        self.refused(&["entity-duplicate", "0"], code);
        self.refused(&["component-add", "0", "RplComponent"], code);
        self.refused(&["component-remove", "0", "RplComponent"], code);
        self.refused(&["entity-rename", "0", "Missing"], code);
        self.refused(&["entity-move", "0", "1", "2", "3"], code);
        self.refused(&["entity-rotate", "0", "4", "5", "6"], code);
        self.refused(&["entity-reparent", "0", "1"], code);
        self.refused(&["entity-property-set", "0", "coords", "1 2 3"], code);
        self.refused(&["entity-property-clear", "0", "coords"], code);
        self.refused(&["entity-array-add", "0", "a", "C"], code);
        self.refused(&["entity-array-remove", "0", "a", "0"], code);
        self.refused(&["entity-object-class-set", "0", "obj", "C"], code);
    }

    /// `close` ends the session's own Workbench with exit code 0.
    fn close(&mut self) -> Value {
        let closed = self.done(&["close"], "exited");
        assert_eq!(closed["exit_code"], 0);
        assert!(
            self.running.stop_force().is_ok(),
            "the closed Workbench could not be reaped"
        );
        closed
    }
}

fn gate() -> bool {
    if !live_enabled() {
        eprintln!("skipping: set {LIVE_GATE_VAR}=1 to run the live CLI suite");
    }
    live_enabled()
}

#[tokio::test(flavor = "multi_thread")]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
async fn commands_without_an_open_world() {
    if !gate() {
        return;
    }
    let _serial = live_serial();
    let mut session = Session::start("cli", false).await;

    let status = session.cli(&["status"]);
    assert_eq!(status.code, Some(0));
    assert!(
        status.result["loaded_projects"]
            .as_array()
            .is_some_and(|loaded| loaded.iter().any(|id| id == fixtures::ASSETS_PROJECT_ID)),
        "status did not list the fixture project"
    );
    let editors = session.done(&["editor-status", "all"], "observed");
    assert_eq!(editors["editors"]["world"]["state"], "closed");
    session.done(&["resource-info", fixtures::PREFAB_BASE_REL], "readable");
    let compiled = session.cli(&["validate-scripts", "PC"]);
    assert_eq!(
        (compiled.code, &compiled.result["Success"]),
        (Some(0), &json!(true))
    );
    session.done(&["particle-save-status"], "no_pending");
    session.done(&["world-save-status"], "no_pending");

    let material = session.project("Materials/DTF_Live.emat");
    fs::create_dir_all(material.parent().expect("a material folder")).expect("make the folder");
    fs::copy(
        session
            .fixture
            .addons_root()
            .join(fixtures::CORE_PROJECT_ID)
            .join(fixtures::CORE_MATERIAL_REL),
        &material,
    )
    .expect("copy a material into the project");
    session.done(
        &["register-resource", "Materials/DTF_Live.emat"],
        "registered",
    );
    assert!(session.project("Materials/DTF_Live.emat.meta").is_file());
    model_registration(&session);

    session.open_module("ParticleEditor").await;
    session.done(
        &["particle-open", fixtures::PARTICLE_BOUNDARY_REL],
        "opened",
    );
    session.done(
        &["particle-open", fixtures::PARTICLE_BOUNDARY_REL],
        "already_open",
    );
    let save_as = session.cli(&["particle-save-as", "DTF_Live.ptc"]);
    assert_eq!(save_as.code, Some(1));
    assert!(
        save_as.stderr.contains("dirty unnamed effect"),
        "Save As did not name its requirement"
    );
    close_auto_save_editors(&session).await;

    session.refused(&["stop-play"], "not-playing");
    session.refused(&["entity-list"], "api-unavailable");
    session.refused(&["selection-get"], "api-unavailable");
    session.refused(&["selection-set"], "world-editor-unavailable");
    session.refused(&["component-list", "0"], "api-unavailable");
    session.refused(&["layer-list"], "api-unavailable");
    session.refused(&["layer-active"], "api-unavailable");
    session.refused(&["layer-info", "0"], "api-unavailable");
    for command in ["layer-lock", "layer-unlock", "layer-activate"] {
        session.refused(&[command, "0"], "world-editor-unavailable");
    }
    session.refused(&["terrain-bounds"], "api-unavailable");
    session.refused(&["terrain-height", "0", "0"], "api-unavailable");
    session.refused(&["terrain-sample", "0", "0", "1"], "api-unavailable");
    session.refused(&["world-query-radius", "0 0 0", "1"], "api-unavailable");
    session.refused(&["world-query-trace", "0 0 0", "0 1 0"], "api-unavailable");
    session.refused(&["entity-get", "0"], "no-world");
    session.refused(&["entity-properties", "0"], "api-unavailable");
    session.refused(&["entity-property-get", "0", "coords"], "api-unavailable");
    session.refused(&["entity-array-items", "0", "a"], "api-unavailable");
    session.refused(&["entity-world-transform", "0"], "api-unavailable");
    session.refuse_entity_edits("world-editor-unavailable");
    session.refused(
        &[
            "entity-create",
            "{F209D4AEB2E93C50}Prefabs/Fixtures/DTF_MarkerBase.et",
        ],
        "world-editor-unavailable",
    );
    failed_model_import(&session);
    session.refused(
        &["world-save-as", "NoEditor.ent"],
        "world-editor-unavailable",
    );
    session.open_module("WorldEditor").await;
    let empty = session.done(&["editor-status", "world"], "open");
    assert_eq!(empty["documents"][0]["unnamed"], true);
    assert_eq!(empty["documents"][0]["dirty"], false);
    fs::write(session.project("Worlds/Taken.ent.meta"), b"kept").expect("occupy the metadata path");
    fs::create_dir(session.project("Worlds/LayersOnly_Layers")).expect("occupy the layer folder");
    for destination in [
        "Worlds/Taken.ent",
        "Worlds/LayersOnly.ent",
        "Worlds/DTF_SaveTarget.ent",
        "Absent/DTF_NewFolder.ent",
        "Worlds/Invalid.ptc",
        "../Outside.ent",
    ] {
        session.refused(&["world-save-as", destination], "invalid-destination");
    }
    assert_eq!(session.done(&["editor-status", "world"], "open"), empty);
    assert!(!session.project("Absent").exists());
    pending_world_save_as(&session);
    assert_saved_world(
        &session,
        "Worlds/DTF_Empty.ent",
        &[".ent", ".ent.meta", "_Layers/default.layer"],
    );
    named_world_save_as(&session).await;
    dirty_unnamed_world(&session).await;
    prefab_world_save_as(&session).await;
    session.open_module("BehaviorEditor").await;
    session.done(&["editor-status", "behavior"], "open");
    let leftover = session.project("UnsavedEffect_9.ptc");
    assert_eq!(session.close()["removed_auto_saves"], json!([leftover]));
    assert_bundle(&leftover, false);
}

async fn close_auto_save_editors(session: &Session) {
    use enfusion_logistics::launch::runtime::{LaunchId, find_run};
    use std::io::{Read as _, Seek as _, SeekFrom};
    session.menu("ParticleEditor", ["File", "New Effect"]).await;
    for action in ["Copy Emitter", "Paste Emitter"] {
        session.menu("ParticleEditor", ["Edit", action]).await;
    }
    // Deleting the copy restores the default bytes but leaves an unsaved edit.
    let pid = session.running.pid().get();
    let confirm = tokio::task::spawn_blocking(move || {
        use uiautomation::{UIAutomation, patterns::UIInvokePattern, types::ControlType};
        let uia = UIAutomation::new().expect("UI Automation");
        let prompt = uia
            .create_matcher()
            .process_id(pid)
            .name("Delete Item?")
            .depth(12)
            .find_first()
            .expect("the emitter deletion prompt");
        uia.create_matcher()
            .from(prompt)
            .control_type(ControlType::Button)
            .name("Yes")
            .depth(8)
            .find_first()
            .expect("the deletion confirmation")
            .get_pattern::<UIInvokePattern>()
            .expect("Yes action")
            .invoke()
            .expect("delete only the copied emitter");
    });
    session
        .menu("ParticleEditor", ["Edit", "Delete Emitter"])
        .await;
    confirm.await.expect("the deletion confirmation finished");
    let effect = session.done(&["save-all"], "observed_editors_saved");
    session.open_module("BehaviorEditor").await;
    session.menu("BehaviorEditor", ["File", "New"]).await;
    session.open_module("WorldEditor").await;
    // Creating and deleting an entity leaves the new World's contents with an unsaved edit.
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_BASE_GUID,
        fixtures::PREFAB_BASE_REL
    );
    let created = session.done(&["entity-create", &prefab], "created");
    let id = created["id"].as_str().expect("the new entity's id");
    session.done(&["entity-delete", id], "deleted");

    let others = session.done(&["save-all"], "observed_editors_saved");
    let launch = LaunchId::parse(session.running.launch_id()).expect("fixture launch ID");
    let log = find_run(&launch, session.profile.path())
        .expect("fixture session")
        .console_log
        .expect("fixture console.log");
    let mut log = fs::File::open(log).expect("Workbench log");
    for editor in ["particle", "behavior", "world"] {
        let saved = if editor == "particle" {
            &effect
        } else {
            &others
        };
        let doc = saved["saved"]
            .as_array()
            .expect("generated files")
            .iter()
            .find(|d| d["editor"] == editor)
            .expect("generated document");
        let path = Path::new(doc["destination"].as_str().expect("auto-save path"));
        assert_eq!(path.parent(), Some(session.fixture.project_dir()));
        assert_bundle(path, true);
        if editor == "world" {
            assert!(fs::read(path).expect("empty World").is_empty());
        }
        let resource = session
            .workbench
            .client()
            .stock()
            .get_relative_path(&EnginePath::plain(path).replace('\\', "/"))
            .await
            .expect("registered auto-save")
            .rel_path;
        let (guid, _) = resource
            .strip_prefix('{')
            .and_then(|s| s.split_once('}'))
            .expect("registered GUID");
        assert!(
            session
                .workbench
                .client()
                .stock()
                .check_guid(guid)
                .await
                .expect("registered GUID")
                .exists
        );
        log.seek(SeekFrom::End(0))
            .expect("start of close diagnostics");
        let closed = session.done(&["close-editor", editor], "closed");
        assert_eq!(closed["removed_auto_saves"], json!([path]));
        assert_eq!(closed["saved"], json!([]));
        assert_bundle(path, false);
        session.done(&["editor-status", editor], "closed");
        assert!(
            !session
                .workbench
                .client()
                .stock()
                .check_guid(guid)
                .await
                .expect("removed GUID")
                .exists
        );
        let mut diagnostics = String::new();
        log.read_to_string(&mut diagnostics)
            .expect("close diagnostics");
        let stem = path.file_stem().expect("auto-save stem").to_string_lossy();
        assert!(
            !diagnostics
                .lines()
                .any(|line| line.contains("(E)") && line.contains(stem.as_ref())),
            "{diagnostics}"
        );
        if editor == "particle" {
            let tabs = session.done(&["editor-status", "behavior"], "open");
            assert_eq!(
                tabs["documents"].as_array().expect("open tree tab").len(),
                1
            );
        }
    }
}

fn assert_bundle(path: &Path, present: bool) {
    let mut files = vec![path.to_owned(), path.with_added_extension("meta")];
    if path.extension().is_some_and(|e| e == "ent") {
        let layers = layers_dir(path);
        files.extend([layers.join("default.layer"), layers]);
    }
    for file in files {
        assert_eq!(
            file.try_exists().expect("inspect bundle"),
            present,
            "{file:?}"
        );
    }
}

fn layers_dir(world: &Path) -> PathBuf {
    world.with_file_name(format!(
        "{}_Layers",
        world.file_stem().expect("World stem").to_string_lossy()
    ))
}

fn earlier_save(session: &Session, name: &str, body: &str) -> PathBuf {
    let path = session.project(name);
    let class = match path.extension().and_then(|s| s.to_str()) {
        Some("ptc") => "PTCResourceClass",
        Some("bt") => "BehaviorTreeResourceClass",
        Some("ent") => {
            let layers = layers_dir(&path);
            fs::create_dir(&layers).expect("earlier World's layers");
            fs::write(layers.join("default.layer"), "").expect("earlier empty layer");
            "ENTResourceClass"
        }
        _ => panic!("unknown fixture kind {name}"),
    };
    let guid = uuid::Uuid::new_v4().as_u64_pair().0;
    let meta = format!(
        "MetaFileClass {{\n Name \"{{{guid:016X}}}{name}\"\n Configurations {{\n  {class} PC {{\n  }}\n }}\n}}"
    );
    fs::write(&path, body).expect("earlier save");
    fs::write(path.with_added_extension("meta"), meta).expect("earlier save metadata");
    path
}

const EMPTY_EFFECT: &str = include_str!("../src/primitives/files/collection/default.ptc");
const EMPTY_TREE: &str = include_str!("../src/primitives/files/collection/default.bt");

fn files_to_keep(session: &Session) -> Vec<(PathBuf, Vec<u8>)> {
    let effect = EMPTY_EFFECT.replace("Emitter_01", "AuthoredEmitter");
    let tree = EMPTY_TREE
        .replace("test_behavior_tree_1.bt", "UnsavedTree_4.bt")
        .replace(
            "RootNode Root {",
            "RootNode Root {\n   Nodes { Sequence Sequence { Name \"Sequence\" EditorPos 0 0 } }",
        );
    let mut paths = Vec::new();
    for (name, body) in [
        ("UnsavedEffect_4.ptc", effect.as_str()),
        ("UnsavedTree_4.bt", tree.as_str()),
        ("UnsavedTree_9.bt", EMPTY_TREE),
        ("UnsavedWorld_4.ent", ""),
        (
            "UnsavedWorld_5.ent",
            "SubScene {\n Parent \"{7E023E9F4E689B8D}Worlds/DTF_SaveTarget.ent\"\n}",
        ),
        ("UnsavedWorld_6.ent", ""),
        ("UnsavedWorld_7.ent", ""),
        ("UnsavedWorld_abc.ent", ""),
        ("MyEffect.ptc", EMPTY_EFFECT),
        ("Particles/UnsavedEffect_7.ptc", EMPTY_EFFECT),
    ] {
        let main = earlier_save(session, name, body);
        if main.extension().is_some_and(|ext| ext == "ent") {
            paths.push(layers_dir(&main).join("default.layer"));
        }
        paths.extend([main.with_added_extension("meta"), main]);
    }
    let authored = session.project("UnsavedWorld_4_Layers/Extra.layer");
    fs::write(&authored, "GenericEntity Authored {}").expect("populate the matching World");
    paths.push(authored);
    let foreign = session.project("UnsavedWorld_6_Layers/notes.txt");
    fs::write(&foreign, "keep").expect("foreign file in a layers folder");
    paths.push(foreign);
    let outside = session.profile.path().join("OutsideLayers");
    fs::create_dir(&outside).expect("a directory outside the project");
    let layer = outside.join("outside.layer");
    fs::write(&layer, "").expect("a layer outside the project");
    let layers = session.project("UnsavedWorld_7_Layers");
    let junction = Command::new("cmd")
        .current_dir(&layers)
        .args(["/d", "/c", "mklink", "/J", "Foreign"])
        .arg(&outside)
        .output()
        .expect("create the fixture junction");
    assert!(
        junction.status.success(),
        "mklink /J: {}",
        String::from_utf8_lossy(&junction.stderr)
    );
    paths.extend([layer, layers.join("Foreign").join("outside.layer")]);
    paths
        .into_iter()
        .map(|p| {
            let bytes = fs::read(&p).expect("original fixture bytes");
            (p, bytes)
        })
        .collect()
}

fn pending_world_save_as(session: &Session) {
    let pid = session.running.pid();
    let created = enfusion_logistics::launch::runtime::host::process_creation_time(pid)
        .expect("Workbench creation time");
    let folder =
        std::path::PathBuf::from(std::env::var_os("LOCALAPPDATA").expect("local application data"))
            .join("EnfusionTools/PendingParticleSaves");
    fs::create_dir_all(&folder).expect("pending records directory");
    let record = tempfile::Builder::new()
        .prefix(&format!("{pid}-{created}"))
        .suffix(".json")
        .rand_bytes(0)
        .tempfile_in(folder)
        .expect("reserve this Workbench's pending record");
    serde_json::to_writer(
        record.as_file(),
        &json!({
            "pid":pid, "process_creation_time":created, "destination":session.project("Pending.ptc")
        }),
    )
    .expect("fixture save record");
    let result = session.cli(&["world-save-as", "Waiting.ent"]);
    assert_eq!(result.code, Some(1));
    assert!(
        result
            .stderr
            .contains("previous Particle save requires reconciliation"),
        "{}",
        result.stderr
    );
    let leftover = earlier_save(session, "UnsavedEffect_9.ptc", EMPTY_EFFECT);
    for args in [&["close"][..], &["close-editor", "world"]] {
        let rejected = session.cli(args);
        assert_eq!(rejected.code, Some(1));
        assert!(
            rejected
                .stderr
                .contains("previous Particle save requires reconciliation")
        );
        assert_bundle(&leftover, true);
    }
    assert!(record.path().is_file());
    assert!(!session.project("Waiting.ent").exists());
}

async fn dirty_unnamed_world(session: &Session) {
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_BASE_GUID,
        fixtures::PREFAB_BASE_REL
    );
    for command in ["world-save-as", "save-all"] {
        session.done(&["close-editor", "world"], "closed");
        session.open_module("WorldEditor").await;
        session.done(
            &["entity-create", &prefab, "--name", "DTF_UnnamedEdit"],
            "created",
        );
        let destination = if command == "world-save-as" {
            assert_saved_world(
                session,
                "Dirty.ent",
                &[".ent", ".ent.meta", "_Layers/default.layer"],
            );
            session.project("Dirty.ent")
        } else {
            let saved = session.done(&["save-all"], "observed_editors_saved");
            let file = Path::new(
                saved["saved"][0]["destination"]
                    .as_str()
                    .expect("generated World"),
            );
            assert_eq!(file.parent(), Some(session.fixture.project_dir()));
            assert!(
                file.file_stem()
                    .expect("automatic name")
                    .to_string_lossy()
                    .starts_with("UnsavedWorld_")
            );
            file.to_owned()
        };
        let layer = format!(
            "{}_Layers/default.layer",
            EnginePath::plain(&destination.with_extension(""))
        );
        assert!(
            fs::read_to_string(layer)
                .expect("saved unnamed edit")
                .contains("DTF_UnnamedEdit")
        );
    }
}

async fn prefab_world_save_as(session: &Session) {
    session.done(&["close-editor", "world"], "closed");
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_BASE_GUID,
        fixtures::PREFAB_BASE_REL
    );
    assert!(
        session
            .workbench
            .client()
            .native()
            .open_resource(&prefab)
            .await
            .expect("open the prefab in Resource Manager")
            .opened
    );
    let automation = uiautomation::UIAutomation::new().expect("UI Automation");
    let button = automation
        .create_matcher()
        .process_id(session.running.pid().get())
        .control_type(uiautomation::types::ControlType::Button)
        .name("Edit Prefab")
        .depth(48)
        .find_first()
        .expect("Resource Manager's Edit Prefab button");
    button
        .get_pattern::<uiautomation::patterns::UIInvokePattern>()
        .expect("Edit Prefab action")
        .invoke()
        .expect("enter prefab edit mode");
    tokio::time::timeout(Duration::from_secs(12), async {
        while !session
            .workbench
            .client()
            .helper()
            .world_binding()
            .await
            .expect("prefab edit binding")
            .is_prefab_edit_mode
        {
            tokio::time::sleep(Duration::from_millis(100)).await;
        }
    })
    .await
    .expect("the World Editor enters prefab edit mode");
    session.refused(&["world-save-as", "Prefab.ent"], "prefab-edit-mode");
    assert!(!session.project("Prefab.ent").exists());
}

fn assert_saved_world(session: &Session, destination: &str, suffixes: &[&str]) {
    let saved = session.done(&["world-save-as", destination], "saved");
    assert_eq!(saved["editor"], "world");
    let file = session
        .project(destination)
        .canonicalize()
        .expect("saved World");
    assert_eq!(
        fs::canonicalize(saved["destination"].as_str().expect("destination"))
            .expect("reported World"),
        file
    );
    let stem = EnginePath::plain(&file.with_extension(""));
    let expected = suffixes
        .iter()
        .map(|suffix| fs::canonicalize(format!("{stem}{suffix}")).expect("World companion"))
        .collect::<BTreeSet<_>>();
    let written = saved["changed_files"]
        .as_array()
        .expect("written World files")
        .iter()
        .map(|file| fs::canonicalize(file.as_str().expect("file path")).expect("written file"))
        .collect::<BTreeSet<_>>();
    assert_eq!(written, expected);
    let editor = session.done(&["editor-status", "world"], "open");
    let doc = &editor["documents"][0];
    assert_eq!(doc["dirty"], false);
    let registered = &doc["registered_resource"];
    assert_eq!(
        fs::canonicalize(
            registered["absolute_path"]
                .as_str()
                .expect("registered World")
        )
        .expect("registered file"),
        file
    );
}

async fn named_world_save_as(session: &Session) {
    let parent = format!(
        "{{{}}}{}",
        fixtures::SAVE_TARGET_WORLD_GUID,
        fixtures::SAVE_TARGET_WORLD_REL
    );
    fs::write(
        session.project("Worlds/DTF_LayerParent.ent"),
        format!("SubScene {{\n Parent \"{parent}\"\n}}\n"),
    )
    .expect("give the source World a parent");
    let nested = session.project("Worlds/DTF_LayerParent_Layers/Group/Deep");
    fs::create_dir(&nested).expect("create a nested layer folder");
    fs::write(
        nested.join("Marker.layer"),
        "GenericEntity DTF_DeepMarker {}\n",
    )
    .expect("author a nested layer");
    session.workbench.client().fixture_call("EWC_ModBind", json!({"moduleName":"WorldEditor", "resource":"{76AE2D30E18295BD}Worlds/DTF_LayerParent.ent"}), None).await.expect("open the layered World");
    let suffixes = [
        ".ent",
        ".ent.meta",
        "_Layers/default.layer",
        "_Layers/Group/Inner.layer",
        "_Layers/Group/Child.layer",
        "_Layers/Group/Deep/Marker.layer",
    ];
    let bytes = || {
        suffixes.map(|suffix| {
            fs::read(session.project(&format!("Worlds/DTF_LayerParent{suffix}")))
                .expect("read original World bundle")
        })
    };
    let before = bytes();
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_BASE_GUID,
        fixtures::PREFAB_BASE_REL
    );
    session.done(
        &["entity-create", &prefab, "--name", "DTF_BeforeCopy"],
        "created",
    );
    assert_eq!(
        session.done(&["editor-status", "world"], "open")["documents"][0]["dirty"],
        true
    );
    let copy = session.project("Worlds/DTF_Copy.ent");
    assert_saved_world(session, &EnginePath::plain(&copy), &suffixes);
    assert_eq!(bytes(), before);
    assert!(
        fs::read_to_string(&copy)
            .expect("World copy")
            .contains(&format!("Parent \"{parent}\""))
    );
    let layer = session.project("Worlds/DTF_Copy_Layers/default.layer");
    assert!(
        fs::read_to_string(&layer)
            .expect("copied layer")
            .contains("DTF_BeforeCopy")
    );
    assert!(
        fs::read_to_string(session.project("Worlds/DTF_Copy_Layers/Group/Deep/Marker.layer"))
            .expect("nested layer copy")
            .contains("DTF_DeepMarker")
    );
    session.done(
        &["entity-create", &prefab, "--name", "DTF_AfterCopy"],
        "created",
    );
    let saved = session.done(&["save-all"], "observed_editors_saved");
    assert_eq!(
        fs::canonicalize(
            saved["saved"][0]["destination"]
                .as_str()
                .expect("saved World")
        )
        .expect("save-all destination"),
        copy.canonicalize().expect("World copy")
    );
    assert_eq!(
        saved["saved"][0]["changed_files"],
        json!([EnginePath::plain(
            &layer.canonicalize().expect("saved layer")
        )])
    );
    assert!(
        fs::read_to_string(layer)
            .expect("edited layer copy")
            .contains("DTF_AfterCopy")
    );
    assert_eq!(bytes(), before);
}

fn model_registration(session: &Session) {
    let relative = "Models/DTF_Box.fbx";
    let source = session.project(relative);
    fs::create_dir(source.parent().expect("model folder"))
        .expect("create the scratch model folder");
    fs::copy(
        concat!(env!("CARGO_MANIFEST_DIR"), "/tests/fixtures/DTF_Box.fbx"),
        &source,
    )
    .expect("copy the text box into the project");
    let unregistered = session.refused(&["rebuild-resource", relative], "not-registered");
    assert!(
        unregistered["message"]
            .as_str()
            .expect("registration advice")
            .contains("register-resource")
    );
    let command = ["register-resource", relative, "--timeout", "60"];
    for extension in ["xob", "txo"] {
        let occupied = source.with_extension(extension);
        fs::write(&occupied, b"original").expect("occupy the output");
        let refused = session.unregistered(&command, "output-exists");
        assert!(refused.contains(&format!("DTF_Box.{extension}")));
        assert_eq!(fs::read(&occupied).expect("preserved output"), b"original");
        fs::remove_file(occupied).expect("release the scratch output");
    }
    let result = session.done(&command, "registered");
    let name = result["resources"][0]
        .as_str()
        .expect("model resource name");
    assert!(name.ends_with("}Models/DTF_Box.xob"));
    assert_eq!(
        fs::read(&source).expect("preserved source"),
        include_bytes!("fixtures/DTF_Box.fbx")
    );
    let sidecar = fs::read_to_string(source.with_extension("xob.meta")).expect("model sidecar");
    assert!(sidecar.contains(&format!("Name \"{name}\"")));
    assert!(source.with_extension("xob").is_file());
    assert!(
        fs::read_to_string(source.with_extension("txo"))
            .expect("model intermediate")
            .contains("$mesh \"Box\"")
    );
    assert_eq!(
        session.done(&["resource-info", name], "readable")["info"]["resourceName"],
        name
    );
    let repeat = session.unregistered(&command, "metadata-exists");
    assert!(repeat.contains("DTF_Box.xob.meta"));
    session.unregistered(
        &["register-resource", "Models/DTF_Box.xob"],
        "metadata-exists",
    );
    model_rebuild(session, relative, name);
}

fn model_rebuild(session: &Session, relative: &str, name: &str) {
    let source = session.project(relative);
    let output = source.with_extension("xob");
    let sidecar = source.with_extension("xob.meta");
    let original = fs::read(&output).expect("original box model");
    let settings = fs::read_to_string(&sidecar).expect("original model settings");
    let command = ["rebuild-resource", relative, "--timeout", "60"];
    let modified = || {
        fs::metadata(&output)
            .expect("built model")
            .modified()
            .expect("write time")
    };
    let before = modified();
    let rebuilt = session.done(&command, "rebuilt");
    assert_eq!(rebuilt["resource_name"], name);
    assert_eq!(
        Path::new(rebuilt["absolute_path"].as_str().expect("source path")),
        source
    );
    assert_ne!(
        modified(),
        before,
        "unchanged geometry still gets a fresh XOB"
    );
    assert_eq!(fs::read(&output).expect("unchanged box"), original);
    let displaced = include_str!("fixtures/DTF_Box.fbx").replacen("-50,-50,-50", "-80,-50,-50", 1);
    fs::write(&source, displaced).expect("move one vertex");
    assert_eq!(session.done(&command, "rebuilt")["resource_name"], name);
    assert_ne!(fs::read(&output).expect("displaced box"), original);
    let material_name = session.done(&["resource-info", "Materials/DTF_Live.emat"], "readable");
    let material_name = material_name["info"]["resourceName"]
        .as_str()
        .expect("material name");
    let default_material = settings
        .split_once("AssignedMaterial \"")
        .expect("box material")
        .1
        .split('"')
        .next()
        .expect("original assignment");
    let authored = settings.replace(default_material, material_name);
    fs::write(&sidecar, format!("{}\r\n", authored.replace('\n', "\r\n")))
        .expect("change the assignment and sidecar formatting");
    assert_eq!(session.done(&command, "rebuilt")["resource_name"], name);
    assert_eq!(
        fs::read_to_string(sidecar).expect("rebuilt settings"),
        authored
    );
    let material = session.cli(&["rebuild-resource", "Materials/DTF_Live.emat"]);
    assert_eq!(material.code, Some(1));
    assert!(material.stderr.contains(".fbx model source"));
}

fn failed_model_import(session: &Session) {
    let relative = "Models/Broken.fbx";
    let source = session.project(relative);
    fs::write(&source, b"not an FBX model").expect("write an invalid FBX");
    let outcome = session.unregistered(&["register-resource", relative], "unresolved");
    assert!(outcome.contains("Broken.xob.meta"));
    assert!(source.with_extension("xob.meta").is_file());
    assert!(!source.with_extension("xob").exists());
    assert!(!source.with_extension("txo").exists());
    // The command closed Workbench's failure notice, so the next one runs.
    let meta = source.with_extension("xob.meta");
    let registered = fs::read(&meta).expect("failed import kept metadata");
    let rebuilt = session.cli(&["rebuild-resource", relative]);
    assert_eq!((rebuilt.code, rebuilt.state()), (Some(1), "unresolved"));
    assert_eq!(
        fs::read(meta).expect("same metadata after failure"),
        registered
    );
    assert_eq!(
        fs::read(&source).expect("preserved FBX"),
        b"not an FBX model"
    );
    assert!(!source.with_extension("xob").exists());
    assert!(!source.with_extension("txo").exists());
}

#[tokio::test(flavor = "multi_thread")]
#[ignore = "starts a real Workbench; set DUCT_TALE_RUN_LIVE_WORKBENCH=1; see module docs"]
async fn commands_on_an_open_world() {
    if !gate() {
        return;
    }
    let _serial = live_serial();
    let mut session = Session::start("cli-world", true).await;
    terrain_commands(&session);
    selection_commands(&session);
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_BASE_GUID,
        fixtures::PREFAB_BASE_REL
    );

    session.refused(
        &["entity-create", "{0000000000000001}Prefabs/Missing.et"],
        "resource-load-failed",
    );
    let created = session.done(
        &[
            "entity-create",
            &prefab,
            "--x",
            "1",
            "--z",
            "-2",
            "--name",
            "DTF_Live",
        ],
        "created",
    );
    assert_eq!(created["name"], "DTF_Live");
    let id = created["id"].as_str().expect("the new entity's id");
    let found = session.done(&["entity-get", id], "found");
    assert_eq!(
        session.done(&["component-list", id], "listed")["components"],
        json!([])
    );
    session.refused(&["component-list", ""], "invalid-request");
    session.refused(&["component-list", "DTF_Live"], "entity-not-found");
    assert_eq!(found["prefab"], created["prefab"]);
    session.refused(&["entity-get", "0"], "entity-not-found");

    let peer = session.done(
        &["entity-create", &prefab, "--name", "DTF_ListPeer"],
        "created",
    );
    let page = session.done(
        &["entity-list", "--query", "DTF_L", "--limit", "1"],
        "listed",
    );
    assert_eq!(page["offset"], 0);
    assert_eq!(page["total_count"], 2);
    assert_eq!(page["returned_count"], 1);
    assert_eq!(page["has_more"], true);
    let next = session.done(
        &[
            "entity-list",
            "--query",
            "DTF_L",
            "--offset",
            "1",
            "--limit",
            "1",
        ],
        "listed",
    );
    assert_eq!(next["total_count"], 2);
    assert_eq!(next["offset"], 1);
    assert_eq!(next["has_more"], false);
    let ids = [&page["entities"][0]["id"], &next["entities"][0]["id"]];
    assert!(ids.contains(&&created["id"]) && ids.contains(&&peer["id"]));
    let row = &page["entities"][0];
    let single = session.done(
        &["entity-get", row["id"].as_str().expect("the listed id")],
        "found",
    );
    for key in ["name", "class_name", "position", "sub_scene", "layer_id"] {
        assert_eq!(row[key], single[key]);
    }
    assert!(row["resource_name"].is_string());
    let layer = row["layer_id"].as_i64().expect("listed layer").to_string();
    let sub_scene = row["sub_scene"]
        .as_i64()
        .expect("listed sub-scene")
        .to_string();
    let filtered = session.done(
        &[
            "entity-list",
            "--query",
            "DTF_Li",
            "--class-name",
            "eneric",
            "--layer-id",
            &layer,
            "--sub-scene",
            &sub_scene,
        ],
        "listed",
    );
    assert_eq!(filtered["total_count"], 2);
    assert_eq!(
        filtered["entities"].as_array().expect("listed rows").len(),
        2
    );
    for args in [
        ["--query", "dtf_live"],
        ["--class-name", "genericentity"],
        ["--layer-id", "2147483647"],
        ["--sub-scene", "2147483647"],
        ["--offset", "2147483647"],
    ] {
        let empty = session.done(&["entity-list", args[0], args[1]], "listed");
        assert_eq!(empty["entities"], json!([]));
        assert_eq!(empty["returned_count"], 0);
        assert_eq!(empty["has_more"], false);
    }

    let world = session.cli(&["editor-status", "world"]);
    assert_eq!(
        world.result["documents"][0]["dirty"], true,
        "the edit left the World clean"
    );
    session.done(&["save-all"], "observed_editors_saved");
    assert!(
        layer_names(&session.project("Worlds"), "DTF_Live"),
        "no saved layer names the new entity"
    );

    session.refuse_entity_edits("entity-not-found");
    session.refused(&["entity-properties", "DTF_Live"], "entity-not-found");
    session.refused(
        &["entity-property-get", "DTF_Live", "coords"],
        "entity-not-found",
    );
    let parent_id = peer["id"].as_str().expect("parent editor id");
    session.refused(&["entity-rename", id, ""], "invalid-request");
    session.refused(&["entity-move", id, "NaN", "0", "0"], "invalid-request");
    session.refused(&["entity-rotate", id, "0", "inf", "0"], "invalid-request");
    session.refused(&["entity-reparent", id, ""], "invalid-request");
    session.refused(&["entity-reparent", id, "0"], "parent-not-found");
    session.refused(&["entity-reparent", id, id], "invalid-request");
    assert_eq!(session.done(&["entity-get", id], "found"), found);

    session.refused(&["entity-get", "DTF_Live"], "entity-not-found");
    let rename = ["entity-rename", id, "DTF_Edited"];
    assert_eq!(
        session.done(&rename, "renamed")["entity"]["name"],
        "DTF_Edited"
    );
    session.done(&["entity-move", parent_id, "100", "0", "0"], "moved");
    let reparent = ["entity-reparent", id, parent_id];
    let child = session.done(&reparent, "reparented");
    assert_eq!(child["entity"]["parent_id"], parent_id);
    assert_eq!(child["entity"]["coords"], found["coords"]);
    session.refused(&["entity-reparent", parent_id, id], "invalid-request");

    // Values that need every digit a float holds, and angles past a full turn.
    session.done(
        &["entity-move", id, "1234.5678", "0.1", "-0.000123"],
        "moved",
    );
    session.done(&["entity-rotate", id, "370", "-190", "0.5"], "rotated");
    let move_child = ["entity-move", id, "4.5", "-2", "7"];
    let moved = session.done(&move_child, "moved");
    assert_eq!(moved["entity"]["coords"], json!([4.5, -2.0, 7.0]));
    assert_eq!(moved["entity"]["position"], "104.5 -2 7");
    let rotate = ["entity-rotate", id, "15", "-25", "35"];
    let rotated = session.done(&rotate, "rotated");
    let transform = session.done(&["entity-world-transform", id], "found");
    assert_eq!(transform["position"], json!([104.5, -2.0, 7.0]));
    assert_eq!(rotated["entity"]["rotation"], json!([15.0, -25.0, 35.0]));
    for args in [&rename[..], &move_child, &rotate, &reparent] {
        assert_eq!(session.done(args, "already")["entity"], rotated["entity"]);
    }

    session.done(&["save-all"], "observed_editors_saved");
    let layer = fs::read_to_string(session.project("Worlds/DTF_SaveTarget_default.layer"))
        .expect("saved fixture layer");
    assert!(!layer.contains("DTF_Live"), "old name in {layer}");
    let parent = layer.split_once(" DTF_ListPeer ").expect("saved parent").1;
    let parent = parent.split("\n}").next().expect("parent block");
    let child = parent
        .split_once(" DTF_Edited ")
        .expect("child inside the saved parent")
        .1;
    assert!(
        child.lines().any(|line| line.trim() == "coords 4.5 -2 7"),
        "{child}"
    );
    assert!(
        child.lines().any(|line| line.trim() == "angles 15 -25 35"),
        "{child}"
    );

    session.done(&["entity-rotate", id, "0", "0", "0"], "rotated");
    session.done(&["entity-rotate", parent_id, "0", "90", "0"], "rotated");
    let parent_transform = session.done(&["entity-world-transform", parent_id], "found");
    let child_transform = session.done(&["entity-world-transform", id], "found");
    assert_eq!(child_transform["rotation"], parent_transform["rotation"]);
    assert_ne!(child_transform["rotation"], json!([0.0, 0.0, 0.0]));
    session.refused(&["entity-world-transform", ""], "invalid-request");
    session.refused(
        &["entity-world-transform", "DTF_Edited"],
        "entity-not-found",
    );
    let deleted = session.done(&["entity-delete", id], "deleted");
    assert_eq!(deleted["name"], "DTF_Edited");
    session.refused(&["entity-get", id], "entity-not-found");
    session.refused(&["entity-delete", id], "entity-not-found");
    let leftovers = [
        earlier_save(&session, "UnsavedEffect_1.ptc", EMPTY_EFFECT),
        earlier_save(
            &session,
            "UnsavedTree_2.bt",
            &EMPTY_TREE.replace("test_behavior_tree_1.bt", "UnsavedTree_2.bt"),
        ),
        earlier_save(&session, "UnsavedWorld_3.ent", ""),
    ];
    let locked = earlier_save(&session, "UnsavedEffect_10.ptc", EMPTY_EFFECT);
    session.done(&["save-all"], "observed_editors_saved");
    for path in &leftovers {
        assert_bundle(path, true);
    }
    assert!(
        !layer_names(&session.project("Worlds"), "DTF_Edited"),
        "a saved layer still names the deleted entity"
    );

    let layers = session.done(&["layer-list"], "listed");
    let active = session.done(&["layer-active"], "found");
    let layer_id = active["layer_id"].to_string();
    let info = session.done(&["layer-info", &layer_id], "found");
    let spatial_peer = session.done(&["world-query-radius", "100 0 0", "1"], "listed");
    assert!(
        spatial_peer["entities"]
            .as_array()
            .expect("radius rows")
            .iter()
            .any(|row| row["id"] == parent_id)
    );
    session.done(&["selection-set", parent_id], "selected");
    assert_eq!(
        session.done(&["selection-get"], "listed")["entities"][0]["id"],
        parent_id
    );
    session.done(&["play"], "playing");
    session.refused(&["world-save-as", "InPlay.ent"], "playing");
    session.refused(&["selection-get"], "in-play-mode");
    session.refused(&["selection-set"], "playing");
    session.refused(&["terrain-bounds"], "terrain-unavailable");
    session.refused(
        &["terrain-sample", "16", "16", "0.01"],
        "terrain-unavailable",
    );
    session.refused(&["terrain-height", "16", "17"], "terrain-unavailable");
    session.refused(&["world-query-radius", "100 0 0", "1"], "in-play-mode");
    session.refused(
        &[
            "world-query-trace",
            "80 8 80",
            "80 -4 80",
            "--targets",
            "terrain",
        ],
        "in-play-mode",
    );
    assert_eq!(session.done(&["layer-list"], "listed"), layers);
    assert_eq!(session.done(&["layer-active"], "found"), active);
    assert_eq!(session.done(&["layer-info", &layer_id], "found"), info);
    for command in ["layer-lock", "layer-unlock", "layer-activate"] {
        session.refused(&[command, &layer_id], "playing");
    }
    session.refused(&["entity-create", &prefab], "playing");
    session.refused(&["entity-delete", id], "playing");
    session.refuse_entity_edits("playing");
    session.refused(&["entity-properties", id], "in-play-mode");
    session.refused(&["component-list", id], "in-play-mode");
    session.refused(&["entity-property-get", id, "coords"], "in-play-mode");
    session.refused(&["entity-array-items", id, "components"], "in-play-mode");
    session.refused(&["entity-world-transform", id], "in-play-mode");
    session.done(&["stop-play"], "stopped");
    session.done(&["reload-scripts", "PC"], "reloaded");
    for path in &leftovers {
        assert_bundle(path, true);
    }
    session.open_module("ScriptEditor").await;
    let closed = session.done(&["close-editor", "script"], "closed");
    assert_eq!(closed["removed_auto_saves"], json!([]));
    for path in &leftovers {
        assert_bundle(path, true);
    }
    property_commands(&session);
    layer_commands(&session).await;
    world_query_commands(&session, &prefab).await;
    duplicate_across_subscenes(&session);
    hidden_layer_selection(&session).await;
    duplicate_commands(&session);
    let kept = files_to_keep(&session);
    let closed = session.done(&["close-editor", "world"], "closed");
    let [effect, tree, world] = &leftovers;
    assert_eq!(closed["removed_auto_saves"], json!([world]));
    assert_bundle(world, false);
    assert_bundle(effect, true);
    assert_bundle(tree, true);
    earlier_save(&session, "UnsavedWorld_3.ent", "");
    let unavailable = session.cli(&["close-editor", "world"]);
    assert_eq!(
        (unavailable.code, unavailable.state()),
        (Some(1), "unresolved")
    );
    assert_bundle(world, true);

    session.open_module("BehaviorEditor").await;
    session.menu("BehaviorEditor", ["File", "New"]).await;
    use std::os::windows::fs::OpenOptionsExt as _;
    let lock = fs::OpenOptions::new()
        .read(true)
        .share_mode(0)
        .open(locked.with_added_extension("meta"))
        .expect("lock the auto-save metadata");
    let closed = session.close();
    drop(lock);
    assert_bundle(&locked, true);
    let removed = closed["removed_auto_saves"]
        .as_array()
        .expect("removed main paths");
    assert_eq!(removed.len(), 4, "three earlier files and the new tree");
    for path in &leftovers {
        assert!(removed.contains(&json!(path)));
        assert_bundle(path, false);
    }
    let fresh = removed
        .iter()
        .find(|p| !leftovers.iter().any(|old| json!(old) == **p))
        .and_then(Value::as_str)
        .expect("the tree saved during close");
    let fresh = Path::new(fresh);
    assert!(
        fresh
            .file_name()
            .expect("tree file")
            .to_string_lossy()
            .starts_with("UnsavedTree_")
    );
    assert_bundle(fresh, false);
    assert_eq!(closed["saved"], json!([]));
    for (path, bytes) in kept {
        assert_eq!(fs::read(&path).expect("preserved file"), bytes, "{path:?}");
    }
}

async fn hidden_layer_selection(session: &Session) {
    use std::io::Write as _;

    // World Editor restores layer visibility from the session's private INI when it opens a World.
    let ini = fs::read_dir(session.profile.path())
        .expect("private profile")
        .flatten()
        .find(|entry| {
            entry
                .file_name()
                .to_string_lossy()
                .starts_with("duct-forcesettings-")
        })
        .expect("the launcher's settings file");
    let world = r"%24DuctFixtureAssets%3AWorlds%5CDTF_LayerParent.ent";
    let mut settings = fs::OpenOptions::new()
        .append(true)
        .open(ini.path())
        .expect("open private settings");
    writeln!(settings, "\n[World%20Editor]\nWorlds\\{world}\\HierarchyWindow\\SubScenes\\{world}\\Layers\\default\\Visible=false")
        .expect("hide the default layer of the next fixture World");
    drop(settings);
    let bound = session.workbench.client().fixture_call(
        "EWC_ModBind",
        json!({"moduleName": "WorldEditor", "resource": "{76AE2D30E18295BD}Worlds/DTF_LayerParent.ent"}),
        None,
    ).await.expect("open the fixture World");
    assert_eq!(bound["nativeReturn"], 1);
    let page = session.done(&["entity-list", "--query", "DTF_ParentMarker"], "listed");
    let marker = &page["entities"][0];
    let layer = marker["layer_id"].to_string();
    let info = session.done(&["layer-info", &layer], "found");
    assert_eq!(info["visible"], false);
    session.done(
        &["selection-set", marker["id"].as_str().expect("marker id")],
        "selected",
    );
    assert_eq!(
        session.done(&["selection-get"], "listed")["entities"],
        page["entities"]
    );
    assert_eq!(session.done(&["layer-info", &layer], "found"), info);
}

fn fixture_entity(session: &Session, filters: &[&str]) -> Value {
    let page = session.done(&[&["entity-list"][..], filters].concat(), "listed");
    assert_eq!(page["total_count"], 1, "{page}");
    let id = page["entities"][0]["id"]
        .as_str()
        .expect("fixture entity id");
    session.done(&["entity-get", id], "found")
}

fn read_duplicate(session: &Session, arguments: &[&str]) -> Value {
    let clone = session.done(arguments, "duplicated");
    let id = clone["id"].as_str().expect("new entity id");
    let found = session.done(&["entity-get", id], "found");
    for key in [
        "id",
        "name",
        "class_name",
        "prefab",
        "position",
        "parent_id",
        "sub_scene",
        "layer_id",
    ] {
        assert_eq!(clone[key], found[key]);
    }
    found
}

fn duplicate_across_subscenes(session: &Session) {
    let source = fixture_entity(session, &["--query", "DTF_ParentPeer"]);
    let active = session.done(&["layer-active"], "found");
    assert_ne!(source["sub_scene"], active["sub_scene"]);
    assert_eq!(source["layer_id"], active["layer_id"]);
    let id = source["id"].as_str().expect("nested source id");
    let clone = read_duplicate(
        session,
        &["entity-duplicate", id, "--name", "DTF_CrossSceneClone"],
    );
    assert_eq!(clone["sub_scene"], active["sub_scene"]);
    assert_eq!(clone["layer_id"], active["layer_id"]);
    assert_eq!(clone["parent_id"], "");
    assert_eq!(clone["position"], source["position"]);
    session.done(&["save-all"], "observed_editors_saved");
    let saved = fs::read_to_string(session.project("Worlds/DTF_SaveTarget_default.layer"))
        .expect("saved active layer");
    let (_, entry) = saved
        .split_once("DTF_CrossSceneClone")
        .expect("cross-scene clone on disk");
    assert_eq!(entry.lines().nth(1).map(str::trim), Some("coords 13 6 13"));
}

fn duplicate_commands(session: &Session) {
    let inventory = session.done(&["layer-list"], "listed");
    let current = session.done(&["layer-active"], "found");
    let inner = inventory["layers"]
        .as_array()
        .expect("fixture layers")
        .iter()
        .find(|layer| layer["path"] == "Group/Inner" && layer["sub_scene"] == current["sub_scene"])
        .expect("fixture layer");
    let layer = inner["layer_id"].to_string();
    session.done(&["layer-lock", &layer], "locked");
    let locked = session.done(&["layer-activate", &layer], "active");
    assert_eq!(locked["layer"]["locked"], true);
    session.done(&["layer-unlock", &layer], "unlocked");
    let hidden = session.done(
        &["layer-activate", &current["layer_id"].to_string()],
        "active",
    );
    assert_eq!(hidden["layer"]["visible"], false);
    session.done(&["layer-activate", &layer], "active");
    assert_eq!(
        session.done(&["editor-status", "world"], "open")["documents"][0]["dirty"],
        false
    );
    assert_eq!(
        session.done(&["save-all"], "observed_editors_saved")["saved"],
        json!([])
    );
    let parent = fixture_entity(session, &["--query", "DTF_ParentMarker"]);
    let child = fixture_entity(session, &["--query", "DTF_ParentPeer"]);
    let active = session.done(&["layer-active"], "found");
    assert_eq!(active["sub_scene"], parent["sub_scene"]);
    assert_ne!(active["layer_id"], parent["layer_id"]);
    let id = parent["id"].as_str().expect("prefab instance id");
    let child_id = child["id"].as_str().expect("nested entity id");
    assert_eq!(child["parent_id"], id);
    let active_layer = active["layer_id"].to_string();
    let source_layer = parent["layer_id"].to_string();
    // A locked source layer does not stop a clone that goes to another layer.
    session.done(&["layer-lock", &source_layer], "locked");
    let from_locked = read_duplicate(
        session,
        &["entity-duplicate", id, "--name", "DTF_FromLocked"],
    );
    session.done(&["layer-unlock", &source_layer], "unlocked");
    session.done(
        &[
            "entity-delete",
            from_locked["id"].as_str().expect("clone id"),
        ],
        "deleted",
    );
    session.done(&["layer-lock", &active_layer], "locked");
    session.refused(
        &["entity-duplicate", id, "--name", "DTF_RefusedClone"],
        "layer-locked",
    );
    session.done(&["layer-unlock", &active_layer], "unlocked");
    assert_eq!(
        session.done(&["entity-list", "--query", "DTF_RefusedClone"], "listed")["total_count"],
        0
    );
    session.done(&["selection-set", child_id], "selected");

    let root = read_duplicate(
        session,
        &["entity-duplicate", id, "--name", "DTF_NamedClone"],
    );
    assert_ne!(root["id"], parent["id"]);
    assert_eq!(root["name"], "DTF_NamedClone");
    assert_eq!(root["parent_id"], "");
    assert_eq!(root["prefab"], parent["prefab"]);
    let copied_child = fixture_entity(
        session,
        &["--layer-id", &active_layer, "--query", "DTF_ParentPeer"],
    );
    assert_eq!(copied_child["parent_id"], root["id"]);
    let copied_id = copied_child["id"].as_str().expect("cloned child id");
    let sibling = read_duplicate(session, &["entity-duplicate", copied_id]);
    assert_ne!(sibling["id"], copied_child["id"]);
    assert_eq!(sibling["name"], "");
    assert_eq!(sibling["parent_id"], root["id"]);
    assert_eq!(sibling["coords"], child["coords"]);
    let detached = read_duplicate(
        session,
        &["entity-duplicate", child_id, "--name", "DTF_Detached"],
    );
    assert_eq!(detached["parent_id"], "");
    assert_eq!(detached["position"], child["position"]);
    for clone in [&root, &sibling, &detached] {
        assert_eq!(clone["sub_scene"], active["sub_scene"]);
        assert_eq!(clone["layer_id"], active["layer_id"]);
    }
    assert_eq!(
        session.cli(&["editor-status", "world"]).result["documents"][0]["dirty"],
        true
    );
    let receipt = session.done(&["save-all"], "observed_editors_saved");
    let file = session
        .project("Worlds/DTF_LayerParent_Layers/Group/Inner.layer")
        .canonicalize()
        .expect("clone layer on disk");
    let files = receipt["saved"][0]["changed_files"]
        .as_array()
        .expect("saved files");
    assert!(
        files
            .iter()
            .filter_map(Value::as_str)
            .any(|path| fs::canonicalize(path).expect("saved file on disk") == file),
        "{receipt}"
    );
    let saved = fs::read_to_string(&file).expect("saved clone layer");
    let (_, root_block) = saved
        .split_once("GenericEntity DTF_NamedClone : ")
        .expect("named clone");
    let block = root_block.split_once("\n}").expect("end of cloned root").0;
    let prefab = parent["prefab"].as_str().expect("source prefab");
    let child_prefab = child["prefab"].as_str().expect("child prefab");
    assert!(block.starts_with(&format!("\"{prefab}\"")), "{block}");
    assert!(block.contains("m_sLabel \"DTF clone override\""), "{block}");
    let (_, children) = block
        .split_once(&format!("$grp GenericEntity : \"{child_prefab}\" {{"))
        .expect("saved child prefab group");
    let name = copied_child["name"].as_str().expect("copied child name");
    assert!(
        children
            .lines()
            .any(|line| line.trim() == format!("{name} {{"))
    );
    assert!(children.lines().any(|line| line.trim() == "{"));
    assert_eq!(
        children
            .lines()
            .filter(|line| line.trim() == "coords 4 5 6")
            .count(),
        2,
        "{block}"
    );
    let (_, detached_block) = saved
        .split_once("GenericEntity DTF_Detached : ")
        .expect("detached root");
    assert!(
        detached_block
            .split_once("\n}")
            .expect("end of detached root")
            .0
            .lines()
            .any(|line| line.trim() == "coords 13 6 13")
    );
    session.done(
        &[
            "entity-create",
            prefab,
            "--name",
            "DTF_ActivatedLayerEntity",
        ],
        "created",
    );
    session.done(&["save-all"], "observed_editors_saved");
    assert!(
        fs::read_to_string(file)
            .expect("created entity's layer")
            .contains("DTF_ActivatedLayerEntity")
    );
}

fn selection_commands(session: &Session) {
    let page = session.done(
        &["entity-list", "--query", "DTF_Select", "--limit", "200"],
        "listed",
    );
    let rows = page["entities"].as_array().expect("fixture entities");
    assert_eq!(rows.len(), 200);
    let mut ids = vec!["selection-set"];
    ids.extend(
        rows.iter()
            .rev()
            .map(|row| row["id"].as_str().expect("editor id")),
    );
    let selected = session.done(&ids, "selected");
    assert_eq!(
        selected["selection"]["entities"],
        json!(rows.iter().rev().collect::<Vec<_>>())
    );
    assert_eq!(
        session.done(&ids, "already")["selection"],
        selected["selection"]
    );
    ids.push("0");
    assert!(
        session.refused(&ids, "invalid-request")["message"]
            .as_str()
            .expect("limit")
            .contains("200")
    );
    let id = ids[1];
    for (invalid, code) in [(id, "invalid-request"), ("0", "entity-not-found")] {
        let rejected = session.refused(&["selection-set", id, invalid], code);
        assert!(
            rejected["message"]
                .as_str()
                .expect("refusal")
                .contains(invalid)
        );
    }
    assert_eq!(
        session.done(&["selection-get", "--limit", "200"], "listed"),
        selected["selection"]
    );
    let page = session.done(
        &["selection-get", "--offset", "1", "--limit", "1"],
        "listed",
    );
    assert_eq!(page["entities"], json!([rows[198]]));
    assert_eq!(page["total_count"], 200);
    assert_eq!(page["returned_count"], 1);
    assert_eq!(page["offset"], 1);
    assert_eq!(page["has_more"], true);
    assert_eq!(
        session.done(&["selection-get"], "listed")["returned_count"],
        50
    );
    let past = session.done(&["selection-get", "--offset", "200"], "listed");
    assert_eq!(past["entities"], json!([]));
    assert_eq!(past["has_more"], false);
    for (flag, value) in [
        ("--limit", "0"),
        ("--limit", "201"),
        ("--offset", "2147483648"),
    ] {
        session.refused(&["selection-get", flag, value], "invalid-request");
    }
    session.done(&["selection-set", ids[1], ids[2]], "selected");
    let reordered = session.done(&["selection-set", ids[2], ids[1]], "selected");
    assert_eq!(
        reordered["selection"]["entities"],
        json!([rows[198], rows[199]])
    );
    assert_eq!(
        session.cli(&["editor-status", "world"]).result["documents"][0]["dirty"],
        false
    );
    assert_eq!(
        session.done(&["save-all"], "observed_editors_saved")["saved"],
        json!([])
    );
    assert_eq!(
        session.done(&["selection-set"], "selected")["selection"]["total_count"],
        0
    );
    session.done(&["selection-set"], "already");
    let batch = session.done(&["entity-list", "--query", "DTF_Batch"], "listed");
    session.done(
        &[
            "entity-delete",
            batch["entities"][0]["id"].as_str().expect("batch parent"),
        ],
        "deleted",
    );
    session.done(&["save-all"], "observed_editors_saved");
}

async fn world_query_commands(session: &Session, marker_prefab: &str) {
    let place = |prefab: &str, name: &str, x: &str| {
        session.done(
            &[
                "entity-create",
                prefab,
                "--name",
                name,
                "--x",
                x,
                "--y",
                "16",
                "--z",
                "96",
            ],
            "created",
        )
    };
    let barrel = place(
        "{7D52C517720EF2F5}Prefabs/Props/Industrial/BarrelMetal_01_blue.et",
        "DTF_QueryBarrel",
        "96",
    );
    let marker = place(marker_prefab, "DTF_QueryMarker", "98");
    let spawned = session
        .workbench
        .client()
        .fixture_call("DTF_QueryFixture", json!({}), None)
        .await
        .expect("spawn a runtime-only barrel");
    assert_eq!(spawned["status"], "ok", "{spawned}");
    session.done(&["save-all"], "observed_editors_saved");
    radius_commands(session, &barrel["id"], &marker["id"]);
    trace_commands(session, &barrel["id"]);
    assert_eq!(
        session.cli(&["editor-status", "world"]).result["documents"][0]["dirty"],
        false
    );
}

fn radius_commands(session: &Session, barrel_id: &Value, marker_id: &Value) {
    let query = |opts: &[&str]| {
        session.done(
            &[&["world-query-radius", "98 16 96", "9"][..], opts].concat(),
            "listed",
        )
    };
    let all = query(&[]);
    assert_eq!(all["total_count"], 3);
    assert_eq!(all["without_editor_id"], 1);
    let rows = all["entities"].as_array().expect("editor rows");
    assert_eq!(rows.len(), 2);
    for row in rows {
        let entity = session.done(
            &["entity-get", row["id"].as_str().expect("editor id")],
            "found",
        );
        for key in [
            "id",
            "name",
            "class_name",
            "position",
            "layer_id",
            "sub_scene",
        ] {
            assert_eq!(row[key], entity[key]);
        }
    }
    let statics = query(&["--scope", "static"]);
    assert_eq!(statics["total_count"], 2);
    assert_eq!(statics["without_editor_id"], 1);
    assert_eq!(&statics["entities"][0]["id"], barrel_id);
    assert_eq!(query(&["--require-object"]), statics);
    let dynamic = query(&["--scope", "dynamic"]);
    assert_eq!(dynamic["total_count"], 1);
    assert_eq!(dynamic["without_editor_id"], 0);
    assert_eq!(&dynamic["entities"][0]["id"], marker_id);
    assert_eq!(query(&["--class-name", "enericE"]), all);
    let filtered = query(&["--class-name", "genericentity"]);
    assert_eq!(filtered["total_count"], 0);
    assert_eq!(filtered["without_editor_id"], 0);
    assert_eq!(filtered["entities"], json!([]));
    let limited = query(&["--limit", "1"]);
    assert_eq!(limited["total_count"], all["total_count"]);
    assert_eq!(limited["without_editor_id"], all["without_editor_id"]);
    assert_eq!(
        limited["entities"].as_array().expect("limited rows").len(),
        1
    );
    let loose = session.done(&["world-query-radius", "100 16.5 96", "0.5"], "listed");
    assert_eq!(loose["total_count"], 1);
    assert_eq!(loose["without_editor_id"], 1);
    assert_eq!(loose["entities"], json!([]));
    session.refused(&["world-query-radius", "NaN 0 0", "1"], "invalid-request");
    for (radius, limit, range) in [
        ("0.009", "1", "[0.01, 50000]"),
        ("50001", "1", "[0.01, 50000]"),
        ("1", "0", "[1, 100]"),
        ("1", "101", "[1, 100]"),
    ] {
        let refusal = session.refused(
            &["world-query-radius", "0 0 0", radius, "--limit", limit],
            "invalid-request",
        );
        assert!(
            refusal["message"]
                .as_str()
                .expect("range message")
                .contains(range)
        );
    }
    let negative = session.cli(&["world-query-radius", "0 0 0", "1", "--limit", "-1"]);
    assert_eq!(negative.code, Some(2));
    assert!(negative.stderr.contains("[1, 100]"));
    assert_eq!(
        session
            .cli(&["world-query-radius", "0 0 0", "1", "--scope", "features"])
            .code,
        Some(2)
    );
}

fn trace_commands(session: &Session, barrel_id: &Value) {
    let trace = |start: &str, end: &str, opts: &[&str]| {
        session.done(
            &[&["world-query-trace", start, end][..], opts].concat(),
            "traced",
        )
    };
    let barrel = trace("96 17.8 96", "96 15 96", &[]);
    assert_eq!(&barrel["hit"]["entity_id"], barrel_id);
    assert_eq!(barrel["hit"]["class_name"], "GenericEntity");
    assert_eq!(barrel["hit"]["collider_name"], "UCL_BarrelMetal_01");
    let miss = json!({"state":"traced", "fraction":1.0, "hit":null});
    assert_eq!(
        trace("96 17.8 96", "96 15 96", &["--target-layers", "1"]),
        miss
    );
    assert_eq!(
        trace("96 17.8 96", "96 15 96", &["--target-layers", "4294967295"]),
        barrel
    );
    assert_eq!(trace("96.8 17.8 96", "96.8 15 96", &[]), miss);
    let sphere = trace("96.8 17.8 96", "96.8 15 96", &["--sphere", "0.75"]);
    let swept_box = trace(
        "96.8 17.8 96",
        "96.8 15 96",
        &["--box-min", "-1 -0.2 -0.2", "--box-max", "1 0.2 0.2"],
    );
    assert_eq!(&sphere["hit"]["entity_id"], barrel_id);
    assert_eq!(&swept_box["hit"]["entity_id"], barrel_id);
    assert!(
        sphere["fraction"].as_f64().expect("sphere fraction")
            < swept_box["fraction"].as_f64().expect("box fraction")
    );
    let loose = trace("100 21 96", "100 14 96", &["--targets", "entities"]);
    assert_eq!(loose["hit"]["entity_id"], Value::Null);
    assert_eq!(
        loose["hit"]["collider_name"],
        barrel["hit"]["collider_name"]
    );
    assert_eq!(loose["hit"]["class_name"], barrel["hit"]["class_name"]);

    let ground = trace("80 8 80", "80 -4 80", &["--targets", "terrain"]);
    assert_eq!(ground["hit"]["position"], json!([80.0, 1.0, 80.0]));
    assert!((ground["hit"]["distance"].as_f64().expect("hit distance") - 7.0).abs() < 0.001);
    assert!(ground["hit"]["normal"][1].as_f64().expect("upward normal") > 0.999);
    assert_eq!(ground["hit"]["material"], "system/terrain/default.emat");
    let terrain_id = ground["hit"]["entity_id"]
        .as_str()
        .expect("terrain editor id");
    assert_eq!(
        session.done(&["entity-get", terrain_id], "found")["class_name"],
        "GenericTerrainEntity"
    );
    assert_eq!(
        trace("80 8 80", "80 -4 80", &["--targets", "entities"]),
        miss
    );
    let ocean = trace("80 8 80", "80 -4 80", &["--targets", "ocean"]);
    assert_eq!(ocean["hit"]["position"], json!([80.0, 0.0, 80.0]));
    assert_eq!(ocean["hit"]["entity_id"], Value::Null);
    assert_eq!(ocean["hit"]["class_name"], Value::Null);
    assert_eq!(
        trace("80 8 80", "80 -4 80", &["--targets", "terrain,ocean"]),
        ground
    );

    session.refused(
        &["world-query-trace", "0 0 0", "100001 0 0"],
        "invalid-request",
    );
    session.refused(
        &["world-query-trace", "NaN 0 0", "0 0 0"],
        "invalid-request",
    );
    for opts in [
        &["--sphere", "0"][..],
        &["--sphere", "50001"],
        &["--box-min", "1 0 0", "--box-max", "0 1 1"],
        &["--box-min", "0 0 0", "--box-max", "1 100001 1"],
    ] {
        session.refused(
            &[&["world-query-trace", "0 0 0", "1 1 1"][..], opts].concat(),
            "invalid-request",
        );
    }
    for opts in [
        &["--box-min", "0 0 0"][..],
        &["--sphere", "1", "--box-min", "0 0 0", "--box-max", "1 1 1"],
        &["--target-layers", "0"],
        &["--targets", ""],
    ] {
        assert_eq!(
            session
                .cli(&[&["world-query-trace", "0 0 0", "1 1 1"][..], opts].concat())
                .code,
            Some(2)
        );
    }
}

fn terrain_commands(session: &Session) {
    let bounds = session.done(&["terrain-bounds"], "found");
    assert_eq!(bounds["min"], json!([0.0, 1.0, 0.0]));
    assert_eq!(bounds["max"], json!([256.0, 1.0, 256.0]));
    assert_eq!(bounds["resolution"], json!([129, 129]));
    assert_eq!(bounds["cell_size"], 2.0);
    let edge = session.refused(
        &["terrain-sample", "255", "255", "1"],
        "terrain-unavailable",
    );
    assert_eq!(edge["message"], "No terrain surface at X 256, Z 254");
    assert_eq!(
        session.done(&["terrain-height", "16", "17"], "found")["height"],
        1.0
    );

    let sample = ["terrain-sample", "16", "17", "2"];
    let grid = session.done(&sample, "sampled");
    assert_eq!(grid["origin"], json!([14.0, 16.0]));
    assert_eq!(grid["spacing"], 2.0);
    assert_eq!(
        (grid["columns"].as_u64(), grid["rows"].as_u64()),
        (Some(3), Some(2))
    );
    assert_eq!(grid["heights"], json!([1.0, 1.0, 1.0, 1.0, 1.0, 1.0]));
    let coarse = session.done(&[&sample[..], &["--step", "2"]].concat(), "sampled");
    assert_eq!(coarse["origin"], json!([16.0, 16.0]));
    assert_eq!(coarse["spacing"], 4.0);
    assert_eq!(coarse["heights"], json!([1.0]));
    let full = session.done(&["terrain-sample", "65", "65", "63"], "sampled");
    assert_eq!(
        full["heights"].as_array().expect("maximum grid").len(),
        4096
    );

    session.refused(&["terrain-height", "NaN", "0"], "invalid-request");
    session.refused(&["terrain-height", "-2", "16"], "terrain-unavailable");
    session.refused(&["terrain-sample", "0", "inf", "2"], "invalid-request");
    assert_eq!(
        session.cli(&[&sample[..], &["--step", "0"]].concat()).code,
        Some(2)
    );
    for (x, z, extent) in [
        ("16", "16", "-1"),
        ("16", "16", "501"),
        ("0", "16", "2"),
        ("16", "17", "0.01"),
        ("64", "64", "64"),
    ] {
        session.refused(&["terrain-sample", x, z, extent], "invalid-request");
    }
}

fn property_commands(session: &Session) {
    let prefab = format!(
        "{{{}}}{}",
        fixtures::PREFAB_CHILD_GUID,
        fixtures::PREFAB_CHILD_REL
    );
    let created = session.done(
        &["entity-create", &prefab, "--name", "DTF_Properties"],
        "created",
    );
    let id = created["id"].as_str().expect("fixture entity id");
    let component = "DTF_PropertyFixtureComponent";
    session.refused(&["component-remove", id, component], "inherited-component");
    session.refused(&["entity-properties", ""], "invalid-request");
    session.refused(
        &["entity-properties", id, "--path", "components[999]"],
        "property-not-found",
    );
    session.refused(
        &[
            "entity-property-get",
            id,
            "coords",
            "--path",
            "MissingComponent",
        ],
        "component-not-found",
    );
    let nested = "DTF_PropertyFixtureComponent.m_Nested";
    let properties = session.done(&["entity-properties", id], "listed");
    let rows = properties["properties"].as_array().expect("property rows");
    assert!(
        rows.iter()
            .any(|row| row["name"] == "coords" && row["type"] == "vector")
    );
    assert!(!rows.iter().any(|row| {
        row["name"]
            .as_str()
            .is_some_and(|name| name.starts_with("EOn"))
    }));
    let get = ["entity-property-get", id, "m_sLabel", "--path", component];
    let coords = [
        "entity-property-set",
        id,
        "coords",
        "1234.5678 0.1 -0.000123",
    ];
    session.done(&coords, "set");
    session.done(&coords, "already");
    let initial = session.done(&get, "found");
    assert_eq!(initial["property"]["value"], "");
    assert_eq!(initial["property"]["origin"], "default");
    let listed = session.done(&["entity-properties", id, "--path", component], "listed");
    assert!(
        listed["properties"]
            .as_array()
            .expect("component properties")
            .contains(&initial["property"])
    );
    session.refused(&["entity-property-get", id, ""], "invalid-request");
    session.refused(&["entity-property-get", id, "absent"], "property-not-found");
    session.refused(
        &["entity-properties", id, "--path", "MissingComponent"],
        "component-not-found",
    );
    session.refused(
        &["entity-property-clear", id, "coords", "--path", "bad[-1]"],
        "invalid-request",
    );
    session.refused(
        &[
            "entity-property-set",
            id,
            "m_Nested",
            "unreadable",
            "--path",
            component,
        ],
        "unsupported-property-type",
    );
    session.refused(
        &[
            "entity-property-set",
            id,
            "m_sNestedLabel",
            "stale",
            "--path",
            nested,
            "--expected-value",
            "another label",
        ],
        "stale-observation",
    );
    let set = [
        "entity-property-set",
        id,
        "m_sLabel",
        "AuthoredLabel",
        "--path",
        component,
    ];
    session.done(&[&set[..], &["--expected-value", ""]].concat(), "set");
    session.refused(
        &[&set[..], &["--expected-value", ""]].concat(),
        "stale-observation",
    );
    session.done(&set, "already");
    session.refused(&["component-remove", id, component], "inherited-component");
    assert_eq!(session.done(&get, "found")["property"]["origin"], "direct");
    let nested_get = [
        "entity-property-get",
        id,
        "m_sNestedLabel",
        "--path",
        nested,
    ];
    let inherited = session.done(&nested_get, "found");
    assert_eq!(inherited["property"]["value"], "fixture ancestor");
    assert_eq!(inherited["property"]["origin"], "inherited");
    session.done(
        &[
            "entity-property-set",
            id,
            "m_sNestedLabel",
            "NestedLabel",
            "--path",
            nested,
            "--expected-value",
            "fixture ancestor",
        ],
        "set",
    );
    session.done(&["save-all"], "observed_editors_saved");
    let file = session.project("Worlds/DTF_SaveTarget_default.layer");
    let saved = fs::read_to_string(&file).expect("saved fixture layer");
    assert!(
        saved.contains("AuthoredLabel") && saved.contains("NestedLabel"),
        "{saved}"
    );
    let clear = ["entity-property-clear", id, "m_sLabel", "--path", component];
    session.done(&clear, "cleared");
    session.done(&clear, "already");
    assert_eq!(session.done(&get, "found"), initial);
    session.done(
        &[
            "entity-property-clear",
            id,
            "m_sNestedLabel",
            "--path",
            nested,
        ],
        "cleared",
    );
    assert_eq!(session.done(&nested_get, "found"), inherited);
    session.done(&["save-all"], "observed_editors_saved");
    let cleared = fs::read_to_string(file).expect("saved cleared fixture layer");
    assert!(
        !cleared.contains("AuthoredLabel") && !cleared.contains("NestedLabel"),
        "{cleared}"
    );
    for (key, value, path) in [
        ("Enabled", "0", component),
        ("m_iNestedValue", "-7", nested),
        ("scale", "2.5", ""),
    ] {
        let set = ["entity-property-set", id, key, value, "--path", path];
        session.done(&set, "set");
        session.done(&set, "already");
    }
    session.refused(
        &["entity-property-set", id, "Flags", "1"],
        "unsupported-property-type",
    );
    array_commands(session, id, component);
    component_commands(session, id, component);
    session.done(&["entity-delete", id], "deleted");
    session.done(&["save-all"], "observed_editors_saved");
}

fn component_commands(session: &Session, id: &str, inherited: &str) {
    let list = ["component-list", id];
    let initial = session.done(&list, "listed");
    assert_eq!(
        initial,
        json!({"state":"listed", "id":id, "components":[inherited]})
    );
    session.refused(&["component-add", id, ""], "invalid-request");
    session.refused(&["component-remove", id, ""], "invalid-request");
    session.refused(
        &["component-add", id, fixtures::PREFAB_BASE_REL],
        "invalid-request",
    );
    let unknown = session.cli(&["component-add", id, "DTF_MissingComponent"]);
    assert_eq!((unknown.code, unknown.state()), (Some(1), "unresolved"));
    assert!(
        unknown.result["reason"]
            .as_str()
            .expect("native failure")
            .contains("mutation-failed")
    );
    assert_eq!(session.done(&list, "listed"), initial);

    let add = ["component-add", id, "RplComponent"];
    let remove = ["component-remove", id, "RplComponent"];
    assert_eq!(session.done(&remove, "already")["entity"], initial);
    let added = session.done(&add, "added");
    assert_eq!(added["entity"], session.done(&list, "listed"));
    let file = session.project("Worlds/DTF_SaveTarget_default.layer");
    session.done(&["save-all"], "observed_editors_saved");
    assert_eq!(
        fs::read_to_string(&file)
            .expect("saved add")
            .matches("RplComponent")
            .count(),
        1
    );
    assert_eq!(session.done(&remove, "removed")["entity"], initial);
    session.done(&["save-all"], "observed_editors_saved");
    assert!(
        !fs::read_to_string(&file)
            .expect("saved remove")
            .contains("RplComponent")
    );

    let add_mesh = ["component-add", id, "MeshObject"];
    session.done(&add_mesh, "added");
    let pair = session.done(&add_mesh, "added");
    session.refused(
        &["component-remove", id, "MeshObject"],
        "ambiguous-component",
    );
    assert_eq!(session.done(&list, "listed"), pair["entity"]);
    session.done(&["save-all"], "observed_editors_saved");
    assert_eq!(
        fs::read_to_string(file)
            .expect("saved duplicates")
            .matches("MeshObject")
            .count(),
        2
    );
}

fn array_commands(session: &Session, id: &str, component: &str) {
    let key = "m_aItems";
    let base = "DTF_FixtureItem";
    let alternate = "DTF_AlternateItem";
    assert_eq!(
        session.done(&["entity-property-get", id, "Flags"], "found")["property"],
        json!({"name": "Flags", "type": "other", "value": null, "origin": "default"})
    );
    let list = |key: &str| {
        session.done(
            &["entity-array-items", id, key, "--path", component],
            "listed",
        )
    };
    let original = list(key);
    assert_eq!(original["total"], 257);
    let visible = original["items"].as_array().expect("first page of items");
    assert_eq!(visible.len(), 256);
    assert_eq!(
        visible.last(),
        Some(&json!({"index": 255, "class_name": base}))
    );
    session.refused(
        &["entity-array-items", id, "missing", "--path", component],
        "property-not-found",
    );
    session.refused(
        &["entity-array-items", "DTF_Properties", key],
        "entity-not-found",
    );
    session.refused(&["entity-array-items", id, ""], "invalid-request");
    session.refused(
        &["entity-array-items", id, key, "--path", "components[999]"],
        "property-not-found",
    );
    session.refused(
        &["entity-array-items", id, key, "--path", "MissingComponent"],
        "component-not-found",
    );
    let refuse =
        |args: &[&str], code| session.refused(&[args, &["--path", component]].concat(), code);
    refuse(&["entity-array-add", id, key, ""], "invalid-request");
    refuse(
        &["entity-array-add", id, "m_sLabel", base],
        "property-not-found",
    );
    refuse(
        &["entity-array-add", id, key, base, "--index", "4294967295"],
        "invalid-request",
    );
    refuse(
        &["entity-array-remove", id, "m_sLabel", "0"],
        "property-not-found",
    );
    refuse(&["entity-array-remove", id, key, "257"], "invalid-request");
    refuse(&["entity-array-remove", id, key, "0"], "inherited-array");
    session.refused(
        &[
            "entity-array-remove",
            id,
            key,
            "0",
            "--path",
            "components[0]",
        ],
        "unsupported-path",
    );
    refuse(
        &["entity-object-class-set", id, "m_Nested", ""],
        "invalid-request",
    );
    refuse(
        &["entity-object-class-set", id, "m_sLabel", base],
        "property-not-found",
    );
    refuse(
        &["entity-object-class-set", id, key, base, "--index", "257"],
        "invalid-request",
    );
    let run = |args: &[&str], state| session.done(&[args, &["--path", component]].concat(), state);
    assert_eq!(
        run(&["entity-array-add", id, key, alternate], "added")["index"],
        257
    );
    let insert = [
        "entity-array-add",
        id,
        key,
        base,
        "--index",
        "257",
        "--path",
        "components[0]",
    ];
    assert_eq!(session.done(&insert, "added")["total"], 259);
    assert_eq!(list(key)["items"], original["items"]);
    run(
        &[
            "entity-object-class-set",
            id,
            key,
            alternate,
            "--index",
            "258",
        ],
        "already",
    );
    let object = [
        "entity-object-class-set",
        id,
        "m_Nested",
        "DTF_AlternateNested",
    ];
    run(&object, "class_set");
    run(&object, "already");
    assert_eq!(
        run(&["entity-property-get", id, "m_Nested"], "found")["property"]["value"],
        "DTF_AlternateNested"
    );
    let indexed = [
        "entity-object-class-set",
        id,
        key,
        alternate,
        "--index",
        "257",
    ];
    run(&indexed, "class_set");
    run(&indexed, "already");
    session.done(
        &[
            "entity-property-set",
            id,
            "m_sItemName",
            "InsertedMember",
            "--path",
            "DTF_PropertyFixtureComponent.m_aItems[257]",
        ],
        "set",
    );
    session.done(&["save-all"], "observed_editors_saved");
    let file = session.project("Worlds/DTF_SaveTarget_default.layer");
    let saved = fs::read_to_string(&file).expect("saved object and array classes");
    assert!(
        saved.contains("DTF_AlternateNested")
            && saved.matches("DTF_AlternateItem").count() == 2
            && saved.contains("InsertedMember"),
        "{saved}"
    );
    assert_eq!(
        run(&["entity-array-remove", id, key, "257"], "removed")["class_name"],
        alternate
    );
    assert_eq!(list(key)["total"], 258);
    run(&indexed, "already");
    session.done(&["save-all"], "observed_editors_saved");
    let removed = fs::read_to_string(file).expect("saved array removal");
    assert_eq!(removed.matches("DTF_AlternateItem").count(), 1, "{removed}");
    assert!(!removed.contains("InsertedMember"), "{removed}");
}

async fn layer_commands(session: &Session) {
    let client = session.workbench.client();
    let active = session.done(&["layer-active"], "found");
    let peer = session.done(&["entity-list", "--query", "DTF_ParentMarker"], "listed");
    let row = &peer["entities"][0];
    let entity = session.done(
        &[
            "entity-get",
            row["id"].as_str().expect("parent World entity"),
        ],
        "found",
    );
    assert_eq!(row["sub_scene"], entity["sub_scene"]);
    assert_eq!(row["layer_id"], entity["layer_id"]);
    assert_ne!(entity["sub_scene"], active["sub_scene"]);
    assert_eq!(entity["layer_id"], active["layer_id"]);
    let id = active["layer_id"]
        .as_u64()
        .expect("active layer id")
        .to_string();
    let current = session.done(&["layer-info", &id], "found");
    assert_eq!(current["sub_scene"], active["sub_scene"]);
    assert_eq!(current["active"], true);
    assert_eq!(current["locked"], false);
    assert_eq!(current["locked_hierarchy"], false);
    assert_eq!(current["entity_count"], 1);

    client
        .fixture_call("DTF_LayerFixture", json!({}), None)
        .await
        .expect("prepare the locked layer hierarchy");
    let listed = session.done(&["layer-list"], "listed");
    let rows = listed["layers"].as_array().expect("layer rows");
    assert_eq!(rows.len(), 6);
    let scene = entity["sub_scene"].to_string();
    let parent = rows
        .iter()
        .find(|layer| layer["sub_scene"] == entity["sub_scene"] && layer["path"] == "Group/Inner")
        .expect("fixture parent layer");
    let parent_id = parent["layer_id"].to_string();
    let activate = ["layer-activate", &parent_id, "--sub-scene", &scene];
    let activated = session.done(&activate, "active");
    assert_eq!(
        activated["layer"],
        session.done(&["layer-info", &parent_id, "--sub-scene", &scene], "found")
    );
    let active_parent = session.done(&["layer-active"], "found");
    assert_eq!(active_parent["sub_scene"], parent["sub_scene"]);
    assert_eq!(active_parent["layer_id"], parent["layer_id"]);
    assert_eq!(
        session.done(&activate, "already")["layer"],
        activated["layer"]
    );
    assert_eq!(
        session.done(
            &[
                "layer-activate",
                &id,
                "--sub-scene",
                &active["sub_scene"].to_string()
            ],
            "active"
        )["layer"],
        current
    );
    let lock_parent = ["layer-lock", &parent_id, "--sub-scene", &scene];
    let locked = session.done(&lock_parent, "locked");
    assert_eq!(
        locked["layer"],
        session.done(&["layer-info", &parent_id, "--sub-scene", &scene], "found")
    );
    assert_eq!(
        session.done(&lock_parent, "already")["layer"],
        locked["layer"]
    );
    let mut observed = Vec::new();
    for row in rows {
        let scene = row["sub_scene"].as_u64().expect("sub-scene id").to_string();
        let id = row["layer_id"].as_u64().expect("layer id").to_string();
        let info = session.done(&["layer-info", &id, "--sub-scene", &scene], "found");
        for key in ["sub_scene", "layer_id", "path", "entity_count"] {
            assert_eq!(info[key], row[key]);
        }
        let entities = session.done(
            &["entity-list", "--layer-id", &id, "--sub-scene", &scene],
            "listed",
        );
        assert_eq!(info["entity_count"], entities["total_count"]);
        assert_eq!(info["visible"], true);
        observed.push(info);
    }
    assert!(observed.contains(&current));
    let child = observed
        .iter()
        .find(|info| info["path"] == "Group/Inner/Child")
        .expect("nested layer");
    let child_id = child["layer_id"].to_string();
    let unlock_child = ["layer-unlock", &child_id, "--sub-scene", &scene];
    assert_eq!(session.done(&unlock_child, "already")["layer"], *child);
    let child_lock = session.done(&["layer-lock", &child_id, "--sub-scene", &scene], "locked");
    assert_eq!(child_lock["layer"]["locked"], true);
    assert_eq!(session.done(&unlock_child, "unlocked")["layer"], *child);
    for (path, direct, hierarchy) in [
        ("Group/Inner", true, true),
        ("Group/Inner/Child", false, true),
    ] {
        assert!(
            observed.iter().any(|info| {
                info["path"] == path
                    && info["sub_scene"] == entity["sub_scene"]
                    && info["locked"] == direct
                    && info["locked_hierarchy"] == hierarchy
                    && info["active"] == false
                    && info["entity_count"] == 0
            }),
            "{observed:?}"
        );
    }
    assert!(observed.iter().any(|info| {
        info["path"] == "default"
            && info["sub_scene"] == entity["sub_scene"]
            && info["active"] == false
            && info["entity_count"] == 2
    }));
    session.refused(&["layer-info", "2147483647"], "layer-not-found");
    session.refused(
        &["layer-info", &id, "--sub-scene", "2147483647"],
        "invalid-request",
    );
    session.refused(&["layer-info", "4294967295"], "invalid-request");
    session.refused(
        &["layer-info", &id, "--sub-scene", "4294967295"],
        "invalid-request",
    );
    assert_eq!(session.cli(&["layer-info", "-1"]).code, Some(2));
    assert_eq!(
        session.cli(&["layer-info", &id, "--sub-scene", "-1"]).code,
        Some(2)
    );
    assert_eq!(session.done(&["layer-active"], "found"), active);
    let files = [
        fixtures::SAVE_TARGET_WORLD_REL,
        "Worlds/DTF_SaveTarget_default.layer",
    ];
    let modified = || {
        files.map(|path| {
            fs::metadata(session.project(path))
                .expect("saved World file")
                .modified()
                .expect("write time")
        })
    };
    let before_lock = modified();
    let peer = session.done(&["entity-list", "--query", "DTF_ListPeer"], "listed");
    let peer_id = peer["entities"][0]["id"]
        .as_str()
        .expect("entity in the active layer");
    assert_eq!(session.cli(&["selection-set"]).code, Some(0));
    let active_lock = session.done(&["layer-lock", &id], "locked");
    assert_eq!(
        active_lock["layer"],
        session.done(&["layer-info", &id], "found")
    );
    assert_eq!(active_lock["layer"]["active"], true);
    assert_eq!(active_lock["layer"]["locked"], true);
    assert_eq!(
        session.done(&["selection-set", peer_id], "selected")["selection"]["entities"],
        peer["entities"]
    );
    session.refused(&["entity-rename", peer_id, "DTF_Refused"], "layer-locked");
    assert_eq!(
        session.done(&["entity-get", peer_id], "found")["name"],
        "DTF_ListPeer"
    );
    assert_eq!(
        session.cli(&["editor-status", "world"]).result["documents"][0]["dirty"],
        false
    );
    assert_eq!(
        session.done(&["save-all"], "observed_editors_saved")["saved"],
        json!([])
    );
    assert_eq!(modified(), before_lock);
    assert_eq!(
        session.done(&["layer-unlock", &id], "unlocked")["layer"],
        current
    );
    assert_eq!(
        session.done(&["layer-unlock", &id], "already")["layer"],
        current
    );
    for command in ["layer-lock", "layer-unlock", "layer-activate"] {
        session.refused(&[command, "2147483647"], "layer-not-found");
        session.refused(
            &[command, &id, "--sub-scene", "2147483647"],
            "invalid-request",
        );
        session.refused(&[command, "4294967295"], "invalid-request");
    }
    assert_eq!(
        session.cli(&["editor-status", "world"]).result["documents"][0]["dirty"],
        false
    );
}

/// Whether a `.layer` file under `folder` contains `name`.
fn layer_names(folder: &Path, name: &str) -> bool {
    fs::read_dir(folder).is_ok_and(|entries| {
        entries.flatten().any(|entry| {
            let path = entry.path();
            if path.is_dir() {
                layer_names(&path, name)
            } else {
                path.extension().is_some_and(|ext| ext == "layer")
                    && fs::read_to_string(&path).is_ok_and(|layer| layer.contains(name))
            }
        })
    })
}
