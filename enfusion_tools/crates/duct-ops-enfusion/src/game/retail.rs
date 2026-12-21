use std::{
    fs::{self, File},
    io::{self, BufRead},
    num::NonZeroU32,
    os::windows::fs::MetadataExt,
    path::Path,
    process::{Child, Command, Stdio},
    thread,
    time::{Duration, Instant},
};

use enfusion_logistics::{
    ClientWorkshop, Installation, LaunchOrigin, ModId,
    launch::{
        LaunchId,
        arguments::display::MaxFps,
        runtime::{
            host,
            log::{self, LogSignal},
            process::{RETAIL_CLIENT, RETAIL_LAUNCHER},
        },
    },
};
use serde::Serialize;

use super::{ServerAddress, Stopped, stop::Outcome};
use crate::{Refusal, report::path_text, state};

#[derive(Serialize)]
#[serde(tag = "state", rename = "joining")]
pub struct Retail {
    address: ServerAddress,
    pid: NonZeroU32,
    launch_id: String,
    profile: String,
    waited_ms: u128,
}

impl Retail {
    const POLL: Duration = Duration::from_millis(500);

    pub fn start(
        address: ServerAddress,
        max_fps: Option<MaxFps>,
        origin: &LaunchOrigin,
    ) -> Result<Self, Refusal> {
        if !address.0.is_ipv4() {
            return Err(Refusal::Retail("Direct Join expects IPv4:port".into()));
        }
        let install = Installation::resolve()?.game()?;
        let workshop =
            ClientWorkshop::discover().map_err(|err| Refusal::Retail(err.to_string()))?;
        let profile = state::directory()
            .map_err(Refusal::GameDirectory)?
            .join("profiles")
            .join("retail");
        let profile = path_text(&profile)?;
        let menu = Path::new(&profile).join("menu");
        let addons = path_text(&menu)?;
        let download = path_text(workshop.download_directory())?;
        let launch_id = LaunchId::generate();
        let launch = || -> io::Result<Child> {
            fs::create_dir_all(&menu)?;
            let lock = File::create(menu.join("launch.lock"))?;
            lock.try_lock().map_err(io::Error::other)?;
            if host::live_processes()?
                .iter()
                .any(|p| p.is_game_client() || p.image.eq_ignore_ascii_case(RETAIL_CLIENT))
            {
                return Err(io::Error::other("a Reforger client is already running"));
            }
            let helper = ModId::new(0xD0C7_46A3_01A2_8107);
            super::Script::install_helper(&menu, "DuctJoin", helper, include_str!("DuctJoin.c"))?;
            Command::new(install.install_dir().join(RETAIL_LAUNCHER))
                .current_dir(install.install_dir())
                .args([
                    "-addonsDir",
                    &addons,
                    "-addons",
                    &helper.to_string(),
                    "-createDB",
                    "-profile",
                    &profile,
                    "-addonDownloadDir",
                    &download,
                    "-noSplash",
                    "-forceUpdate",
                    "-ductJoin",
                    &address.to_string(),
                ])
                .args(
                    max_fps
                        .iter()
                        .flat_map(|fps| ["-maxFPS".to_owned(), fps.0.to_string()]),
                )
                .arg(launch_id.argument())
                .arg(origin.argument())
                .stdin(Stdio::null())
                .stdout(Stdio::null())
                .stderr(Stdio::null())
                .spawn()
        };
        let mut launcher = launch().map_err(|err| Refusal::Retail(err.to_string()))?;
        let started = Instant::now();
        let pid = Self::wait(&mut launcher, &launch_id, Path::new(&profile), started)
            .map_err(|err| Refusal::Retail(err.to_string()))?;
        Ok(Self {
            address,
            pid,
            launch_id: launch_id.token().to_owned(),
            profile,
            waited_ms: started.elapsed().as_millis(),
        })
    }

