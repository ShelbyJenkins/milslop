//! Typed Workbench endpoint configuration and the generated settings
//! file that applies it.
//!
//! The Workbench opens two loopback TCP servers when its settings say
//! so: the NET API (default port 5775) and the Enforce Script LSP
//! (default 5776). For a launch this crate issues, those settings ship
//! **per instance** in a generated `-forcesettings` file — never via the
//! registry, which the engine ignores entirely (for both reading and
//! writing) once the file is given. The registry write path was retired
//! upstream on 2026-08-10 because it is machine-global state: it cannot
//! express per-instance ports and every write outlives the launch that
//! made it. This crate reads the registry only to *attribute* unmanaged
//! Workbenches (see [`crate::launch::runtime::host`]); it never writes it.
//!
//! Like [`crate::launch::markers`], the writer and reader live together: this
//! module decides what the generated file says and parses the same shape from
//! a process's `-forcesettings` file during host-status attribution.

use std::{
    collections::BTreeMap,
    num::NonZeroU16,
    path::{Path, PathBuf},
};

/// The engine's default NET API port, used when the feature is enabled
/// without an explicit port (registry/UI default; `HOST_STATE.md` §1).
pub const DEFAULT_NET_API_PORT: NonZeroU16 = match NonZeroU16::new(5775) {
    Some(port) => port,
    None => panic!("5775 is nonzero"),
};

/// The engine's default LSP port (`LSP.md` §1).
pub const DEFAULT_LSP_PORT: NonZeroU16 = match NonZeroU16::new(5776) {
    Some(port) => port,
    None => panic!("5776 is nonzero"),
};

/// One endpoint feature's launch configuration.
///
/// Plain [`Enabled`](Self::Enabled) means the engine default port —
/// which is a deliberate collision surface: two concurrent launches
/// both saying `Enabled` contend for the same default, and the second
/// refuses at preflight. Concurrency means explicit ports, chosen by
/// whoever coordinates instances; this crate applies and verifies them.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum EndpointConfig {
    /// The feature is off. Written explicitly (`…_Enabled=0`) so the
    /// generated file is self-describing rather than leaning on the
    /// engine's built-in default.
    Disabled,
    /// On, at the engine default port.
    Enabled,
    /// On, at an explicit port.
    EnabledOnPort(NonZeroU16),
}

impl EndpointConfig {
    /// The port this configuration binds, or `None` when disabled.
    #[must_use]
    pub const fn port(self, default: NonZeroU16) -> Option<NonZeroU16> {
        match self {
            Self::Disabled => None,
            Self::Enabled => Some(default),
            Self::EnabledOnPort(port) => Some(port),
        }
    }
}

/// Both features cannot share one port: the engine would be asked to
/// bind two servers to the same address.
#[derive(Debug, thiserror::Error)]
#[error("the NET API and the LSP both resolve to port {port}; two servers cannot share one bind")]
pub struct EndpointsCollideErr {
    pub port: NonZeroU16,
}

/// The validated pair of endpoint configurations one Workbench launch
/// carries.
///
/// Constructed, never assembled: [`WorkbenchEndpoints::new`] is the one
/// boundary where the port collision is refused, so a value of this
/// type always names a bindable pair and everything downstream — the
/// generated file, the preflight claims, the readiness probes — trusts
/// it.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct WorkbenchEndpoints {
    net_api: EndpointConfig,
    lsp: EndpointConfig,
}

impl WorkbenchEndpoints {
    /// Validate a pair of endpoint configurations.
    ///
    /// # Errors
    ///
    /// [`EndpointsCollideErr`] when both features are enabled and
    /// resolve to the same port — including one explicit port landing
    /// on the other feature's default.
    pub fn new(net_api: EndpointConfig, lsp: EndpointConfig) -> Result<Self, EndpointsCollideErr> {
        let net_api_port = net_api.port(DEFAULT_NET_API_PORT);
        let lsp_port = lsp.port(DEFAULT_LSP_PORT);
        if let (Some(net), Some(lsp_bound)) = (net_api_port, lsp_port)
            && net == lsp_bound
        {
            return Err(EndpointsCollideErr { port: net });
        }
        Ok(Self { net_api, lsp })
    }

    /// The NET API port this launch binds, or `None` when disabled.
    #[must_use]
    pub const fn net_api_port(&self) -> Option<NonZeroU16> {
        self.net_api.port(DEFAULT_NET_API_PORT)
    }

    /// The LSP port this launch binds, or `None` when disabled.
    #[must_use]
    pub const fn lsp_port(&self) -> Option<NonZeroU16> {
        self.lsp.port(DEFAULT_LSP_PORT)
    }

