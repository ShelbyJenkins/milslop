//! What a launch writes into its own argv, and what can be read back out.
//!
//! These belong beside the launch configurations rather than in a consumer
//! because they are two halves of one agreement: this crate decides how a
//! marker is spelled when a launch is issued, and these types describe the
//! same spelling coming back off a running process. Split across crates,
//! the writer and the reader can drift and nothing catches it.
//!
//! # Attribution, never authority
//!
//! Every value here came out of a process's own command line, which anyone
//! can write. Use it to *label* a run and to find the log it wrote; never to
//! decide whether this program may control that process. Control is decided
//! solely by holding a handle taken at spawn.
//!
//! Their value is that they survive what a handle does not: after a restart
//! the handles are gone, and a process's own argv is the only remaining
//! evidence of what it was asked to do.

use thiserror::Error;

/// How a launch originated, preserved in the process's own argv as
/// `-ductLaunchOrigin`.
///
/// Every launch declares one. A run whose argv carried no origin could
/// still be read back — the marker may be absent on a process this crate
/// did not start — but it can no longer be written by one.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum LaunchOrigin {
    /// Started by an MCP session, carrying that session's id.
    Mcp { session_id: McpSessionId },
    /// Started by a direct library consumer, carrying its custom role.
    Library { role: LibraryLaunchRole },
    /// Started with a bare `cli` marker; the exact binary is unknown.
    Cli,
}

/// A value that cannot be represented in a launch-origin marker.
#[derive(Clone, Copy, Debug, Eq, Error, PartialEq)]
pub enum LaunchOriginErr {
    #[error("an MCP launch origin requires a non-empty session id")]
    EmptyMcpSessionId,
    #[error(
        "an MCP launch origin session id cannot have surrounding whitespace or control characters"
    )]
    InvalidMcpSessionId,
    #[error("a library launch origin requires a non-empty custom role")]
    EmptyLibraryRole,
    #[error(
        "a library launch origin role cannot have surrounding whitespace or control characters"
    )]
    InvalidLibraryRole,
}

/// Validated MCP session identity carried by a launch marker.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct McpSessionId(String);

