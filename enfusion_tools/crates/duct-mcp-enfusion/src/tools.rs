use std::{
    borrow::Cow,
    path::PathBuf,
    sync::{LazyLock, OnceLock},
    time::Instant,
};

use clap::{Command, CommandFactory, Parser};
use duct_fleet::{SessionId, SessionRegistration};
use duct_ops_enfusion::cli::Cli as OpsCli;
use enfusion_workbench_client::cli::Cli;
use rmcp::{
    ErrorData, RoleServer, ServerHandler,
    model::{
        CallToolRequestParams, CallToolResponse, CallToolResult, Implementation,
        InitializeRequestParams, InitializeResult, JsonObject, ListToolsResult,
        PaginatedRequestParams, ProtocolVersion, ServerCapabilities, ServerConfig, Tool,
    },
    service::RequestContext,
};
use serde_json::{Value, json};

use crate::{
    games::Games,
    operations::Operations,
    platform::EndpointName,
    workbench::{
        CameraCommand, Screenshot, WorkbenchCommand, WorkbenchErr, WorkbenchStart, Workbenches,
    },
};

pub struct Tools {
    session: SessionId,
    client: OnceLock<Client>,
    /// The agent's session as its client reported it.
    reported: OnceLock<String>,
    workbenches: Workbenches,
    games: Games,
    departed: tokio::sync::watch::Receiver<Option<tokio::time::Instant>>,
}

struct Client {
    name: String,
    desktop: String,
}

static COMMANDS: LazyLock<Command> =
    LazyLock::new(|| Operations::build(Cli::command().bin_name("enfusion-workbench.exe")));
static OPS: LazyLock<Command> = LazyLock::new(|| {
    let mut command = OpsCli::command().bin_name("duct-ops.exe");
    let game = command
        .find_subcommand_mut("game")
        .expect("Duct Ops game group");
    for op in game
        .get_subcommands_mut()
        .flat_map(Command::get_subcommands_mut)
    {
        if op
            .get_arguments()
            .any(|arg| arg.get_long() == Some("no-sound"))
        {
            *op = std::mem::take(op).mut_arg("no_sound", |arg| arg.default_value("true"));
        }
    }
    Operations::build(command)
});
static TOOLS: LazyLock<Vec<Tool>> = LazyLock::new(Tools::definitions);
/// The Workbench command offered by the `search` tool instead of `workbench`.
const RESOURCES: &str = "resources";

impl Tools {
    pub const AGENT_META: &str = "duct-tale/agentSession";
    /// Codex names the calling thread in every tool call.
    const THREAD_META: &str = "threadId";

    pub fn new(
        session: SessionId,
        workbenches: Workbenches,
        games: Games,
        departed: tokio::sync::watch::Receiver<Option<tokio::time::Instant>>,
    ) -> Self {
        Self {
            session,
            client: OnceLock::new(),
            reported: OnceLock::new(),
            workbenches,
            games,
            departed,
        }
    }

    pub fn reported_agent(&self) -> Option<&str> {
        self.reported.get().map(String::as_str)
    }

    pub fn agent(value: &str) -> Option<&str> {
        let value = value.trim();
        (!value.is_empty() && value.chars().count() <= 200 && !value.chars().any(char::is_control))
            .then_some(value)
    }

