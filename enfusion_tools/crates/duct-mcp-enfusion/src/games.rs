//! Game launch workers and the lifetime of games started by an MCP session.

use std::{
    collections::HashMap,
    io::{self, BufRead, BufReader, Write},
    num::NonZeroU32,
    sync::{Arc, Mutex as StdMutex},
};

use clap::Parser;
use duct_fleet::SessionId;
use duct_ops_enfusion::{
    cli::{Cli, GameAction},
    game::GameRole,
};
use enfusion_logistics::{
    GameProcessKind, LaunchOrigin,
    launch::{LaunchId, runtime::host},
};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use tokio::{
    io::{AsyncReadExt, AsyncWriteExt},
    net::windows::named_pipe::NamedPipeServer,
    sync::{Mutex, Notify, watch},
    task,
    time::{Instant, sleep_until},
};

use crate::{Host, ORPHAN_GRACE, platform::EndpointName};

#[derive(Clone, Default)]
pub struct Games {
    runs: Arc<StdMutex<HashMap<LaunchId, Arc<Game>>>>,
    // Each admitted game call and each orphan timer holds a receiver until its work is done.
    pub activity: watch::Sender<()>,
}

struct Game {
    role: GameRole,
    client_desktop: Option<String>,
    id: LaunchId,
    pid: NonZeroU32,
    created: Option<u64>,
    profile: String,
    owner: SessionId,
    operation: Mutex<()>,
    stopped: Notify,
    /// Held while an unattended game runs. A crash leaves its reporter
    /// waiting on a dialog nobody can see, so its exit ends that reporter.
    exit: StdMutex<Option<host::ProcessExitWatch>>,
}

impl Game {
    fn started(
        role: GameRole,
        desktop: String,
        owner: SessionId,
        report: &mut Value,
    ) -> io::Result<Self> {
        // The host's own identity check, not part of the tool result.
        let created = report
            .as_object_mut()
            .and_then(|fields| fields.remove("process_creation_time"))
            .and_then(|created| created.as_u64());
        let field = |key: &str| {
            report[key]
                .as_str()
                .ok_or_else(|| io::Error::other(format!("game start omitted {key}")))
        };
        Ok(Self {
            role,
            client_desktop: (role.kind() == GameProcessKind::Client).then_some(desktop),
            owner,
            id: LaunchId::parse(field("launch_id")?).map_err(io::Error::other)?,
            pid: report["pid"]
                .as_u64()
                .and_then(|pid| NonZeroU32::new(u32::try_from(pid).ok()?))
                .ok_or_else(|| io::Error::other("game start omitted pid"))?,
            created,
            profile: field("profile")?.to_owned(),
            operation: Mutex::new(()),
            stopped: Notify::new(),
            exit: StdMutex::new(None),
        })
    }

    fn interactive(&self) -> bool {
        self.client_desktop
            .as_deref()
            .is_some_and(|desktop| desktop.eq_ignore_ascii_case(EndpointName::INTERACTIVE))
    }

    fn watch_exit(&self, activity: &watch::Sender<()>) {
        let Some(created) = self.created.filter(|_| !self.interactive()) else {
            return;
        };
        match host::ProcessExitWatch::attach(self.pid, created) {
            Ok(exit) => *self.exit.lock().expect("game exit watch poisoned") = Some(exit),
            Err(gone) => self.sweep(Err(gone), activity),
        }
    }

    fn reap(&self, activity: &watch::Sender<()>) {
        let exit = {
            let mut held = self.exit.lock().expect("game exit watch poisoned");
            let exit = match held.as_ref().map(host::ProcessExitWatch::exit_code) {
                None | Some(Ok(None)) => return,
                Some(Ok(Some(code))) => Ok(code),
                Some(Err(error)) => Err(error),
            };
            *held = None;
            exit
        };
        self.sweep(exit, activity);
    }

    fn sweep(&self, exit: io::Result<i32>, activity: &watch::Sender<()>) {
        let (role, pid, created, owner) = (self.role, self.pid, self.created, self.owner.clone());
        let active = activity.subscribe();
        task::spawn_blocking(move || {
            let _active = active;
            let reporters = host::sweep_crash_reporters(pid, created);
            tracing::info!(
                role = %role.command().replace('-', "_"), pid = pid.get(), session = %owner,
                exit = ?exit, crash_reporters = ?reporters, "game exited"
            );
        });
    }
}