impl McpSessionId {
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

/// Validated custom role supplied by a direct library consumer.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct LibraryLaunchRole(String);

impl LibraryLaunchRole {
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl LaunchOrigin {
    /// Recover the origin from an already-parsed argument vector.
    ///
    /// `None` when the marker is absent or does not yield exactly one usable
    /// value. Callers must not read that as "unknown origin is fine": the
    /// process may have been started by a shell one-liner that never set it,
    /// and only one unambiguous marker says anything at all.
    #[must_use]
    fn from_args(args: &[String]) -> Option<Self> {
        let values = flag_values(args, "-ductLaunchOrigin");
        let [Some(value)] = values.as_slice() else {
            return None;
        };
        if value.eq_ignore_ascii_case("cli") {
            return Some(Self::Cli);
        }
        if let Some(session_id) = value.strip_prefix("mcp:") {
            return Self::mcp(session_id).ok();
        }
        value
            .strip_prefix("library:")
            .and_then(|role| Self::library(role).ok())
    }

    /// The validated spelling of [`Self::Mcp`].
    pub fn mcp(session_id: impl Into<String>) -> Result<Self, LaunchOriginErr> {
        let session_id = session_id.into();
        if session_id.is_empty() {
            return Err(LaunchOriginErr::EmptyMcpSessionId);
        }
        if session_id.trim() != session_id || session_id.chars().any(char::is_control) {
            return Err(LaunchOriginErr::InvalidMcpSessionId);
        }
        Ok(Self::Mcp {
            session_id: McpSessionId(session_id),
        })
    }

    /// Attribute a launch made directly through the library to a custom role.
    pub fn library(role: impl Into<String>) -> Result<Self, LaunchOriginErr> {
        let role = role.into();
        if role.is_empty() {
            return Err(LaunchOriginErr::EmptyLibraryRole);
        }
        if role.trim() != role || role.chars().any(char::is_control) {
            return Err(LaunchOriginErr::InvalidLibraryRole);
        }
        Ok(Self::Library {
            role: LibraryLaunchRole(role),
        })
    }

    /// The argv form the sessions write, next to the launch-id marker.
    #[must_use]
    pub fn argument(&self) -> String {
        let value = match self {
            Self::Cli => "cli".to_string(),
            Self::Mcp { session_id } => format!("mcp:{}", session_id.as_str()),
            Self::Library { role } => format!("library:{}", role.as_str()),
        };
        format!("-ductLaunchOrigin={value}")
    }
}

/// The duct markers a launch wrote into its own argv.
///
/// Parsed as a pair because they are written as a pair and are only useful
/// together: the origin says who claimed to start the run, and the launch id
/// is what ties it to a log. Reading them in two passes over two separately
/// obtained command lines would let one process's origin be paired with
/// another's id.
#[derive(Clone, Debug, Default, Eq, Hash, PartialEq)]
pub struct LaunchMarkers {
    /// `-ductLaunchId=<token>`, the value a run's log echoes and therefore
    /// the only thing that can re-attach a log to a process whose handle is
    /// no longer held. `None` also covers a valueless or repeated claim;
    /// neither is safe to resolve by selecting one value.
    pub launch_id: Option<String>,
    /// `-ductLaunchOrigin=<origin>`.
    pub origin: Option<LaunchOrigin>,
}

impl LaunchMarkers {
    /// Recover both markers from one command line.
    #[must_use]
    pub fn from_command_line(command_line: &str) -> Self {
        let args = parse_command_line(command_line);
        let launch_ids = flag_values(&args, "-ductLaunchId");
        Self {
            launch_id: match launch_ids.as_slice() {
                [Some(token)] => Some(token.clone()),
                _ => None,
            },
            origin: LaunchOrigin::from_args(&args),
        }
    }
}

/// The profile directory a process is actually writing to, as far as its own
/// command line can say.
///
/// Needed because "is this profile already in use" cannot be answered from
/// this program's own records alone: a game started before a restart is still
/// running and still using its profile, and nothing in the new process's
/// memory knows about it. The only evidence left is the running game's argv.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum EffectiveProfile {
    /// `-profile <path>` named exactly one. A dedicated server always does;
    /// a client launched by this crate never does.
    Explicit(String),
    /// No `-profile` at all, so the engine uses its default profile
    /// directory. Resolving *which* directory that is belongs to a host
    /// layer, not to a command-line string.
    EngineDefault,
    /// A `-profile` is present but does not yield exactly one usable value —
    /// it was given nothing, or it was given more than once.
    ///
    /// Deliberately not folded into [`Self::EngineDefault`]. A process whose
    /// profile could not be read is not a process known to be using the
    /// default one, and reporting it as such would let it collide with a
    /// default-profile launch undetected, or block one it has nothing to do
    /// with. "Cannot say" has to survive as its own answer.
    Indeterminate,
}

impl EffectiveProfile {
    /// Read the profile a command line commits its process to.
    #[must_use]
    pub fn from_command_line(command_line: &str) -> Self {
        let values = flag_values(&parse_command_line(command_line), "-profile");
        match values.as_slice() {
            [] => Self::EngineDefault,
            [Some(path)] => Self::Explicit(path.clone()),
            // One `-profile` with no value, or several of them: which
            // directory this process is using is not answerable from here.
            _ => Self::Indeterminate,
        }
    }
}

/// Where a Workbench process's settings actually come from, as far as
/// its own command line can say.
///
/// The distinction that matters downstream: with `-forcesettings` the
/// engine ignores the registry entirely (for both reading and writing),
/// so a process's expected endpoint ports come from the named file; with
/// no flag they come from the machine's registry defaults. Collapsing
/// "cannot read the claim" into either arm would attribute ports the
/// process never agreed to.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum EffectiveSettings {
    /// No `-forcesettings`: the engine reads and writes the registry.
    EngineRegistry,
    /// `-forcesettings <path>` named exactly one file, which holds the
    /// process's whole settings truth.
    File(String),
    /// A `-forcesettings` is present but does not yield exactly one
    /// usable value. "Cannot say" survives as its own answer, exactly
    /// as in [`EffectiveProfile`].
    Indeterminate,
}

impl EffectiveSettings {
    /// Read the settings source a command line commits its process to.
    #[must_use]
    pub fn from_command_line(command_line: &str) -> Self {
        let values = flag_values(&parse_command_line(command_line), "-forcesettings");
        match values.as_slice() {
            [] => Self::EngineRegistry,
            [Some(path)] => Self::File(path.clone()),
            _ => Self::Indeterminate,
        }
    }
}

