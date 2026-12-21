use std::{
    fmt::{self, Display, Formatter},
    num::{NonZeroU32, NonZeroU64},
    time::Duration,
};

use crate::{ParamErr, launch::arguments::path::LaunchPath};

/// `-logLevel` allows for different log levels. Each level includes the ones below it (e.g
/// `error` includes error and `fatal`).
///
/// Possible values range from `normal` (where everything is logged) to `fatal` (where only
/// extreme issues are logged):
///
/// - normal
/// - warning
/// - error
/// - fatal
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum LogLevel {
    Normal,
    Warning,
    Error,
    Fatal,
}

impl LogLevel {
    pub const ALL: [Self; 4] = [Self::Normal, Self::Warning, Self::Error, Self::Fatal];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::Normal => "normal",
            Self::Warning => "warning",
            Self::Error => "error",
            Self::Fatal => "fatal",
        }
    }
}

impl Display for LogLevel {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for LogLevel {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, ParamErr<String>> {
        Self::ALL
            .into_iter()
            .find(|level| level.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-logLevel",
                    raw,
                    "expected one of `normal`, `warning`, `error`, `fatal`",
                )
            })
    }
}

/// string value, default time
///
/// `-logTime` sets log line time's format; can be one of:
///
/// - none
/// - time (default)
/// - datetime
#[derive(Clone, Copy, Debug, Default, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum LogTime {
    None,
    #[default]
    Time,
    DateTime,
}

impl LogTime {
    pub const ALL: [Self; 3] = [Self::None, Self::Time, Self::DateTime];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::None => "none",
            Self::Time => "time",
            Self::DateTime => "datetime",
        }
    }
}

impl Display for LogTime {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for LogTime {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, ParamErr<String>> {
        Self::ALL
            .into_iter()
            .find(|format| format.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-logTime",
                    raw,
                    "expected one of `none`, `time`, `datetime`",
                )
            })
    }
}

/// `-logsDir` defines the directory by name (located in the `profile` directory) or by path, in
/// which game instance specific data are stored like logs, memory dumps, temporary files etc.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct LogsDir(pub LaunchPath);

impl TryFrom<String> for LogsDir {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-logsDir", raw).map(Self)
    }
}

/// These parameters apply to the Server executable.
///
/// `-logStats` allows to log performance statistics every (optionally) defined interval (in
/// milliseconds).
///
/// The memory usage reported by `-logStats` is a server approximation and is therefore not 100%
/// accurate when compared with the operating system values.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct LogStats(pub Option<NonZeroU64>);

impl LogStats {
    #[must_use]
    pub const fn interval(self) -> Option<Duration> {
        match self.0 {
            None => None,
            Some(milliseconds) => Some(Duration::from_millis(milliseconds.get())),
        }
    }
}

/// number value, default: 10
///
/// `-keepNumOfLogs` sets the maximum amount of logs to keep.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct KeepNumOfLogs(pub NonZeroU32);

impl KeepNumOfLogs {
    pub const DEFAULT: Self = Self(NonZeroU32::new(10).expect("ten is not zero"));
}

impl Default for KeepNumOfLogs {
    fn default() -> Self {
        Self::DEFAULT
    }
}