#[derive(Serialize, Deserialize)]
struct GameRequest {
    session: String,
    argv: Vec<String>,
}

impl GameRequest {
    async fn send(&self, mut pipe: NamedPipeServer) -> io::Result<Value> {
        let mut frame = serde_json::to_vec(self)?;
        frame.push(b'\n');
        pipe.write_all(&frame).await?;
        frame.clear();
        pipe.read_to_end(&mut frame).await?;
        Ok(serde_json::from_slice(&frame)?)
    }

    async fn stop(self, cli: Cli, game: Option<&Game>, session: &SessionId) -> io::Result<Value> {
        // EnumWindows can only deliver WM_CLOSE from the client's desktop.
        let desktop = match game {
            Some(game) => game.client_desktop.as_deref(),
            None if matches!(cli.game_action(), Some(GameAction::Stop(GameRole::Join, _))) => {
                Some(EndpointName::INTERACTIVE)
            }
            None => None,
        };
        if let Some(desktop) = desktop
            && let Ok((pipe, _)) = EndpointName::game_worker(
                &std::env::current_exe()?,
                GameProcessKind::Client,
                Some(desktop),
            )
            .await
        {
            return self.send(pipe).await;
        }
        Games::run_cli(cli, session, || false).await
    }
}

impl Host {
    pub fn game_worker(name: EndpointName) -> io::Result<()> {
        let mut pipe = name.worker_pipe()?;
        let desktop = EndpointName::current_desktop().map_err(|error| error.to_string());
        writeln!(pipe, "{}", serde_json::to_string(&desktop)?)?;
        let desktop = desktop.map_err(io::Error::other)?;
        let mut line = String::new();
        if BufReader::new(&pipe).read_line(&mut line)? == 0 {
            return Ok(());
        }
        let run = || {
            let request: GameRequest = serde_json::from_str(&line)?;
            let cli = Cli::try_parse_from(&request.argv).map_err(io::Error::other)?;
            let interactive = desktop.eq_ignore_ascii_case(EndpointName::INTERACTIVE);
            let valid = match cli.game_action() {
                Some(GameAction::Retail(..)) => interactive,
                Some(GameAction::Start(mode, _)) if mode.interactive() => interactive,
                Some(GameAction::Start(mode, _)) => {
                    mode.role() == GameRole::Dedicated || desktop.starts_with("Service-")
                }
                Some(GameAction::Stop(role, _)) => {
                    desktop.starts_with("Service-") || (interactive && role == GameRole::Join)
                }
                _ => return Err(io::Error::other("expected game start or stop")),
            };
            if !valid {
                return Err(io::Error::other(format!(
                    "client worker reported {desktop}"
                )));
            }
            let origin = LaunchOrigin::mcp(request.session).map_err(io::Error::other)?;
            cli.run(origin, |report| Ok(serde_json::to_writer(&pipe, &report)?))
        };
        if let Err(cause) = run() {
            serde_json::to_writer(&pipe, &Games::failed(cause))?;
        }
        Ok(())
    }
}

impl Games {
    pub fn failed(cause: io::Error) -> Value {
        json!({"state":"refused","code":"ops-command-failed","message":cause.to_string()})
    }

    pub async fn run_cli(
        cli: Cli,
        session: &SessionId,
        cancelled: impl FnOnce() -> bool + Send + 'static,
    ) -> io::Result<Value> {
        let origin = LaunchOrigin::mcp(session.to_string()).expect("host-issued session ID");
        task::spawn_blocking(move || cli.run_with_cancellation(origin, cancelled, Ok))
            .await
            .map_err(io::Error::other)?
    }

