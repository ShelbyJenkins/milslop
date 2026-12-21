use std::{
    fmt::{self, Display, Formatter},
    net::{IpAddr, Ipv4Addr},
    num::NonZeroU16,
};

use crate::{ParamErr, launch::arguments::value::ListName};

/// `-scrDefine` allows to determine a script preprocessor definition. Multiple ones can be
/// chained using multiple `-scrDefine`.
///
/// This parameter also works for Client and Server executables.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ScrDefine(pub ListName);

impl TryFrom<String> for ScrDefine {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-scrDefine", raw).map(Self)
    }
}

/// `-VMErrorMode` sets script VM's error reporting mode; possible values are:
///
/// - `silent` - silently continues
/// - `log_only` - logs the error then continues
/// - `full` - shows the VME dialog, logs the error, then clicking "ignore" continues execution
/// - `fatal` - logs the error then exits the game
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum VmErrorMode {
    Silent,
    LogOnly,
    Full,
    Fatal,
}

impl VmErrorMode {
    pub const ALL: [Self; 4] = [Self::Silent, Self::LogOnly, Self::Full, Self::Fatal];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::Silent => "silent",
            Self::LogOnly => "log_only",
            Self::Full => "full",
            Self::Fatal => "fatal",
        }
    }
}

impl Display for VmErrorMode {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for VmErrorMode {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Self::ALL
            .into_iter()
            .find(|mode| mode.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-VMErrorMode",
                    raw,
                    "expected one of `silent`, `log_only`, `full`, `fatal`",
                )
            })
    }
}

/// string value, default localhost
///
/// `-debugger` sets the script debugger to a specific address.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct Debugger(pub IpAddr);

impl Debugger {
    pub const LOCALHOST: Self = Self(IpAddr::V4(Ipv4Addr::LOCALHOST));
}

impl Default for Debugger {
    fn default() -> Self {
        Self::LOCALHOST
    }
}

impl TryFrom<String> for Debugger {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        if raw.eq_ignore_ascii_case("localhost") {
            return Ok(Self::LOCALHOST);
        }
        let Ok(address) = raw.parse::<IpAddr>() else {
            return Err(ParamErr::new(
                "-debugger",
                raw,
                "expected an IP address, or `localhost`",
            ));
        };
        Ok(Self(address))
    }
}

/// number value, default 1000
///
/// `-debuggerPort` sets the script debugger to a specific port.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct DebuggerPort(pub NonZeroU16);

impl DebuggerPort {
    pub const DEFAULT: Self = Self(NonZeroU16::new(1000).expect("one thousand is not zero"));
}

impl Default for DebuggerPort {
    fn default() -> Self {
        Self::DEFAULT
    }
}