    /// Whether any feature is enabled — the gate for port preflight.
    #[must_use]
    pub const fn any_enabled(&self) -> bool {
        self.net_api_port().is_some() || self.lsp_port().is_some()
    }

    /// The generated settings file's exact content.
    ///
    /// Every feature is written explicitly in every state —
    /// `NetAPI_Enabled=0` rather than an omitted key — so the file
    /// describes the launch without reference to engine defaults.
    /// `AutoRebuildScripts=0` rides along unconditionally: a project
    /// edit made while the Workbench is backgrounded must not trigger
    /// an ambient rebuild on focus. CRLF endings, matching what the
    /// engine itself writes back.
    #[must_use]
    pub(crate) fn settings_content(self) -> String {
        let feature = |enabled_key: &str, port_key: &str, port: Option<NonZeroU16>| {
            port.map_or_else(
                || format!("{enabled_key}=0\r\n"),
                |port| format!("{enabled_key}=1\r\n{port_key}={port}\r\n"),
            )
        };
        format!(
            "[Workbench]\r\nlegacyOptionsLoaded=true\r\n{}{}AutoRebuildScripts=0\r\n",
            feature("NetAPI_Enabled", "NetAPI_Port", self.net_api_port()),
            feature("LSP_Enabled", "LSP_Port", self.lsp_port()),
        )
    }
}

/// The generated settings file's name for a launch token:
/// `duct-forcesettings-<fnv1a64(token)>.ini`, inside the launch's
/// profile directory.
///
/// Hashed rather than the raw token so the name stays filesystem-plain
/// whatever the token holds, and prefixed so stale files from prior
/// launches are recognizable to [`sweep_stale_settings`].
#[must_use]
pub fn settings_file_name(launch_token: &str) -> String {
    let mut hash = 0xcbf2_9ce4_8422_2325_u64;
    for byte in launch_token.bytes() {
        hash ^= u64::from(byte);
        hash = hash.wrapping_mul(0x0000_0100_0000_01b3);
    }
    format!("duct-forcesettings-{hash:016x}.ini")
}

/// Sweep generated settings files left by prior launches. A leftover can
/// never be the active configuration because every launch uses a distinct
/// name. Incomplete enumeration or removal is an error, not a partial sweep.
pub fn sweep_stale_settings(profile_dir: &Path, keep: &Path) -> std::io::Result<()> {
    for entry in std::fs::read_dir(profile_dir)? {
        let entry = entry?;
        let name = entry.file_name();
        let stale = name.to_str().is_some_and(is_generated_settings_name);
        if stale && entry.path() != keep && entry.file_type()?.is_file() {
            std::fs::remove_file(entry.path())?;
        }
    }
    Ok(())
}

/// Recognize only the exact name shape [`settings_file_name`] emits. A
/// prefix match alone would authorize deletion of unrelated user files such
/// as `duct-forcesettings-notes.ini`.
fn is_generated_settings_name(name: &str) -> bool {
    let path = Path::new(name);
    let extension_matches = path
        .extension()
        .is_some_and(|extension| extension.eq_ignore_ascii_case("ini"));
    let Some(hash) = path
        .file_stem()
        .and_then(|stem| stem.to_str())
        .and_then(|stem| stem.strip_prefix("duct-forcesettings-"))
    else {
        return false;
    };
    extension_matches && hash.len() == 16 && hash.bytes().all(|byte| byte.is_ascii_hexdigit())
}

/// The `[Workbench]` section of a settings file, as a key → value map.
///
/// Host status uses the parse for a process's current `-forcesettings` file.
/// Other
/// sections — the per-module keys a full `wbSettingsDump.ini` carries —
/// are ignored, not errors: only the `[Workbench]` keys are this
/// crate's business.
#[must_use]
pub fn workbench_section_values(content: &str) -> BTreeMap<String, String> {
    let mut values = BTreeMap::new();
    let mut in_workbench = false;
    for line in content.lines() {
        let line = line.trim();
        if let Some(section) = line
            .strip_prefix('[')
            .and_then(|rest| rest.strip_suffix(']'))
        {
            in_workbench = section == "Workbench";
            continue;
        }
        if !in_workbench {
            continue;
        }
        if let Some((key, value)) = line.split_once('=') {
            values.insert(key.trim().to_string(), value.trim().to_string());
        }
    }
    values
}

/// Where a launch's generated settings file lives.
#[must_use]
pub fn settings_file_path(profile_dir: &Path, launch_token: &str) -> PathBuf {
    profile_dir.join(settings_file_name(launch_token))
}

