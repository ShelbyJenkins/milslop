use std::{
    fmt::{self, Display, Formatter},
    net::{IpAddr, SocketAddr},
    time::Duration,
};

use nonempty::NonEmpty;
use uuid::Uuid;

use crate::{
    ParamErr,
    launch::arguments::{
        path::LaunchPath,
        value::{ListName, Password},
    },
};

/// `-world` defines the world file to be loaded on startup.
///
/// Both absolute and relative paths are supported although it is recommended to use path relative to created filesystems (eg.
/// worlds/myworld.ent). Workbench ignores this parameter - for that, use `-load` parameter
/// instead.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct World(pub LaunchPath);

impl TryFrom<String> for World {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-world", raw).map(Self)
    }
}

/// This parameter instructs the executable to launch local server and load selected world.
///
/// When this parameter is used, config is ignored. Server parameter can be combined with `addons` &
/// `addonsDir` parameters to start a server with local mods, which can be useful when testing
/// addon before uploading it Workshop.
///
/// These parameters apply to the Game executable.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Server(pub LaunchPath);

impl TryFrom<String> for Server {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-server", raw).map(Self)
    }
}

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum ConnectTarget {
    Address(IpAddr),
    Endpoint(SocketAddr),
}

impl Display for ConnectTarget {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        match self {
            Self::Address(address) => write!(formatter, "{address}"),
            Self::Endpoint(endpoint) => write!(formatter, "{endpoint}"),
        }
    }
}

/// These parameters apply to the Server executable.
///
/// `-config` is used by servers to point to a JSON server configuration.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Config(pub LaunchPath);

impl TryFrom<String> for Config {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-config", raw).map(Self)
    }
}

/// `-profile` defines the path to the `profile` directory to be used, either by parent directory
/// name or by path.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Profile(pub LaunchPath);

impl TryFrom<String> for Profile {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-profile", raw).map(Self)
    }
}

/// This parameter only works on diag exe!
///
/// `-worldSystemsConfig` allows setting a world systems config file (of type `SystemSettings`)
/// when starting a mission directly (not via `MissionHeader.conf`).
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorldSystemsConfig(pub LaunchPath);

impl TryFrom<String> for WorldSystemsConfig {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-worldSystemsConfig", raw).map(Self)
    }
}

/// `-loadSessionSave` allows the game to load a previous game session.
///
/// It can be used alone to load the latest save, or with a specific save file name.
///
/// When left empty, it will attempt to locate the latest save game data for the current scenario
/// on launch.
///
/// Optionally, as a parameter, the UUID of a specific save can be passed, which is found inside
/// each save point's `meta-info.json` file.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct LoadSessionSave(pub Option<Uuid>);

impl TryFrom<Option<String>> for LoadSessionSave {
    type Error = ParamErr<String>;

    fn try_from(raw: Option<String>) -> Result<Self, Self::Error> {
        let Some(raw) = raw else {
            return Ok(Self(None));
        };
        let Ok(save) = raw.parse::<Uuid>() else {
            return Err(ParamErr::new(
                "-loadSessionSave",
                raw,
                "expected the UUID found in the save point's `meta-info.json`",
            ));
        };
        Ok(Self(Some(save)))
    }
}

/// These parameters apply to the Server executable.
///
/// `-autoreload` reloads the scenario when the session ends after the provided delay, without
/// shutting down the server. Value is in seconds.
///
/// The `disabled` value makes the server restart and relaunch as the same instance.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum Autoreload {
    Disabled,
    After(u32),
}

impl Autoreload {
    #[must_use]
    #[expect(
        clippy::as_conversions,
        reason = "widening a u32 second count to u64 is lossless"
    )]
    pub const fn delay(self) -> Option<Duration> {
        match self {
            Self::Disabled => None,
            Self::After(seconds) => Some(Duration::from_secs(seconds as u64)),
        }
    }
}

impl Display for Autoreload {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        match self {
            Self::Disabled => formatter.write_str("disabled"),
            Self::After(seconds) => write!(formatter, "{seconds}"),
        }
    }
}

impl TryFrom<String> for Autoreload {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        if raw.eq_ignore_ascii_case("disabled") {
            return Ok(Self::Disabled);
        }
        let Ok(seconds) = raw.parse::<u32>() else {
            return Err(ParamErr::new(
                "-autoreload",
                raw,
                "expected a delay in seconds, or `disabled`",
            ));
        };
        Ok(Self::After(seconds))
    }
}

#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct FactionLimit {
    pub faction: ListName,
    pub limit: u32,
}

impl Display for FactionLimit {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        write!(formatter, "{}:{}", self.faction, self.limit)
    }
}

/// These parameters apply to the Server executable.
///
/// `-playerLimits` sets the maximum players count per faction. The format is FactionKey:Number,
/// multiple entries are separated by a comma.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PlayerLimits(pub NonEmpty<FactionLimit>);

impl TryFrom<String> for PlayerLimits {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        if raw.is_empty() {
            return Err(ParamErr::new(
                "-playerLimits",
                raw,
                "expected at least one `FactionKey:Number` entry",
            ));
        }
        let (head, tail) = match raw.split_once(',') {
            Some((head, tail)) => (
                parse_faction_limit(head)?,
                tail.split(',')
                    .map(parse_faction_limit)
                    .collect::<Result<Vec<_>, _>>()?,
            ),
            None => (parse_faction_limit(&raw)?, Vec::new()),
        };
        Ok(Self(NonEmpty { head, tail }))
    }
}

fn parse_faction_limit(entry: &str) -> Result<FactionLimit, ParamErr<String>> {
    let Some((faction, limit)) = entry.split_once(':') else {
        return Err(ParamErr::new(
            "-playerLimits",
            entry.to_owned(),
            "expected `FactionKey:Number`, with entries separated by a comma",
        ));
    };
    let faction = ListName::parse("-playerLimits", faction)?;
    let Ok(limit) = limit.parse::<u32>() else {
        return Err(ParamErr::new(
            "-playerLimits",
            entry.to_owned(),
            "the player count after the colon is not a whole number",
        ));
    };
    Ok(FactionLimit { faction, limit })
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct UserName(pub ListName);

impl TryFrom<String> for UserName {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-userName", raw).map(Self)
    }
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AdminPassword(pub Password);

impl TryFrom<String> for AdminPassword {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Password::parse("-adminPassword", raw).map(Self)
    }
}
