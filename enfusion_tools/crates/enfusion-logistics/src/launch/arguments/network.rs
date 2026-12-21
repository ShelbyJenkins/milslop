use std::{
    fmt::{self, Display, Formatter},
    net::IpAddr,
    num::{NonZeroU16, NonZeroU64},
    time::Duration,
};

use crate::ParamErr;

/// These parameters apply to the Server executable.
///
/// `-a2sIpAddress` sets Steam Query Protocol's Bind IP address.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct A2sIpAddress(pub IpAddr);

/// These parameters apply to the Server executable.
///
/// `-a2sPort` sets Steam Query Protocol's Bind port.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct A2sPort(pub NonZeroU16);

/// These parameters apply to the Server executable.
///
/// `-bindIP` can be used to override both `gameHostBindAddress` and
/// `gameHostRegisterBindAddress` values present in server config.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct BindIp(pub IpAddr);

/// These parameters apply to the Server executable.
///
/// `-bindPort` can be used to override both `gameHostBindPort` and `gameHostRegisterBindPort`
/// values present in server config.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct BindPort(pub NonZeroU16);

/// These parameters apply to the Server executable.
///
/// number value, default 2
///
/// `-nds` Network Dynamic Simulation (nds) is a server feature that only streams in relevant
/// replicated entities for each client.
///
/// The provided value stands for diameter, or the number of cells which are being replicated.
///
/// To turn the feature off use `-nds 0`. A higher diameter will result in a bigger networked view
/// range, lower server performance.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum Nds {
    Disabled,
    Diameter(NonZeroU16),
}

impl Nds {
    pub const DEFAULT: Self = Self::Diameter(NonZeroU16::new(2).expect("two is not zero"));
}

impl Default for Nds {
    fn default() -> Self {
        Self::DEFAULT
    }
}

impl From<Nds> for u16 {
    fn from(nds: Nds) -> Self {
        match nds {
            Nds::Disabled => 0,
            Nds::Diameter(diameter) => diameter.get(),
        }
    }
}

impl From<u16> for Nds {
    fn from(diameter: u16) -> Self {
        NonZeroU16::new(diameter).map_or(Self::Disabled, Self::Diameter)
    }
}

impl Display for Nds {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        write!(formatter, "{}", u16::from(*self))
    }
}

/// These parameters apply to the Server executable.
///
/// `-nwkResolution` defines what resolution Spatial Map cells should be set at in a 100..1000m
/// range. Smaller resolution will result in less "pop-in" but lower networked view range.
///
/// For high view range use high resolution, but small diameter.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct NwkResolution(u16);

impl NwkResolution {
    pub const MIN: u16 = 100;
    pub const MAX: u16 = 1000;

    pub const fn new(metres: u16) -> Result<Self, ParamErr<u16>> {
        if metres < Self::MIN || metres > Self::MAX {
            return Err(ParamErr::new(
                "-nwkResolution",
                metres,
                "expected a Spatial Map cell resolution between 100 and 1000 metres",
            ));
        }
        Ok(Self(metres))
    }

    #[must_use]
    pub const fn get(self) -> u16 {
        self.0
    }
}

impl From<NwkResolution> for u16 {
    fn from(resolution: NwkResolution) -> Self {
        resolution.0
    }
}

impl TryFrom<u16> for NwkResolution {
    type Error = ParamErr<u16>;

    fn try_from(metres: u16) -> Result<Self, Self::Error> {
        Self::new(metres)
    }
}

/// These parameters apply to the Server executable.
///
/// `-rpl-timeout-ms` sets the client/server timeout's value, in milliseconds.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct RplTimeoutMs(pub NonZeroU64);

impl RplTimeoutMs {
    #[must_use]
    pub const fn duration(self) -> Duration {
        Duration::from_millis(self.0.get())
    }
}

/// number value, range 0..200, default 0
///
/// This parameter only works on diag exe!
///
/// `-rpl-vcons` sets the number of virtual connections.
#[derive(Clone, Copy, Debug, Default, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct RplVcons(u16);

impl RplVcons {
    pub const MAX: u16 = 200;

    pub const fn new(connections: u16) -> Result<Self, ParamErr<u16>> {
        if connections > Self::MAX {
            return Err(ParamErr::new(
                "-rpl-vcons",
                connections,
                "expected a number of virtual connections no greater than 200",
            ));
        }
        Ok(Self(connections))
    }

    #[must_use]
    pub const fn get(self) -> u16 {
        self.0
    }
}

