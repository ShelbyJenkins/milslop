use super::*;
use clap::{ArgAction, CommandFactory, Parser};
use duct_ops_enfusion::{
    cli::Cli,
    game::{GameRole, Stopped},
    state::ProjectProfile,
};
use enfusion_logistics::{
    GameProcessKind, Installation, LaunchOrigin,
    launch::{EnginePath, LaunchId, find_run, runtime::host},
    testkit::{
        fixtures::{self, ScratchFixture},
        live_serial,
    },
};

struct Inventory;

impl Inventory {
    fn check(list: &Value) -> Result {
        let mut ops = Cli::command().disable_help_subcommand(true);
        ops.build();
        let mut wb = enfusion_workbench_client::cli::Cli::command().disable_help_subcommand(true);
        wb.build();
        println!(
            "Compact tools/list result: {} bytes",
            serde_json::to_vec(list)?.len()
        );
        for tool in list["tools"].as_array().unwrap() {
            let name = tool["name"].as_str().unwrap();
            let mut properties = tool["inputSchema"]["properties"]
                .as_object()
                .unwrap()
                .clone();
            if name == "camera" {
                assert_eq!(
                    properties.keys().collect::<Vec<_>>(),
                    ["capture", "get", "gproj", "look_at"]
                );
                continue;
            }
            let (group, extra) = if name == "workbench" {
                assert!(properties.remove("gproj").is_some());
                for (op, keys) in [
                    ("open", "addon_version agent no_sound update_addons world"),
                    ("show", "addon_version no_sound update_addons world"),
                    ("execute_script", "script"),
                ] {
                    let schema = properties.remove(op).unwrap();
                    assert_eq!(
                        schema["properties"]
                            .as_object()
                            .unwrap()
                            .keys()
                            .collect::<Vec<_>>(),
                        keys.split_whitespace().collect::<Vec<_>>()
                    );
                }
                let search = list["tools"]
                    .as_array()
                    .unwrap()
                    .iter()
                    .find(|tool| tool["name"] == "search")
                    .unwrap();
                let mut resources = search["inputSchema"]["properties"]["resources"].clone();
                assert_eq!(resources["required"], json!(["gproj"]));
                let resources = resources.as_object_mut().unwrap();
                resources.remove("required");
                let args = resources["properties"].as_object_mut().unwrap();
                assert_eq!(args.remove("gproj").unwrap()["type"], "string");
                properties.insert("resources".into(), resources.clone().into());
                // Three host operations, less resources, which the search tool offers.
                (&wb, 2)
            } else {
                let group = ops
                    .find_subcommand(name)
                    .ok_or("tool absent from Duct Ops")?;
                if name == "search" {
                    assert!(properties.remove("resources").is_some());
                }
                assert_eq!(tool["description"], group.get_about().unwrap().to_string());
                (group, usize::from(name == "search"))
            };
            let count = Self::commands(group, &Value::Object(properties)) + extra;
            println!(
                "{name}: {} bytes, {count} operations",
                serde_json::to_vec(tool)?.len()
            );
        }
        Ok(())
    }