/// The endpoint ports a `[Workbench]` settings map commits an instance
/// to: `None` per feature when disabled.
///
/// The engine's own convention, applied to the file the engine itself
/// reads: only `…_Enabled=1` enables a feature (an absent key or any
/// other value is off), and an enabled feature with no port key sits on
/// the engine default. A port value that does not parse as a nonzero
/// `u16` is an error, never a guess — the instance *has* a port, this
/// reader just cannot know it.
pub fn ports_from_settings(
    values: &BTreeMap<String, String>,
) -> Result<SettingsPorts, SettingsPortErr> {
    let feature = |enabled_key: &'static str,
                   port_key: &'static str,
                   default: NonZeroU16|
     -> Result<Option<NonZeroU16>, SettingsPortErr> {
        if values.get(enabled_key).map(String::as_str) != Some("1") {
            return Ok(None);
        }
        values.get(port_key).map_or(Ok(Some(default)), |raw| {
            raw.parse::<NonZeroU16>()
                .map(Some)
                .map_err(|_| SettingsPortErr {
                    key: port_key,
                    value: raw.clone(),
                })
        })
    };
    Ok(SettingsPorts {
        net_api: feature("NetAPI_Enabled", "NetAPI_Port", DEFAULT_NET_API_PORT)?,
        lsp: feature("LSP_Enabled", "LSP_Port", DEFAULT_LSP_PORT)?,
    })
}

/// What [`ports_from_settings`] read out of a settings map.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct SettingsPorts {
    pub net_api: Option<NonZeroU16>,
    pub lsp: Option<NonZeroU16>,
}

/// A settings file enabled a feature but its port value is unreadable.
#[derive(Debug, thiserror::Error)]
#[error("settings key {key} holds '{value}', which is not a nonzero 16-bit port")]
pub struct SettingsPortErr {
    pub key: &'static str,
    pub value: String,
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "endpoint parser tests use Result and Option extraction as assertion oracles"
)]
mod tests {
    use super::*;

    /// The construction boundary refuses one port asked to carry both
    /// servers — including an explicit port landing on the other
    /// feature's default — and accepts every genuinely bindable pair.
    #[test]
    fn endpoint_pairs_reject_a_shared_port_at_construction() {
        let port = |n: u16| NonZeroU16::new(n).expect("test ports are nonzero");

        let collide = WorkbenchEndpoints::new(
            EndpointConfig::EnabledOnPort(port(6000)),
            EndpointConfig::EnabledOnPort(port(6000)),
        )
        .expect_err("one port cannot carry both servers");
        assert_eq!(collide.port, port(6000));

        WorkbenchEndpoints::new(
            EndpointConfig::EnabledOnPort(DEFAULT_LSP_PORT),
            EndpointConfig::Enabled,
        )
        .expect_err("an explicit NET API port on the LSP default collides");

        let defaults = WorkbenchEndpoints::new(EndpointConfig::Enabled, EndpointConfig::Enabled)
            .expect("the engine defaults are distinct");
        assert_eq!(defaults.net_api_port(), Some(DEFAULT_NET_API_PORT));
        assert_eq!(defaults.lsp_port(), Some(DEFAULT_LSP_PORT));
        assert!(defaults.any_enabled());

        let off = WorkbenchEndpoints::new(EndpointConfig::Disabled, EndpointConfig::Disabled)
            .expect("two disabled features cannot collide");
        assert!(!off.any_enabled());
        assert_eq!(off.net_api_port(), None);
        assert_eq!(off.lsp_port(), None);
    }

    /// The generated file is byte-exact per state: every feature written
    /// explicitly, ports only when enabled, `AutoRebuildScripts=0`
    /// always, CRLF endings throughout.
    #[test]
    fn generated_settings_spell_every_state_explicitly() {
        let port = |n: u16| NonZeroU16::new(n).expect("test ports are nonzero");

        let off = WorkbenchEndpoints::new(EndpointConfig::Disabled, EndpointConfig::Disabled)
            .expect("valid");
        assert_eq!(
            off.settings_content(),
            "[Workbench]\r\nlegacyOptionsLoaded=true\r\nNetAPI_Enabled=0\r\nLSP_Enabled=0\r\n\
             AutoRebuildScripts=0\r\n"
        );

        let mixed = WorkbenchEndpoints::new(
            EndpointConfig::EnabledOnPort(port(5901)),
            EndpointConfig::Disabled,
        )
        .expect("valid");
        assert_eq!(
            mixed.settings_content(),
            "[Workbench]\r\nlegacyOptionsLoaded=true\r\nNetAPI_Enabled=1\r\nNetAPI_Port=5901\r\n\
             LSP_Enabled=0\r\nAutoRebuildScripts=0\r\n"
        );

        let both = WorkbenchEndpoints::new(EndpointConfig::Enabled, EndpointConfig::Enabled)
            .expect("valid");
        assert_eq!(
            both.settings_content(),
            "[Workbench]\r\nlegacyOptionsLoaded=true\r\nNetAPI_Enabled=1\r\nNetAPI_Port=5775\r\n\
             LSP_Enabled=1\r\nLSP_Port=5776\r\nAutoRebuildScripts=0\r\n"
        );
    }

