//! Enforce statements run on the game update thread of a managed launch.

use std::{
    fs::{self, File},
    io::{self, BufRead, BufReader, Read, Seek, SeekFrom, Write},
    path::Path,
    str::FromStr,
    thread,
    time::{Duration, Instant},
};

use enfusion_logistics::{LaunchOrigin, ModId, launch::LaunchId};
use serde::Serialize;

use crate::{Refusal, addons::AbsolutePath, logs::redact};

#[derive(Clone)]
pub struct Script(String);

#[derive(Serialize)]
pub struct Execution {
    #[serde(flatten)]
    state: State,
    output: String,
}

#[derive(Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
enum State {
    Executed,
    CompileError,
    RuntimeError,
    Unresolved { message: String },
}

impl FromStr for Script {
    type Err = &'static str;

    fn from_str(text: &str) -> Result<Self, Self::Err> {
        if text.trim().is_empty() || text.contains('\0') || text.len() > Self::LIMIT {
            return Err("expected nonblank Enforce statements up to 64 KiB without NULs");
        }
        Ok(Self(text.to_owned()))
    }
}

impl Script {
    pub const HELPER: ModId = ModId::new(0xD0C7_5C71_9700_0001);
    const LIMIT: usize = 64 * 1024;

    pub fn install(profile: &Path) -> io::Result<()> {
        Self::install_helper(
            &profile.join("addons"),
            "DuctScriptConsole",
            Self::HELPER,
            include_str!("DuctScriptConsole.c"),
        )
    }

    pub(super) fn install_helper(
        dir: &Path,
        name: &str,
        id: ModId,
        script: &str,
    ) -> io::Result<()> {
        let root = dir.join(name);
        fs::create_dir_all(root.join("Scripts/Game"))?;
        let project = format!(
            r#"GameProject {{
 ID {name}
 GUID "{id}"
 Dependencies {{ "58D0FB3206B6F859" }}
 Configurations {{
  GameProjectConfig PC {{}}
  GameProjectConfig HEADLESS {{}}
 }}
}}
"#,
        );
        let filename = format!("Scripts/Game/{name}.c");
        for (name, source) in [("addon.gproj", project.as_str()), (&filename, script)] {
            let path = root.join(name);
            if fs::read_to_string(&path).as_deref().ok() != Some(source) {
                fs::write(path, source)?;
            }
        }
        Ok(())
    }

    pub fn run(
        &self,
        role: super::GameRole,
        id: &LaunchId,
        profile: &AbsolutePath,
        origin: &LaunchOrigin,
    ) -> Result<Execution, Refusal> {
        super::stop::with_game(
            role,
            id,
            profile,
            |_, _| Err(Refusal::ScriptTarget),
            |process, log| {
                let evidence = process.evidence.as_ref().ok_or(Refusal::ScriptTarget)?;
                if evidence.markers.origin.as_ref() != Some(origin) {
                    return Err(Refusal::ScriptTarget);
                }
                let helper = Self::HELPER.to_string();
                if !evidence
                    .redacted_arguments()
                    .array_windows()
                    .any(|[flag, list]| flag == "-addons" && list.split(',').any(|id| id == helper))
                {
                    return Err(Refusal::ScriptDisabled);
                }
                self.execute(id, log.ok_or(Refusal::ScriptTarget)?)
            },
        )
    }

    pub fn execute(&self, launch: &LaunchId, console: &Path) -> Result<Execution, Refusal> {
        let mut log =
            File::open(console.with_file_name("script.log")).map_err(Refusal::ScriptDispatch)?;
        log.seek(SeekFrom::End(0))
            .map_err(Refusal::ScriptDispatch)?;
        let request = console.with_file_name(format!("duct-script-{}.txt", launch.token()));
        let staging = request.with_extension("pending");
        let nonce = LaunchId::generate();
        // Hold the staging name through the reply so another CLI cannot race cleanup.
        let mut file = File::create_new(&staging).map_err(Refusal::ScriptDispatch)?;
        let publish = write!(file, "{}{}", nonce.token(), self.0)
            .and_then(|()| fs::hard_link(&staging, &request));
        drop(file);
        let result = publish.map_err(Refusal::ScriptDispatch).map(|()| {
            let mut output = String::new();
            let state = Self::receive(log, nonce.token(), &mut output).unwrap_or_else(|error| {
                let _ = fs::remove_file(&request);
                State::Unresolved {
                    message: format!(
                        "Script outcome unknown. Check the running game before retrying. {error}"
                    ),
                }
            });
            if output.len() > Self::LIMIT {
                const NOTE: &str = "\n[output truncated]\n";
                const KEEP: usize = Script::LIMIT - NOTE.len();
                output.truncate(output.floor_char_boundary(KEEP));
                output.push_str(NOTE);
            }
            Execution { state, output }
        });
        let _ = fs::remove_file(staging);
        result
    }

    fn receive(log: File, nonce: &str, output: &mut String) -> io::Result<State> {
        const MAX_LINE: usize = Script::LIMIT + 128; // Include the engine log header.
        let start = Instant::now();
        let tag = format!("DuctScript {nonce} ");
        let mut log = BufReader::new(log);
        let mut line = Vec::new();
        let mut started = false;
        let mut exception = false;
        while start.elapsed() < Duration::from_secs(10) {
            let mut chunk = log.by_ref().take(8192);
            if chunk.read_until(b'\n', &mut line)? == 0 {
                thread::sleep(Duration::from_millis(25));
                continue;
            }
            if !line.ends_with(b"\n") && line.len() < MAX_LINE {
                continue;
            }
            let text = String::from_utf8_lossy(&line);
            let text = text.trim_end_matches(['\r', '\n']);
            // Multiline prints and stack frames have no script log header.
            let (channel, message) = text
                .split_once(": ")
                .filter(|(prefix, _)| {
                    let mut fields = prefix.split_whitespace();
                    fields
                        .next()
                        .is_some_and(|time| time.len() == 12 && time.contains(':'))
                        && fields.next() == Some("SCRIPT")
                })
                .unwrap_or(("", text));
            match message.strip_prefix(&tag) {
                Some("begin") => started = true,
                Some("compile_error") if started => return Ok(State::CompileError),
                Some("executed") if started && !exception => return Ok(State::Executed),
                Some("executed" | "runtime_error") if started => return Ok(State::RuntimeError),
                _ if started => {
                    // The VM can log an exception and still return true from ScriptModule.Call.
                    exception |= channel.ends_with("(E)") && message == "Virtual Machine Exception";
                    if output.len() <= Self::LIMIT {
                        output.push_str(&redact(message));
                        output.push('\n');
                    }
                }
                _ => {}
            }
            line.clear();
        }
        Err(io::Error::new(
            io::ErrorKind::TimedOut,
            "No completion marker within 10 seconds.",
        ))
    }
}