    fn commands(group: &clap::Command, properties: &Value) -> usize {
        let commands = properties.as_object().unwrap();
        assert_eq!(commands.len(), group.get_subcommands().count());
        let mut count = 0;
        for cmd in group.get_subcommands() {
            let schema = &commands[&cmd.get_name().replace('-', "_")];
            assert_eq!(schema["description"], cmd.get_about().unwrap().to_string());
            if cmd.has_subcommands() {
                count += Self::commands(cmd, &schema["properties"]);
                continue;
            }
            count += 1;
            let args: Vec<_> = cmd
                .get_arguments()
                .filter(|a| {
                    !matches!(
                        a.get_action(),
                        ArgAction::Help
                            | ArgAction::HelpShort
                            | ArgAction::HelpLong
                            | ArgAction::Version
                    )
                })
                .collect();
            assert_eq!(
                schema["properties"].as_object().map_or(0, |p| p.len()),
                args.len()
            );
            let mut required = Vec::new();
            for arg in args {
                let key = arg
                    .get_long()
                    .unwrap_or(arg.get_id().as_str())
                    .replace('-', "_");
                let property = &schema["properties"][&key];
                assert!(property.is_object(), "{}.{key}", cmd.get_name());
                if arg.is_required_set() {
                    required.push(key.clone());
                }
                assert_eq!(
                    property["description"].as_str().map(str::to_owned),
                    arg.get_help().map(ToString::to_string)
                );
                let scalar = property.get("items").unwrap_or(property);
                if matches!(
                    key.as_str(),
                    "timeout_ms"
                        | "max_sessions"
                        | "max_entries"
                        | "max_lines"
                        | "from_line"
                        | "page"
                ) {
                    assert_eq!(scalar["type"], "integer", "{key}");
                }
                let choices: Vec<_> = arg
                    .get_possible_values()
                    .into_iter()
                    .filter(|v| !v.is_hide_set())
                    .map(|v| v.get_name().to_owned())
                    .collect();
                if arg.get_action().takes_values() && !choices.is_empty() {
                    assert_eq!(scalar["enum"], json!(choices));
                }
                let mut defaults = Vec::new();
                for raw in arg.get_default_values() {
                    let text = raw.to_str().unwrap();
                    let values = arg
                        .get_value_delimiter()
                        .map_or_else(|| vec![text], |d| text.split(d).collect());
                    defaults.extend(values.into_iter().map(|v| {
                        if scalar["type"] == "string" {
                            json!(v)
                        } else {
                            serde_json::from_str(v).unwrap()
                        }
                    }));
                }
                let expected = if key == "no_sound" {
                    assert_eq!(defaults, [json!(false)]);
                    Some(json!(true))
                } else if defaults.is_empty() {
                    None
                } else if property["type"] == "array" {
                    Some(json!(defaults))
                } else {
                    Some(defaults.remove(0))
                };
                assert_eq!(property.get("default"), expected.as_ref(), "{key}");
            }
            assert_eq!(
                schema.get("required"),
                (!required.is_empty()).then(|| json!(required)).as_ref()
            );
        }
        count
    }
}

impl Agent {
    fn check_ops(&mut self, fixture: &ScratchFixture) -> Result {
        let root = fixture.addons_root().join("ops-selection");
        let log = root.join("logs/logs_2026-01-01_00-00-00");
        fs::create_dir_all(&log)?;
        fs::write(log.join("console.log"), "fixture log\n")?;
        let root = EnginePath::plain(&root);
        let project = EnginePath::plain(fixture.gproj());
        let profile = format!("workbench={root}");
        for (tool, args, argv, state) in [
            (
                "addons",
                json!({"installed":{"addon_dir":[root]}}),
                vec!["addons", "installed", "--addon-dir", &root],
                "listed",
            ),
            (
                "addons",
                json!({"for_project":{"gproj":project,"addon_dir":[root]}}),
                vec![
                    "addons",
                    "for-project",
                    "--gproj",
                    &project,
                    "--addon-dir",
                    &root,
                ],
                "resolved",
            ),
            (
                "logs",
                json!({"list":{"max_sessions":5,"profile":[profile]}}),
                vec!["logs", "list", "--max-sessions", "5", "--profile", &profile],
                "listed",
            ),
        ] {
            let mut binary = ops_cli(&argv)?;
            let mut mcp = self.call(tool, args, LIMIT)?;
            assert_eq!(mcp["state"], state, "{mcp}");
            if tool == "logs" {
                assert_eq!(mcp["sessions"][0]["console_log"]["line_count"], 1);
                for report in [&mut binary, &mut mcp] {
                    assert!(
                        report
                            .as_object_mut()
                            .unwrap()
                            .remove("observed_at")
                            .unwrap()
                            .is_string()
                    );
                }
            }
            assert_eq!(mcp, binary);
        }
        let corpus = self.call("search", json!({"prepare":{}}), Duration::from_secs(300))?;
        assert!(
            matches!(corpus["state"].as_str(), Some("built" | "reused")),
            "{corpus}"
        );
        println!("Source corpus: {}", corpus["state"]);
        let refusal = self.call(
            "logs",
            json!({"read":{"profile":[profile],"path":project,"from_line":1,"max_lines":5}}),
            LIMIT,
        )?;
        assert_eq!(refusal["code"], "artifact-not-discovered", "{refusal}");
        let error = self.invalid("logs", json!({"list":{"max_sessions":0}}))?;
        let cli = Cli::try_parse_from(["duct-ops.exe", "logs", "list", "--max-sessions=0"])
            .err()
            .unwrap();
        assert_eq!(error, cli.to_string());
        for invalid in [
            json!({}),
            json!({"dedicated":{}}),
            json!({"dedicated":{"start":{},"stop":{}}}),
            json!({"missing":{}}),
            json!({"dedicated":{"missing":{}}}),
            json!({"dedicated":{},"standalone":{}}),
        ] {
            self.invalid("game", invalid)?;
        }
        Ok(())
    }
}