    fn definitions() -> Vec<Tool> {
        let mut workbench = Operations::properties(&COMMANDS);
        let mut resources = workbench
            .remove(RESOURCES)
            .expect("Workbench resources command");
        resources["properties"]["gproj"] = json!({"type":"string","description":"Absolute path to the Workbench project file (.gproj). Open it with the workbench tool first."});
        resources["required"] = json!(["gproj"]);
        let mut resources = Some(resources);
        let startup = json!({
            "world":{"type":"string","description":"World to load: a path inside the project, such as Worlds/Map.ent."},
            "update_addons":{"type":"boolean","default":false,"description":"Update this project's Workshop dependencies in the game client's installation before launch."},
            "addon_version":{"type":"array","items":{"type":"string"},"description":"Exact Workshop revisions for this launch as GUID=VERSION. Mutually exclusive with update_addons."},
            "no_sound":{"type":"boolean","default":WorkbenchStart::DEFAULT_NO_SOUND,"description":"Disable engine audio in this Workbench, including Play. Applies when a new editor starts."}
        });
        let mut open = startup.clone();
        open["agent"] = json!({"type":"string","description":"How another agent can contact you about this Workbench, such as your app and session ID. Ignored when your client reports its session."});
        for (name, property) in [
            (
                "execute_script",
                json!({"type":"object","additionalProperties":false,
                "description":"Execute Enforce statements in Workbench Play and return synchronous output. Requires control.",
                "properties":{"script":{"type":"string","description":"Statements in a void function. Use Print or PrintFormat for results."}},
                "required":["script"]}),
            ),
            (
                "gproj",
                json!({"type":"string","description":"Absolute path to the Workbench project file (.gproj)."}),
            ),
            (
                "open",
                json!({"type":"object","additionalProperties":false,
                "description":"Open or reuse this project's private Workbench, or take over from a departed holder. The World loads only when a new Workbench starts.",
                "properties":open}),
            ),
            (
                "show",
                json!({"type":"object","additionalProperties":false,
                "description":"Open the project's Workbench on the user's desktop and leave it to the user. Save and close the caller's private Workbench for this project first.",
                "properties":startup}),
            ),
        ] {
            assert!(
                workbench.insert(name.into(), property).is_none(),
                "reserved Workbench key {name}"
            );
        }
        let mut tools: Vec<_> = OPS
            .get_subcommands()
            .map(|group| {
                let mut properties = Operations::properties(group);
                if group.get_name() == "search" {
                    let resources = resources.take().expect("one search group");
                    assert!(
                        properties.insert(RESOURCES.into(), resources).is_none(),
                        "reserved search key {RESOURCES}"
                    );
                }
                Self::tool(
                    group.get_name().to_owned(),
                    group
                        .get_about()
                        .expect("each Duct Ops group has CLI help")
                        .to_string(),
                    properties,
                    &[],
                )
            })
            .collect();
        assert!(resources.is_none(), "Duct Ops search group");
        let status = tools
            .iter()
            .position(|tool| tool.name == "status")
            .expect("Duct Ops status group");
        tools.swap(0, status);
        tools.insert(
            1,
            Self::tool(
                "workbench".into(),
                "Open and operate a project's Workbench. Name exactly one operation.".into(),
                workbench,
                &["gproj"],
            ),
        );
        let point = json!({"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3});
        let look_at = json!({
            "type":"object","additionalProperties":false,"required":["target"],
            "description":"Aim at target in world meters [x,y,z], Y up. Omitted position and vertical FOV keep the current values. Requires edit mode.",
            "properties":{"target":point,"position":point,"vertical_fov_deg":{"type":"number","minimum":1,"maximum":179}}
        });
        let capture = json!({
            "type":"object", "additionalProperties":false,
            "description":"Save the viewport PNG and return its path, camera state and inline image. Large images get a smaller inline preview. A supplied look_at frames one shot and restores the editor camera.",
            "properties":{
                "look_at":look_at,
                "hide_visualizers":{
                    "type":"boolean","default":false,
                    "description":"Hide World Editor visualizers (G) for one shot. Requires control. Independent of world_grid and ignored in Play."
                },
                "world_grid":{
                    "type":"boolean","default":false,
                    "description":"Overlay a terrain and water grid, compass and center reticle. Match numbered labels to world_grid.intersections for [x,y,z] positions in meters."
                },
                "megapixels":{
                    "type":"number", "minimum":0.000001, "maximum":Screenshot::MAX_MP, "default":Screenshot::DEFAULT_MP,
                    "description":"Maximum output megapixels. Smaller viewports keep their native resolution."
                }
            }
        });
        tools.push(Self::tool(
            "camera".into(),
            "Inspect, place or capture the Workbench camera. Name exactly one operation.".into(),
            JsonObject::from_iter([
                ("gproj".into(), json!({"type":"string","description":"Absolute .gproj path of an open Workbench."})),
                ("get".into(), json!({"type":"object","properties":{},"additionalProperties":false,"description":"Read camera position, forward, up and vertical FOV."})),
                ("look_at".into(), look_at),
                ("capture".into(), capture),
            ]),
            &["gproj"],
        ));
        tools
    }

    fn tool(name: String, description: String, properties: JsonObject, required: &[&str]) -> Tool {
        let schema = JsonObject::from_iter([
            ("type".into(), json!("object")),
            ("properties".into(), properties.into()),
            ("required".into(), json!(required)),
            ("additionalProperties".into(), false.into()),
        ]);
        Tool::new(name, description, schema)
    }

    fn project(gproj: Option<Value>) -> Result<PathBuf, ErrorData> {
        if let Some(Value::String(value)) = gproj {
            let path = PathBuf::from(&value);
            if path.is_absolute()
                && !value.chars().any(char::is_control)
                && path
                    .extension()
                    .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj"))
            {
                return Ok(path);
            }
        }
        Err(ErrorData::invalid_params(
            "gproj must be an absolute .gproj path without control characters",
            None,
        ))
    }

    async fn workbench(
        &self,
        key: &str,
        gproj: Option<Value>,
        args: Value,
        thread: Option<&str>,
    ) -> Result<CallToolResult, ErrorData> {
        let fields = || match args {
            Value::Object(fields) => Ok(fields),
            _ => Err(ErrorData::invalid_params(
                format!("{key} arguments must be an object"),
                None,
            )),
        };
        match key {
            "execute_script" => {
                let mut args = fields()?;
                let script = Self::string(&mut args, "script")?
                    .filter(|_| args.is_empty())
                    .ok_or_else(|| {
                        ErrorData::invalid_params("Expected only a script string", None)
                    })?
                    .parse()
                    .map_err(|e: &str| ErrorData::invalid_params(e, None))?;
                Ok(self
                    .workbenches
                    .managed_command(
                        &self.session,
                        Self::project(gproj)?,
                        key,
                        WorkbenchCommand::ExecuteScript(script),
                    )
                    .await)
            }
            "open" | "show" => {
                let mut args = fields()?;
                let project = Self::project(gproj)?;
                let world = Self::string(&mut args, "world")?;
                let no_sound = match args.remove("no_sound") {
                    Some(Value::Bool(value)) => value,
                    None => WorkbenchStart::DEFAULT_NO_SOUND,
                    Some(_) => {
                        return Err(ErrorData::invalid_params(
                            "no_sound must be a boolean",
                            None,
                        ));
                    }
                };
                let update = args
                    .remove("update_addons")
                    .map(serde_json::from_value::<bool>)
                    .transpose()
                    .map_err(|e| ErrorData::invalid_params(e.to_string(), None))?
                    .unwrap_or_default();
                let versions = args
                    .remove("addon_version")
                    .map(serde_json::from_value::<Vec<String>>)
                    .transpose()
                    .map_err(|e| ErrorData::invalid_params(e.to_string(), None))?
                    .unwrap_or_default();
                let addons = enfusion_logistics::Acquire::from_options(update, &versions)
                    .map_err(|e| ErrorData::invalid_params(e, None))?;
                let options = WorkbenchStart {
                    world,
                    no_sound,
                    addons,
                };
                let agent = match key {
                    "open" => Self::string(&mut args, "agent")?,
                    _ => None,
                };
                if let Some(arg) = args.keys().next() {
                    return Err(ErrorData::invalid_params(
                        format!("Unknown {key} argument '{arg}'"),
                        None,
                    ));
                }
                let client = self
                    .client
                    .get()
                    .ok_or_else(|| ErrorData::internal_error("Session not initialized", None))?;
                let result = if key == "show" {
                    self.workbenches
                        .show(&self.session, project, options, &client.desktop)
                        .await
                } else {
                    self.describe(client, thread, agent.as_deref())?;
                    self.workbenches.open(&self.session, project, options).await
                };
                Ok(result.unwrap_or_else(WorkbenchErr::report))
            }
            _ => {
                let command = Operations::command(&COMMANDS, key)
                    .filter(|command| command.get_name() != RESOURCES)
                    .ok_or_else(|| {
                        ErrorData::invalid_params(
                            format!("Unknown workbench operation '{key}'"),
                            None,
                        )
                    })?;
                let project = Self::project(gproj)?;
                let argv = Operations::argv(command, fields()?)?;
                self.workbenches
                    .command(&self.session, project, command, argv)
                    .await
            }
        }
    }

    async fn resources(&self, args: Value) -> Result<CallToolResult, ErrorData> {
        let Value::Object(mut fields) = args else {
            return Err(ErrorData::invalid_params(
                "resources arguments must be an object",
                None,
            ));
        };
        let project = Self::project(fields.remove("gproj"))?;
        let command =
            Operations::command(&COMMANDS, RESOURCES).expect("Workbench resources command");
        let argv = Operations::argv(command, fields)?;
        self.workbenches
            .command(&self.session, project, command, argv)
            .await
    }

    fn string(args: &mut JsonObject, name: &str) -> Result<Option<String>, ErrorData> {
        match args.remove(name) {
            Some(Value::String(value)) => Ok(Some(value)),
            None => Ok(None),
            Some(_) => Err(ErrorData::invalid_params(
                format!("{name} must be a string"),
                None,
            )),
        }
    }

    // A session its client reported keeps that description. Others take the agent's own words.
    fn describe(
        &self,
        client: &Client,
        thread: Option<&str>,
        declared: Option<&str>,
    ) -> Result<(), ErrorData> {
        let declared = declared
            .map(|agent| {
                Self::agent(agent).ok_or_else(|| {
                    ErrorData::invalid_params("agent must be 1 to 200 characters on one line", None)
                })
            })
            .transpose()?;
        let agent = if let Some(thread) = thread.and_then(Self::agent)
            && self.reported.set(thread.to_owned()).is_ok()
        {
            thread
        } else if let Some(agent) = declared
            && self.reported.get().is_none()
        {
            agent
        } else {
            return Ok(());
        };
        self.workbenches
            .fleet
            .describe_session(&self.session, format!("{} {agent}", client.name))
            .map_err(|e| ErrorData::internal_error(e.to_string(), None))?;
        tracing::info!(session = %self.session, agent, "session described");
        Ok(())
    }

    async fn ops(
        &self,
        mut argv: Vec<String>,
        context: RequestContext<RoleServer>,
    ) -> Result<CallToolResult, ErrorData> {
        argv.insert(0, "duct-ops.exe".into());
        let cli = OpsCli::try_parse_from(&argv)
            .map_err(|error| ErrorData::invalid_params(error.to_string(), None))?;
        let report = if cli.game_action().is_some() {
            self.games
                .call(cli, argv, self.session.clone(), self.departed.clone())
                .await
        } else {
            Games::run_cli(cli, &self.session, move || context.ct.is_cancelled()).await
        }
        .unwrap_or_else(Games::failed);
        Ok(Self::ops_report(report))
    }

    pub fn ops_report(report: Value) -> CallToolResult {
        if OpsCli::failed(&report) {
            CallToolResult::structured_error(report)
        } else {
            CallToolResult::structured(report)
        }
    }
}

impl ServerHandler for Tools {
    fn get_info(&self) -> ServerConfig {
        ServerConfig::new(ServerCapabilities::builder().enable_tools().build())
            .with_server_info(Implementation::new(
                "duct-tale-enfusion-host",
                env!("CARGO_PKG_VERSION"),
            ))
            .with_instructions(
                "Use the tool's documented recovery when it applies. If a call may have changed \
                 state and its outcome is unknown, inspect the state before retrying.\n\n\
                 If a supported operation behaves incorrectly, including reporting success that \
                 conflicts with observed state, preserve the request, expected result, observed \
                 result, and relevant diagnostic. Pause the work that depends on that result. \
                 Use alternate paths only to diagnose the failure.\n\n\
                 When repairing the tooling is in scope, fix the responsible component and verify \
                 the original operation through MCP. Otherwise, show the user a concise GitHub \
                 issue draft and get confirmation before posting. Include a suspected cause only \
                 when the evidence supports it. Continue independent work.",
            )
    }

    // The handshake registers the session and carries the proxy's desktop.
    fn supported_protocol_versions(&self) -> Cow<'static, [ProtocolVersion]> {
        Cow::Borrowed(ProtocolVersion::known_up_to(
            &ProtocolVersion::LATEST_WITH_INITIALIZE,
        ))
    }

    async fn initialize(
        &self,
        request: InitializeRequestParams,
        context: RequestContext<RoleServer>,
    ) -> Result<InitializeResult, ErrorData> {
        let result = self.negotiate_initialize(&request)?;
        let desktop = context
            .meta
            .get(EndpointName::DESKTOP_META)
            .and_then(Value::as_str)
            .filter(|v| {
                v.split_once('\\').is_some_and(|(station, desk)| {
                    !station.is_empty()
                        && !desk.is_empty()
                        && !desk.contains('\\')
                        && !v.contains('\0')
                })
            })
            .ok_or_else(|| ErrorData::invalid_params("Missing or invalid proxy desktop", None))?;
        let agent = context
            .meta
            .get(Self::AGENT_META)
            .map(|value| {
                value
                    .as_str()
                    .and_then(Self::agent)
                    .ok_or_else(|| ErrorData::invalid_params("Invalid agent session", None))
            })
            .transpose()?;
        let name = request.client_info.name.clone();
        let client_info = match agent {
            Some(agent) => format!("{name} {agent}"),
            None => name.clone(),
        };
        self.client
            .set(Client {
                name,
                desktop: desktop.to_owned(),
            })
            .map_err(|_| ErrorData::invalid_request("Session already initialized", None))?;
        if let Some(agent) = agent {
            assert!(
                self.reported.set(agent.to_owned()).is_ok(),
                "initialize precedes every call that can report the agent"
            );
        }
        self.workbenches
            .fleet
            .register_session(SessionRegistration {
                id: self.session.clone(),
                agent_name: None,
                client_info: Some(client_info),
                client_pid: None,
            })
            .map_err(|e| ErrorData::internal_error(e.to_string(), None))?;
        context.peer.set_peer_info(request);
        Ok(result)
    }

    async fn list_tools(
        &self,
        _: Option<PaginatedRequestParams>,
        _: RequestContext<RoleServer>,
    ) -> Result<ListToolsResult, ErrorData> {
        Ok(ListToolsResult::with_all_items(TOOLS.to_vec()))
    }

    async fn call_tool(
        &self,
        request: CallToolRequestParams,
        context: RequestContext<RoleServer>,
    ) -> Result<CallToolResponse, ErrorData> {
        let start = Instant::now();
        let name = request.name;
        let mut args = request.arguments.unwrap_or_default();
        let workbench = name == "workbench";
        let launch_args = ((workbench && args.contains_key("open"))
            || (name == "game" && args.values().any(|role| role.get("start").is_some())))
        .then(|| args.clone());
        let mut path = Vec::new();
        let result = if workbench {
            let gproj = args.remove("gproj");
            let thread = context.meta.get(Self::THREAD_META).and_then(Value::as_str);
            match Operations::one(&name, args) {
                Ok((key, args)) => {
                    let result = self.workbench(&key, gproj, args, thread).await;
                    path.push(key);
                    result
                }
                Err(error) => Err(error),
            }
        } else if name == "camera" {
            let project = Self::project(args.remove("gproj"))?;
            let (op, arguments) = Operations::one(&name, args)?;
            let command = CameraCommand::parse(&op, arguments)?;
            let result = self
                .workbenches
                .managed_command(
                    &self.session,
                    project,
                    &op,
                    WorkbenchCommand::Camera(command),
                )
                .await;
            path.push(op);
            Ok(result)
        } else if name == "search" && args.len() == 1 && args.contains_key(RESOURCES) {
            path.push(RESOURCES.to_owned());
            self.resources(args.remove(RESOURCES).expect("checked key"))
                .await
        } else if let Some(group) = Operations::command(&OPS, &name) {
            match Operations::select(group, args, &mut path) {
                Ok(argv) => self.ops(argv, context).await,
                Err(error) => Err(error),
            }
        } else {
            Err(ErrorData::invalid_params(
                format!("Unknown tool {name}"),
                None,
            ))
        };
        let result = match (result, launch_args) {
            (Ok(report), Some(args)) if report.is_error == Some(true) => {
                Ok(crate::diagnostics::WorkshopAdvice::startup(report, &name, args, &path).await)
            }
            (result, _) => result,
        };
        let operation = (!path.is_empty()).then(|| path.join("."));
        let state = match &result {
            Ok(report) => report.structured_content.as_ref().and_then(|v| {
                v["state"]
                    .as_str()
                    .or_else(|| v["result"]["state"].as_str())
            }),
            Err(_) => Some("error"),
        };
        let editor = match &result {
            Ok(report) if workbench => report.structured_content.as_ref(),
            _ => None,
        };
        tracing::info!(
            tool = name.as_ref(),
            operation,
            session = workbench.then_some(self.session.as_str()),
            pid = editor.and_then(|v| v["pid"].as_u64()),
            code = editor.and_then(|v| v["code"].as_str()),
            duration_ms = start.elapsed().as_secs_f64() * 1000.0,
            state,
            "tool call"
        );
        result.map(Into::into)
    }
}