    fn wait(
        launcher: &mut Child,
        id: &LaunchId,
        profile: &Path,
        started: Instant,
    ) -> io::Result<NonZeroU32> {
        let launcher_pid = NonZeroU32::new(launcher.id())
            .ok_or_else(|| io::Error::other("missing launcher PID"))?;
        let mut log = None;
        let mut line = Vec::new();
        let result = (|| loop {
            if let Some(status) = launcher.try_wait()? {
                return Err(io::Error::other(format!(
                    "retail launcher exited before joining ({status})"
                )));
            }
            if log.is_none() {
                log = id.startup_log(profile)?;
            }
            if let Some((path, reader)) = &mut log
                && Self::join_started(reader, &mut line)?
            {
                return Self::client(launcher_pid, path)?
                    .map(|(pid, _)| pid)
                    .ok_or_else(|| io::Error::other("retail client exited during join"));
            }
            if started.elapsed() >= Duration::from_secs(180) {
                return Err(io::Error::new(
                    io::ErrorKind::TimedOut,
                    "timed out waiting for retail sign-in or server lookup",
                ));
            }
            thread::sleep(Self::POLL);
        })();
        if let Err(err) = &result
            && launcher.try_wait()?.is_none()
            && let Err(cleanup) =
                Self::close(launcher_pid, log.as_ref().map(|(path, _)| path.as_path()))
        {
            return Err(io::Error::other(format!(
                "{err}. Could not close client: {cleanup}"
            )));
        }
        result
    }

    fn join_started(reader: &mut impl BufRead, line: &mut Vec<u8>) -> io::Result<bool> {
        while reader.read_until(b'\n', line)? != 0 && line.ends_with(b"\n") {
            let text = String::from_utf8_lossy(line);
            let text = text.trim_end();
            if text.ends_with(": DuctJoin joining") {
                return Ok(true);
            }
            if let Some((_, reason)) = text.split_once(": DuctJoin failed: ") {
                return Err(io::Error::other(reason.to_owned()));
            }
            if log::triage(text).iter().any(|f| {
                matches!(
                    f.signal,
                    LogSignal::Crashed
                        | LogSignal::GameInitFailed
                        | LogSignal::JoinConnectFailed
                        | LogSignal::ScriptModuleCompileFailure
                        | LogSignal::GameAddonMissing
                        | LogSignal::GameWorldNotFound
                )
            }) {
                return Err(io::Error::other(crate::logs::redact(text)));
            }
            line.clear();
        }
        Ok(false)
    }

    // The retail launcher carries the launch ID. Only the game created
    // between that launcher and its matching console log can own the window.
    fn client(
        launcher: NonZeroU32,
        log: &Path,
    ) -> io::Result<Option<(NonZeroU32, host::ProcessExitWatch)>> {
        let start = host::process_creation_time(launcher)
            .ok_or_else(|| io::Error::other("retail launcher is gone"))?;
        let end = fs::metadata(log)?.creation_time();
        let mut games = host::live_processes()?
            .into_iter()
            .filter(|p| p.image.eq_ignore_ascii_case(RETAIL_CLIENT));
        let Some(game) = games.next() else {
            return Ok(None);
        };
        let pid = game.pid;
        let created = host::process_creation_time(pid)
            .filter(|time| (start..=end).contains(time) && games.next().is_none())
            .ok_or_else(|| {
                io::Error::other("cannot identify a unique retail client for this launch")
            })?;
        Ok(Some((pid, host::ProcessExitWatch::attach(pid, created)?)))
    }

    pub fn close(launcher: NonZeroU32, log: Option<&Path>) -> io::Result<Stopped> {
        let log = log.ok_or_else(|| io::Error::other("no matching retail log"))?;
        let Some((pid, client)) = Self::client(launcher, log)? else {
            return Ok(Stopped::AlreadyStopped {
                pid: None,
                crash_log: None,
            });
        };
        let start = Instant::now();
        let mut posted = false;
        while client.exit_code()?.is_none() {
            // The client can defer window messages until world loading finishes.
            if start.elapsed() >= Duration::from_secs(60) {
                return Err(io::Error::other(
                    "retail client did not exit after a window close request",
                ));
            }
            posted = posted || client.request_close();
            thread::sleep(Self::POLL);
        }
        let waited_ms = start.elapsed().as_millis();
        let outcome = if posted {
            Outcome::ClosedGracefully { waited_ms }
        } else {
            Outcome::EndedConcurrently { waited_ms }
        };
        Ok(Stopped::Stopped { pid, outcome })
    }
}