struct FixtureGame {
    process: Process,
    id: LaunchId,
    profile: PathBuf,
    role: GameRole,
    session: String,
}

impl FixtureGame {
    fn start(agent: &mut Agent, fixture: &ScratchFixture, role: GameRole) -> Result<(Self, Value)> {
        let project = fixture.gproj().canonicalize()?;
        let kind = role.kind();
        let profile = ProjectProfile::Game(role).directory(&project)?;
        assert!(!profile.try_exists()?, "fixture profile must be fresh");
        let args = json!({(role.command()):{"start":{"gproj":EnginePath::plain(&project),"mission":"{ECC61978EDCC2B5A}Missions/23_Campaign.conf","timeout_ms":120000}}});
        let started = agent.call("game", args.clone(), Duration::from_secs(150))?;
        assert_eq!(started["state"], "started", "{started}");
        let id = LaunchId::parse(started["launch_id"].as_str().ok_or("missing launch ID")?)?;
        assert_eq!(started["profile"], EnginePath::plain(&profile));
        let attached = find_run(&id, &profile)?;
        let [row] = attached.live.as_slice() else {
            return Err("expected one live fixture game".into());
        };
        assert_eq!(Some(row.process.pid.get().into()), started["pid"].as_u64());
        assert_eq!(row.process.game_kind(), Some(kind));
        let binaries = Installation::resolve()?;
        let process = match kind {
            GameProcessKind::Client => {
                Process::owned(row.process.pid.get(), binaries.game()?.path())?
            }
            GameProcessKind::DedicatedServer => {
                Process::owned(row.process.pid.get(), binaries.server()?.path())?
            }
        };
        let argv = row.evidence.as_ref().ok_or("missing engine command line")?;
        let Some(LaunchOrigin::Mcp { session_id }) = &argv.markers.origin else {
            return Err("missing MCP launch marker".into());
        };
        let game = Self {
            process,
            id,
            profile,
            role,
            session: session_id.as_str().to_owned(),
        };
        assert_eq!(
            Path::new(
                started["project"]["gproj"]
                    .as_str()
                    .ok_or("missing game project")?
            )
            .canonicalize()?,
            project
        );
        let enfusion_logistics::EffectiveProfile::Explicit(path) = &argv.profile else {
            return Err("fixture game command line has no explicit profile".into());
        };
        assert_eq!(
            Path::new(path).canonicalize()?,
            game.profile.canonicalize()?
        );
        let status = agent.status("host")?;
        assert!(
            status["game"]["processes"]
                .as_array()
                .unwrap()
                .iter()
                .any(|p| p["pid"] == started["pid"] && p["origin"] == "mcp")
        );
        match kind {
            GameProcessKind::Client => {
                assert!(
                    argv.redacted_arguments()
                        .iter()
                        .any(|arg| arg == "-noSound")
                );
                game.process.check_interactive_desktops()?;
            }
            GameProcessKind::DedicatedServer => assert!(
                started["bind_port"]
                    .as_u64()
                    .is_some_and(|port| (1..=65535).contains(&port))
            ),
        }
        println!(
            "{role:?} started, pid {}, marker mcp:{}",
            game.process.pid, game.session
        );
        Ok((game, args))
    }
}

impl Drop for FixtureGame {
    fn drop(&mut self) {
        if !Process::exited(&self.process.handle, Duration::ZERO).unwrap_or(false)
            && let Ok(profile) = EnginePath::plain(&self.profile).parse()
        {
            let _ = Stopped::stop(self.role, &self.id, &profile);
        }
        if Process::exited(&self.process.handle, Duration::ZERO).unwrap_or(false) {
            let _ = fs::remove_dir_all(&self.profile);
        }
    }
}