/// Split a Windows command line into arguments the way the OS itself does.
///
/// Necessary because the strings this parses come out of a live process's
/// PEB, which holds the command line exactly as it was given — quotes and
/// all. A whitespace split is not a tokenizer for it: the perfectly ordinary
/// `-profile "D:\Server Profiles\Alpha"` splits into `"D:\Server` and
/// `Profiles\Alpha"`, and both mistakes are silent on exactly the paths
/// Windows makes normal.
///
/// **Not** the tokenizer for the engine's `CLI Params:` log echo — the echo
/// is a normalized re-print, not a Windows command line, and it gets the
/// simpler quote-toggling grammar in [`crate::launch::runtime::log`]. Unifying the two would
/// apply backslash-escape rules to text that never had them.
///
/// Implements the same rules as `CommandLineToArgvW`, in Rust rather than
/// through the Win32 call, so the quoting behaviour is unit-testable on any
/// host:
///
/// - whitespace separates arguments unless it is inside quotes;
/// - `2n` backslashes before `"` are `n` backslashes and the quote toggles
///   quoting; `2n+1` are `n` backslashes and a literal `"`;
/// - backslashes not followed by `"` are literal;
/// - `""` inside a quoted run is a literal `"`.
///
/// `argv[0]` is returned as parsed with the same rules. Callers looking for
/// flags should skip it — `flag_values` does — since an executable path is
/// not an argument and must never be read as one.
#[must_use]
#[expect(
    clippy::arithmetic_side_effects,
    reason = "the backslash counter cannot exceed the number of characters in the borrowed command line"
)]
pub fn parse_command_line(command_line: &str) -> Vec<String> {
    let mut args = Vec::new();
    let mut current = String::new();
    let mut quoted = false;
    // Distinguishes "no argument here" from "an argument that is the empty
    // string", which `""` legitimately produces.
    let mut started = false;
    let mut backslashes = 0_usize;
    let mut characters = command_line.chars().peekable();

    while let Some(character) = characters.next() {
        match character {
            '\\' => {
                backslashes += 1;
                started = true;
            }
            '"' => {
                for _ in 0..backslashes / 2 {
                    current.push('\\');
                }
                if backslashes % 2 == 1 {
                    current.push('"');
                } else if quoted && characters.peek() == Some(&'"') {
                    // The `""` escape: consume the second quote and stay
                    // inside the quoted run.
                    characters.next();
                    current.push('"');
                } else {
                    quoted = !quoted;
                }
                backslashes = 0;
                started = true;
            }
            ' ' | '\t' if !quoted => {
                for _ in 0..backslashes {
                    current.push('\\');
                }
                backslashes = 0;
                if started {
                    args.push(std::mem::take(&mut current));
                    started = false;
                }
            }
            character => {
                for _ in 0..backslashes {
                    current.push('\\');
                }
                backslashes = 0;
                current.push(character);
                started = true;
            }
        }
    }
    for _ in 0..backslashes {
        current.push('\\');
    }
    if started {
        args.push(current);
    }
    args
}

/// Every value given to `flag` in a parsed argument vector.
///
/// A `None` element is the flag appearing with no usable value — trailing
/// with nothing after it, or given an empty string. It is reported rather
/// than skipped because "the flag is absent" and "the flag is there but
/// unreadable" are different answers, and a caller deciding whether two
/// processes collide must not treat the second as the first.
///
/// Skips `argv[0]`: an executable path is not an argument. Flag names compare
/// case-insensitively, matching the engine's command-line contract; a longer
/// flag that merely starts with the name — such as `-profileX` — does not
/// match. A following token that starts with `-` is another flag, not a value,
/// so the claim remains explicitly unreadable instead of consuming that flag
/// as a path.
pub(crate) fn flag_values(args: &[String], flag: &str) -> Vec<Option<String>> {
    let mut values = Vec::new();
    let mut arguments = args.iter().skip(1).peekable();
    while let Some(argument) = arguments.next() {
        if let Some((name, value)) = argument.split_once('=') {
            if name.eq_ignore_ascii_case(flag) {
                values.push(Some(value.to_string()).filter(|value| !value.is_empty()));
            }
        } else if argument.eq_ignore_ascii_case(flag) {
            let value = arguments
                .peek()
                .copied()
                .filter(|value| !value.is_empty() && !value.starts_with('-'))
                .cloned();
            if value.is_some() {
                arguments.next();
            }
            values.push(value);
        }
    }
    values
}