    fn runs(&self) -> std::sync::MutexGuard<'_, HashMap<LaunchId, Arc<Game>>> {
        self.runs.lock().expect("game registry poisoned")
    }

    /// End the crash reporters of unattended games that have exited.
    pub fn reap(&self) {
        let games: Vec<Arc<Game>> = self.runs().values().cloned().collect();
        for game in games {
            game.reap(&self.activity);
        }
    }

    pub async fn call(
        &self,
        cli: Cli,
        argv: Vec<String>,
        session: SessionId,
        departed: watch::Receiver<Option<Instant>>,
    ) -> io::Result<Value> {
        let manager = self.clone();
        let active = self.activity.subscribe();
        // Dropping the caller's reply future must not cancel registration or an admitted stop.
        let call = async move {
            let _active = active;
            let request = GameRequest {
                session: session.to_string(),
                argv,
            };
            match cli.game_action().expect("game operation") {
                action @ (GameAction::Start(..) | GameAction::Retail(..)) => {
                    let (role, target) = if let GameAction::Start(mode, _) = action {
                        let target = mode.interactive().then_some(EndpointName::INTERACTIVE);
                        (mode.role(), target)
                    } else {
                        (GameRole::Join, Some(EndpointName::INTERACTIVE))
                    };
                    let kind = role.kind();
                    let (pipe, desktop) =
                        EndpointName::game_worker(&std::env::current_exe()?, kind, target).await?;
                    let mut report = request.send(pipe).await?;
                    if matches!(report["state"].as_str(), Some("started" | "joining")) {
                        let ready = Instant::now();
                        let game = Arc::new(Game::started(role, desktop, session, &mut report)?);
                        tracing::info!(
                            role = %game.role.command().replace('-', "_"), gproj = report["project"]["gproj"].as_str(),
                            pid = report["pid"].as_u64(), session = %game.owner,
                            station = game.client_desktop.as_ref().and_then(|d| d.split('\\').next()),
                            "game started"
                        );
                        let previous = manager.runs().insert(game.id.clone(), game.clone());
                        assert!(previous.is_none(), "a new launch ID must be unique");
                        game.watch_exit(&manager.activity);
                        task::spawn(async move {
                            let _retained = _active;
                            manager.on_departure(game, ready, departed).await;
                        });
                    }
                    Ok(report)
                }
                GameAction::ExecuteScript(role, request) => {
                    let id = &request.target.launch_id;
                    let game = manager.runs().get(id).cloned();
                    let Some(game) = game.filter(|game| game.role == role && game.owner == session)
                    else {
                        return Ok(
                            json!({"state":"refused","code":"game-not-owned","message":"Use a running game started by this MCP session under the selected role."}),
                        );
                    };
                    let _guard = game.operation.lock().await;
                    Self::run_cli(cli, &session, || false).await
                }
                GameAction::Stop(role, stop) => {
                    let id = stop.launch_id.clone();
                    let game = manager.runs().get(&id).cloned();
                    if game.as_ref().is_some_and(|game| game.role != role) {
                        return Ok(
                            json!({"state":"refused","code":"process-role-mismatch","message":"Use the role that started this game."}),
                        );
                    }
                    let _guard = match &game {
                        Some(game) => Some(game.operation.lock().await),
                        None => None,
                    };
                    let report = request.stop(cli, game.as_deref(), &session).await?;
                    if matches!(
                        report["state"].as_str(),
                        Some("stopped" | "already_stopped")
                    ) && let Some(game) = manager.runs().remove(&id)
                    {
                        game.stopped.notify_one();
                        game.reap(&manager.activity);
                    }
                    Ok(report)
                }
            }
        };
        task::spawn(call).await.map_err(io::Error::other)?
    }

    async fn on_departure(
        &self,
        game: Arc<Game>,
        ready: Instant,
        mut departed: watch::Receiver<Option<Instant>>,
    ) {
        let cleanup = async {
            let left = (*departed
                .wait_for(Option::is_some)
                .await
                .expect("session publishes departure"))
            .expect("departure observed");
            if game.interactive() {
                return;
            }
            sleep_until(left.max(ready) + ORPHAN_GRACE).await;
            self.stop_orphan(&game).await;
        };
        tokio::select! {
            _ = game.stopped.notified() => return,
            () = cleanup => {}
        }
        self.runs().remove(&game.id);
        game.reap(&self.activity);
    }

    async fn stop_orphan(&self, game: &Game) {
        let _guard = game.operation.lock().await;
        if !self.runs().contains_key(&game.id) {
            return;
        }
        let request = GameRequest {
            session: game.owner.to_string(),
            argv: vec![
                "duct-ops.exe".into(),
                "game".into(),
                game.role.command().into(),
                "stop".into(),
                "--launch-id".into(),
                game.id.token().into(),
                "--profile".into(),
                game.profile.clone(),
            ],
        };
        let report = match Cli::try_parse_from(&request.argv) {
            Ok(cli) => request.stop(cli, Some(game), &game.owner).await,
            Err(error) => Err(io::Error::other(error)),
        }
        .unwrap_or_else(Self::failed);
        tracing::info!(role = %game.role.command().replace('-', "_"), session = %game.owner, state = report["state"].as_str(), code = report["code"].as_str(), reason = report["message"].as_str(), "game host stop");
    }
}
