use std::{
    fmt::{self, Display, Formatter},
    num::NonZeroU16,
    time::Duration,
};

use crate::{ParamErr, launch::arguments::path::LaunchPath};

/// number value, range 0..600, default 300
///
/// `-freezeCheck` overrides time in seconds to forcefully crash on application freeze or
/// completely disable detection.
///
/// Workbench has default time set to 1 minute and will only generate minidump without crashing.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum FreezeCheck {
    Disabled,
    After(NonZeroU16),
}

impl FreezeCheck {
    pub const MAX_SECONDS: u16 = 600;
    pub const DEFAULT: Self = Self::After(NonZeroU16::new(300).expect("three hundred is not zero"));

    #[must_use]
    #[expect(
        clippy::as_conversions,
        reason = "widening a u16 second count to u64 is lossless"
    )]
    pub const fn wait(self) -> Option<Duration> {
        match self {
            Self::Disabled => None,
            Self::After(seconds) => Some(Duration::from_secs(seconds.get() as u64)),
        }
    }
}

impl Default for FreezeCheck {
    fn default() -> Self {
        Self::DEFAULT
    }
}

impl From<FreezeCheck> for u16 {
    fn from(check: FreezeCheck) -> Self {
        match check {
            FreezeCheck::Disabled => 0,
            FreezeCheck::After(seconds) => seconds.get(),
        }
    }
}

impl TryFrom<u16> for FreezeCheck {
    type Error = ParamErr<u16>;

    fn try_from(seconds: u16) -> Result<Self, Self::Error> {
        if seconds > Self::MAX_SECONDS {
            return Err(ParamErr::new(
                "-freezeCheck",
                seconds,
                "expected a time in seconds between 0 and 600",
            ));
        }
        Ok(NonZeroU16::new(seconds).map_or(Self::Disabled, Self::After))
    }
}

impl Display for FreezeCheck {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        write!(formatter, "{}", u16::from(*self))
    }
}

/// string value, default minidump (workbench) or crash
///
/// `-freezeCheckMode` overrides behavior which should happen when freeze is detected.
///
/// - `crash` - force crashes the application
/// - `minidump` - silently generates minidump and keeps application running until it unfreezes
///   or is terminated by user
/// - `kill` - will force kill the application - is more reliable than crash but does not provide
///   any data about the freeze
///
/// Option `minidump` is supported only on Windows.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum FreezeCheckMode {
    Crash,
    Minidump,
    Kill,
}

impl FreezeCheckMode {
    pub const ALL: [Self; 3] = [Self::Crash, Self::Minidump, Self::Kill];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::Crash => "crash",
            Self::Minidump => "minidump",
            Self::Kill => "kill",
        }
    }
}

impl Display for FreezeCheckMode {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for FreezeCheckMode {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Self::ALL
            .into_iter()
            .find(|mode| mode.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-freezeCheckMode",
                    raw,
                    "expected one of `crash`, `minidump`, `kill`",
                )
            })
    }
}

/// `-minidump` allows minidump generation to include additional data; possible values:
///
/// - `normal`: `MiniDumpNormal`
/// - `dataSegs`: `MiniDumpWithDataSegs`
/// - `fullMemory`: `MiniDumpWithFullMemory`
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum Minidump {
    Normal,
    DataSegs,
    FullMemory,
}

impl Minidump {
    pub const ALL: [Self; 3] = [Self::Normal, Self::DataSegs, Self::FullMemory];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::Normal => "normal",
            Self::DataSegs => "dataSegs",
            Self::FullMemory => "fullMemory",
        }
    }
}

impl Display for Minidump {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for Minidump {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Self::ALL
            .into_iter()
            .find(|value| value.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-minidump",
                    raw,
                    "expected one of `normal`, `dataSegs`, `fullMemory`",
                )
            })
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-diagMenu` overrides where diagnostic menu saved settings are stored.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct DiagMenu(pub LaunchPath);

impl TryFrom<String> for DiagMenu {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-diagMenu", raw).map(Self)
    }
}