/// Redact credential values from an already-tokenized engine command line.
///
/// The process still receives the original arguments; this is solely the
/// safe presentation used by diagnostics. The two credential-bearing forms
/// this crate can emit have different shapes: `-adminPassword` takes one
/// value, while `-wbBackendLogin` takes a user followed by a password.
#[must_use]
pub(crate) fn redact_sensitive_args(args: &[String]) -> Vec<String> {
    const REDACTED: &str = "<redacted>";

    // Two future positions are enough for every credential shape this
    // crate emits. Keep them independently so a malformed overlap cannot
    // cancel an earlier obligation and expose a later password.
    let mut redact_next = false;
    let mut redact_after_one = false;
    args.iter()
        .map(|argument| {
            let mut redact_current = redact_next;
            redact_next = redact_after_one;
            redact_after_one = false;

            let mut direct_replacement = None;
            if let Some((name, _)) = argument.split_once('=') {
                if name.eq_ignore_ascii_case("-adminPassword") {
                    redact_current = true;
                    direct_replacement = Some(format!("{name}={REDACTED}"));
                } else if name.eq_ignore_ascii_case("-wbBackendLogin") {
                    redact_next = true;
                }
            } else if argument.eq_ignore_ascii_case("-adminPassword") {
                redact_next = true;
            } else if argument.eq_ignore_ascii_case("-wbBackendLogin") {
                redact_after_one = true;
            }

            direct_replacement.unwrap_or_else(|| {
                if redact_current {
                    REDACTED.to_string()
                } else {
                    argument.clone()
                }
            })
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The tokenizer's whole reason to exist: paths with spaces, however
    /// they were quoted, come back as the arguments the OS would have built.
    #[test]
    fn command_lines_split_the_way_the_os_splits_them() {
        assert_eq!(
            parse_command_line(r#""C:\Program Files\game.exe" -profile "D:\Server Profiles\A""#),
            vec![
                r"C:\Program Files\game.exe",
                "-profile",
                r"D:\Server Profiles\A",
            ]
        );
        // The documented backslash-quote rules, one case each.
        assert_eq!(
            parse_command_line(r#"exe a\\"b c" d"#),
            vec!["exe", r"a\b c", "d"]
        );
        assert_eq!(parse_command_line(r#"exe a\"b"#), vec!["exe", r#"a"b"#]);
        assert_eq!(parse_command_line(r#"exe "a""b""#), vec!["exe", r#"a"b"#]);
        assert_eq!(
            parse_command_line("exe \"\" \"two words\""),
            vec!["exe", "", "two words"],
            "an explicitly empty argument remains present"
        );
        assert_eq!(
            parse_command_line("exe\tone\t\"two three\""),
            vec!["exe", "one", "two three"],
            "tabs separate outside quotes"
        );
        assert_eq!(
            parse_command_line("exe \"unterminated value"),
            vec!["exe", "unterminated value"],
            "the Windows grammar carries an unmatched quoted run to end of input"
        );
    }

    #[test]
    fn markers_come_back_from_either_separator_and_absence_stays_absent() {
        let markers = LaunchMarkers::from_command_line(
            r"game.exe -noSplash -ductLaunchId=tok-1 -ductLaunchOrigin=cli",
        );
        assert_eq!(markers.launch_id.as_deref(), Some("tok-1"));
        assert_eq!(markers.origin, Some(LaunchOrigin::Cli));

        let markers = LaunchMarkers::from_command_line(
            "game.exe -ductLaunchId tok-2 -ductLaunchOrigin mcp:abc",
        );
        assert_eq!(markers.launch_id.as_deref(), Some("tok-2"));
        assert_eq!(markers.origin, LaunchOrigin::mcp("abc").ok());

        assert_eq!(
            LaunchMarkers::from_command_line("game.exe -noSplash"),
            LaunchMarkers::default(),
            "unmarked processes stay unmarked, never defaulted"
        );
        assert_eq!(
            LaunchMarkers::from_command_line(
                "game.exe -ductLaunchId= -ductLaunchOrigin=cli -ductLaunchOrigin=mcp:session"
            ),
            LaunchMarkers::default(),
            "empty or repeated claims are ambiguous, not selected"
        );
        // `argv[0]` is an executable path, not an argument.
        assert_eq!(
            LaunchMarkers::from_command_line("-ductLaunchId=oops"),
            LaunchMarkers::default()
        );
    }

    /// The whole point of colocating the halves: what the writer spells,
    /// the reader recovers, variant for variant.
    #[test]
    fn the_origin_writer_and_reader_agree() {
        for origin in [
            LaunchOrigin::Cli,
            LaunchOrigin::mcp("sess-42").expect("valid MCP origin"),
            LaunchOrigin::library("custom-tool").expect("valid library origin"),
        ] {
            let command_line = format!("game.exe -ductLaunchId=tok {}", origin.argument());
            assert_eq!(
                LaunchMarkers::from_command_line(&command_line)
                    .origin
                    .as_ref(),
                Some(&origin),
                "{command_line}"
            );
        }
    }

    #[test]
    fn origin_constructors_keep_invalid_marker_values_out_of_the_variants() {
        let LaunchOrigin::Mcp { session_id } =
            LaunchOrigin::mcp("sess-42").expect("valid MCP origin")
        else {
            panic!("MCP constructor returned the wrong origin")
        };
        assert_eq!(session_id.as_str(), "sess-42");
        assert_eq!(
            LaunchOrigin::mcp(""),
            Err(LaunchOriginErr::EmptyMcpSessionId)
        );
        assert_eq!(
            LaunchOrigin::library(""),
            Err(LaunchOriginErr::EmptyLibraryRole)
        );
        assert_eq!(
            LaunchOrigin::library("bad\nrole"),
            Err(LaunchOriginErr::InvalidLibraryRole)
        );
    }

    #[test]
    fn the_effective_profile_reports_cannot_say_rather_than_guessing() {
        assert_eq!(
            EffectiveProfile::from_command_line(r#"server.exe -profile "C:\P rofiles\s1""#),
            EffectiveProfile::Explicit(r"C:\P rofiles\s1".into())
        );
        assert_eq!(
            EffectiveProfile::from_command_line("game.exe -noSplash"),
            EffectiveProfile::EngineDefault
        );
        assert_eq!(
            EffectiveProfile::from_command_line("server.exe -profile a -profile b"),
            EffectiveProfile::Indeterminate,
            "two profiles is ambiguity, not a choice this parser may make"
        );
        assert_eq!(
            EffectiveProfile::from_command_line("server.exe -profile"),
            EffectiveProfile::Indeterminate,
            "a valueless -profile is not the engine default"
        );
    }

    #[test]
    fn the_effective_settings_split_registry_from_file_from_cannot_say() {
        assert_eq!(
            EffectiveSettings::from_command_line("wb.exe -gproj a.gproj"),
            EffectiveSettings::EngineRegistry
        );
        assert_eq!(
            EffectiveSettings::from_command_line(
                r#"wb.exe -forcesettings "C:\pro file\settings.ini""#
            ),
            EffectiveSettings::File(r"C:\pro file\settings.ini".into())
        );
        assert_eq!(
            EffectiveSettings::from_command_line(
                "wb.exe -forcesettings a.ini -forcesettings b.ini"
            ),
            EffectiveSettings::Indeterminate,
            "two settings files is ambiguity, not a choice this parser may make"
        );
        assert_eq!(
            EffectiveSettings::from_command_line("wb.exe -forcesettings"),
            EffectiveSettings::Indeterminate,
            "a valueless -forcesettings is not the registry"
        );
    }

    #[test]
    fn credential_redaction_covers_every_emitted_shape_and_composes_when_flags_overlap() {
        let redact = |args: &[&str]| {
            redact_sensitive_args(
                &args
                    .iter()
                    .map(|argument| (*argument).to_string())
                    .collect::<Vec<_>>(),
            )
        };

        for (arguments, expected) in [
            (
                vec![
                    "exe",
                    "-adminPassword",
                    "admin-secret",
                    "-gproj",
                    "safe.gproj",
                ],
                vec![
                    "exe",
                    "-adminPassword",
                    "<redacted>",
                    "-gproj",
                    "safe.gproj",
                ],
            ),
            (
                vec!["exe", "-ADMINPASSWORD=admin-secret", "tail"],
                vec!["exe", "-ADMINPASSWORD=<redacted>", "tail"],
            ),
            (
                vec![
                    "exe",
                    "-wbBackendLogin",
                    "operator",
                    "backend-secret",
                    "tail",
                ],
                vec!["exe", "-wbBackendLogin", "operator", "<redacted>", "tail"],
            ),
            (
                vec!["exe", "-wbBackendLogin=operator", "backend-secret", "tail"],
                vec!["exe", "-wbBackendLogin=operator", "<redacted>", "tail"],
            ),
        ] {
            assert_eq!(redact(&arguments), expected);
        }

        let overlapping = redact(&[
            "exe",
            "-adminPassword",
            "-wbBackendLogin",
            "operator",
            "backend-secret",
            "tail",
        ]);
        assert!(
            !overlapping
                .iter()
                .any(|argument| argument == "backend-secret"),
            "recognizing a nested credential flag cannot cancel an earlier redaction: \
             {overlapping:?}"
        );
        assert_eq!(overlapping.last().map(String::as_str), Some("tail"));
    }
}