impl From<RplVcons> for u16 {
    fn from(vcons: RplVcons) -> Self {
        vcons.0
    }
}

impl TryFrom<u16> for RplVcons {
    type Error = ParamErr<u16>;

    fn try_from(connections: u16) -> Result<Self, Self::Error> {
        Self::new(connections)
    }
}

/// These parameters apply to the Server executable.
///
/// `-staggeringBudget` defines how many stationary spatial map cells are allowed to be processed
/// in one tick in 1..10201 range. If not set it uses `-nds` diameter.
///
/// A lower number will limit how many cells the server has to process per tick, but increase the
/// time it takes for a client to have all relevant entities streamed in.
///
/// If the server experiences significant performance drops on spawning/teleporting then the
/// number is set too high, if the client experiences "pop-in" of replicated items then the
/// number is set too low.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct StaggeringBudget(u16);

impl StaggeringBudget {
    pub const MIN: u16 = 1;
    pub const MAX: u16 = 10_201;

    pub const fn new(cells: u16) -> Result<Self, ParamErr<u16>> {
        if cells < Self::MIN || cells > Self::MAX {
            return Err(ParamErr::new(
                "-staggeringBudget",
                cells,
                "expected a per-tick cell budget between 1 and 10201",
            ));
        }
        Ok(Self(cells))
    }

    #[must_use]
    pub const fn get(self) -> u16 {
        self.0
    }
}

impl From<StaggeringBudget> for u16 {
    fn from(budget: StaggeringBudget) -> Self {
        budget.0
    }
}

impl TryFrom<u16> for StaggeringBudget {
    type Error = ParamErr<u16>;

    fn try_from(cells: u16) -> Result<Self, Self::Error> {
        Self::new(cells)
    }
}

/// These parameters apply to the Server executable.
///
/// `-streamingBudget` is the global streaming budget that is equally distributed between all
/// connections.
///
/// To decrement the budget, it uses the replicated hierarchy size of each entity that needs to
/// be streamed in. It cannot go under 100 to prevent the system stalling.
///
/// A lower number will limit how many entities the server has to process per tick, but increase
/// the time it takes for a client to have that entity streamed in, if the server experiences
/// significant performance drops on spawning/teleporting then the number is set too high, if
/// the client experiences "pop-in" of replicated items then the number is set too low.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct StreamingBudget(u32);

impl StreamingBudget {
    pub const MIN: u32 = 100;

    pub const fn new(budget: u32) -> Result<Self, ParamErr<u32>> {
        if budget < Self::MIN {
            return Err(ParamErr::new(
                "-streamingBudget",
                budget,
                "expected a streaming budget of at least 100",
            ));
        }
        Ok(Self(budget))
    }

    #[must_use]
    pub const fn get(self) -> u32 {
        self.0
    }
}

impl From<StreamingBudget> for u32 {
    fn from(budget: StreamingBudget) -> Self {
        budget.0
    }
}

impl TryFrom<u32> for StreamingBudget {
    type Error = ParamErr<u32>;

    fn try_from(budget: u32) -> Result<Self, Self::Error> {
        Self::new(budget)
    }
}

/// These parameters apply to the Server executable.
///
/// number value, range 1..1000, default 100
///
/// `-streamsDelta` is a tool to limit the amount of streams being opened for a client.
///
/// If the difference between 'the number of streams the server has open' and 'the number of
/// streams the client has open' is larger than the NUMBER then the server will not open any more
/// streams this tick.
///
/// To be adjusted based on average client networking speed.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct StreamsDelta(u16);

impl StreamsDelta {
    pub const MIN: u16 = 1;
    pub const MAX: u16 = 1000;
    pub const DEFAULT: Self = Self(100);

    pub const fn new(streams: u16) -> Result<Self, ParamErr<u16>> {
        if streams < Self::MIN || streams > Self::MAX {
            return Err(ParamErr::new(
                "-streamsDelta",
                streams,
                "expected a stream difference between 1 and 1000",
            ));
        }
        Ok(Self(streams))
    }

    #[must_use]
    pub const fn get(self) -> u16 {
        self.0
    }
}

impl Default for StreamsDelta {
    fn default() -> Self {
        Self::DEFAULT
    }
}

impl From<StreamsDelta> for u16 {
    fn from(delta: StreamsDelta) -> Self {
        delta.0
    }
}

impl TryFrom<u16> for StreamsDelta {
    type Error = ParamErr<u16>;

    fn try_from(streams: u16) -> Result<Self, Self::Error> {
        Self::new(streams)
    }
}