#[test]
#[ignore = "starts a dedicated server and a muted service-station client on a private MCP endpoint"]
fn game_and_ops() -> Result {
    if !enabled() {
        return Ok(());
    }
    let _serial = live_serial();
    let fixture = ScratchFixture::install_with_companions(
        "mcp-game",
        fixtures::ASSETS_PROJECT_ID,
        &fixtures::ASSETS_DEPENDENCIES,
    )?;
    let (pipe, _log) = pipe("game");
    let mut owner = Agent::proxy(&pipe)?;
    owner.initialize(Instant::now())?;
    Inventory::check(&owner.list()?)?;
    owner.check_ops(&fixture)?;
    let server = Process::host(&pipe)?;
    let mut other = Agent::proxy(&pipe)?;
    other.initialize(Instant::now())?;

    let (dedicated, start) = FixtureGame::start(&mut owner, &fixture, GameRole::Dedicated)?;
    let pids = || -> Result<HashSet<u32>> {
        Ok(host::engine_processes()?
            .into_iter()
            .filter(|row| row.process.game_kind() == Some(GameProcessKind::DedicatedServer))
            .map(|row| row.process.pid.get())
            .collect())
    };
    let before = pids()?;
    let duplicate = other.call("game", start, LIMIT)?;
    assert_eq!(duplicate["code"], "start-failed", "{duplicate}");
    println!("Duplicate dedicated start: {}", duplicate["code"]);
    assert_eq!(before, pids()?);
    let stop = json!({"dedicated":{"stop":{"launch_id":dedicated.id.token(),"profile":EnginePath::plain(&dedicated.profile)}}});
    assert_eq!(
        other.call("game", stop.clone(), Duration::from_secs(20))?["state"],
        "stopped"
    );
    assert!(Process::exited(&dedicated.process.handle, Duration::ZERO)?);
    assert_eq!(other.call("game", stop, LIMIT)?["state"], "already_stopped");
    other.close()?;

    let runtime = tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()?;
    let (probe, station) = runtime.block_on(duct_mcp_enfusion::EndpointName::game_worker(
        Path::new(HOST),
        GameProcessKind::Client,
        None,
    ))?;
    let (station, _) = station.split_once('\\').ok_or("missing desktop")?;
    assert!(station.starts_with("Service-"));
    println!("Harmless game worker reported {station} before client launch");
    drop(probe);
    let (client, _) = FixtureGame::start(&mut owner, &fixture, GameRole::Standalone)?;
    assert_eq!(client.session, dedicated.session);
    let left = Instant::now();
    owner.close()?;
    assert!(!Process::exited(
        &client.process.handle,
        Duration::from_secs(28).saturating_sub(left.elapsed())
    )?);
    assert!(!Process::exited(&server.handle, Duration::ZERO)?);
    let alive = left.elapsed();
    assert!(
        Process::exited(&client.process.handle, Duration::from_secs(18))?,
        "orphan client survived the stop window"
    );
    let exited = left.elapsed();
    assert!(exited >= Duration::from_secs(30));
    assert!(
        Process::exited(&server.handle, LIMIT)?,
        "host survived completed orphan stop"
    );
    println!(
        "Client alive at {alive:?}, exited at {exited:?}, host exited by {:?}",
        left.elapsed()
    );
    let events = Process::log(&pipe)?;
    let starts: Vec<_> = events
        .iter()
        .filter(|e| e["message"] == "game started")
        .collect();
    assert_eq!(starts.len(), 2);
    for (event, game, role) in [
        (starts[0], &dedicated, "dedicated"),
        (starts[1], &client, "standalone"),
    ] {
        assert_eq!(event["role"], role);
        assert_eq!(event["gproj"], EnginePath::plain(fixture.gproj()));
        assert_eq!(event["pid"], game.process.pid);
        assert_eq!(event["session"], game.session);
    }
    assert_eq!(starts[1]["station"], station);
    assert!(
        events
            .iter()
            .any(|e| e["operation"] == "dedicated.start" && e["state"] == "started")
    );
    let stops: Vec<_> = events
        .iter()
        .filter(|e| e["message"] == "game host stop")
        .collect();
    assert_eq!(stops.len(), 1);
    assert_eq!(stops[0]["role"], "standalone");
    assert_eq!(stops[0]["session"], client.session);
    assert_eq!(stops[0]["state"], "stopped");
    assert_eq!(events.last().unwrap()["message"], "host exited");
    Ok(())
}