    /// The parse reads back what the generator wrote, tolerates the
    /// engine's own additions, and never reads keys out of foreign
    /// sections.
    #[test]
    fn the_workbench_section_parse_is_section_scoped() {
        let endpoints = WorkbenchEndpoints::new(EndpointConfig::Enabled, EndpointConfig::Enabled)
            .expect("valid");
        let round_trip = workbench_section_values(&endpoints.settings_content());
        assert_eq!(
            round_trip.get("NetAPI_Enabled").map(String::as_str),
            Some("1")
        );
        assert_eq!(
            round_trip.get("NetAPI_Port").map(String::as_str),
            Some("5775")
        );
        assert_eq!(round_trip.get("LSP_Port").map(String::as_str), Some("5776"));

        // The engine's rewrite adds keys and whole sections; foreign
        // sections must not leak keys into the Workbench map.
        let rewritten = "[Workbench]\r\nNetAPI_Enabled=1\r\nNetAPI_Port=5799\r\n\
                         extraEngineKey=whatever\r\n[ScriptEditor]\r\nNetAPI_Port=9999\r\n";
        let values = workbench_section_values(rewritten);
        assert_eq!(values.get("NetAPI_Port").map(String::as_str), Some("5799"));
        assert_eq!(
            values.get("extraEngineKey").map(String::as_str),
            Some("whatever")
        );
    }

    /// The settings→ports read follows the engine's own conventions —
    /// only `1` enables, an enabled feature without a port key sits on
    /// the default — and refuses an unreadable port instead of guessing.
    #[test]
    fn ports_read_from_settings_default_and_refuse_rather_than_guess() {
        let map = |pairs: &[(&str, &str)]| {
            pairs
                .iter()
                .map(|(key, value)| ((*key).to_string(), (*value).to_string()))
                .collect::<BTreeMap<_, _>>()
        };

        let explicit = ports_from_settings(&map(&[
            ("NetAPI_Enabled", "1"),
            ("NetAPI_Port", "5901"),
            ("LSP_Enabled", "1"),
            ("LSP_Port", "5902"),
        ]))
        .expect("explicit ports read back");
        assert_eq!(explicit.net_api.map(NonZeroU16::get), Some(5901));
        assert_eq!(explicit.lsp.map(NonZeroU16::get), Some(5902));

        let defaulted = ports_from_settings(&map(&[("NetAPI_Enabled", "1")]))
            .expect("an enabled feature without a port key is on the default");
        assert_eq!(defaulted.net_api, Some(DEFAULT_NET_API_PORT));
        assert_eq!(defaulted.lsp, None, "an absent enabled key is off");

        let off = ports_from_settings(&map(&[("NetAPI_Enabled", "0"), ("LSP_Enabled", "true")]))
            .expect("anything but '1' is off");
        assert_eq!((off.net_api, off.lsp), (None, None));

        let unreadable =
            ports_from_settings(&map(&[("NetAPI_Enabled", "1"), ("NetAPI_Port", "port-9")]))
                .expect_err("an unreadable port is refused, never guessed");
        assert_eq!(unreadable.key, "NetAPI_Port");
    }

    /// The file name is deterministic per token, distinct across
    /// tokens, and always sweepable by prefix and extension.
    #[test]
    fn settings_file_names_are_stable_and_sweepable() {
        let first = settings_file_name("token-a");
        assert_eq!(first, settings_file_name("token-a"));
        assert_ne!(first, settings_file_name("token-b"));
        assert!(first.starts_with("duct-forcesettings-"));
        assert!(
            Path::new(&first)
                .extension()
                .is_some_and(|extension| extension.eq_ignore_ascii_case("ini")),
            "the generated name carries the extension the sweep recognizes"
        );
    }

    /// The sweep removes exactly the stale generated files: never the
    /// active one, never anything it did not generate.
    #[test]
    fn the_sweep_spares_the_active_file_and_foreign_files() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile = temp.path();
        let active = settings_file_path(profile, "current-launch");
        let stale = settings_file_path(profile, "previous-launch");
        let foreign = profile.join("mySettings.ini");
        std::fs::write(&active, "active").expect("write");
        std::fs::write(&stale, "stale").expect("write");
        std::fs::write(&foreign, "foreign").expect("write");

        sweep_stale_settings(profile, &active).expect("stale settings sweep succeeds");

        assert!(active.exists(), "the active file survives");
        assert!(!stale.exists(), "the stale generated file is removed");
        assert!(
            foreign.exists(),
            "a file this crate did not generate is not touched"
        );
    }
}
