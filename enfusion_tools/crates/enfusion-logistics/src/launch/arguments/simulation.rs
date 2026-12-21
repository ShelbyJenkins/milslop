use std::num::{NonZeroU16, NonZeroU32};

use nonempty::NonEmpty;

use crate::{ParamErr, launch::arguments::value::ListName};

/// `-aiLimit` sets the top limit of AIs. No systems will be able to spawn any AIs when this
/// ceiling is reached (through `aiWorld.CanAICharacterBeAdded()`).
///
/// A value less than or equal to zero simply disables any possible AI.
///
/// This parameter applies to both hosted and singleplayer scenarios; while it can save
/// performance, it can also break the experience!
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct AiCeiling(NonZeroU32);

impl AiCeiling {
    /// Largest positive value the engine's signed command-line field can
    /// represent.
    pub const MAX: u32 = 2_147_483_647;

    /// Validate a positive AI ceiling that can be emitted without changing
    /// its value.
    pub const fn new(ceiling: u32) -> Result<Self, ParamErr<u32>> {
        let Some(ceiling) = NonZeroU32::new(ceiling) else {
            return Err(ParamErr::new(
                "-aiLimit",
                0,
                "expected a positive AI ceiling no greater than 2147483647",
            ));
        };
        if ceiling.get() > Self::MAX {
            return Err(ParamErr::new(
                "-aiLimit",
                ceiling.get(),
                "expected a positive AI ceiling no greater than 2147483647",
            ));
        }
        Ok(Self(ceiling))
    }

    /// Return the validated positive ceiling.
    #[must_use]
    pub const fn get(self) -> u32 {
        self.0.get()
    }
}

impl TryFrom<u32> for AiCeiling {
    type Error = ParamErr<u32>;

    fn try_from(ceiling: u32) -> Result<Self, Self::Error> {
        Self::new(ceiling)
    }
}

/// Whether AI spawning is disabled or bounded by a validated positive
/// ceiling.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum AiLimit {
    Disabled,
    Ceiling(AiCeiling),
}

impl AiLimit {
    #[must_use]
    pub const fn ceiling(self) -> Option<AiCeiling> {
        match self {
            Self::Disabled => None,
            Self::Ceiling(ceiling) => Some(ceiling),
        }
    }
}

impl From<AiLimit> for i32 {
    #[expect(
        clippy::expect_used,
        reason = "AiCeiling construction proves the stored value is no greater than i32::MAX"
    )]
    fn from(limit: AiLimit) -> Self {
        match limit {
            AiLimit::Disabled => 0,
            AiLimit::Ceiling(ceiling) => {
                Self::try_from(ceiling.get()).expect("AiCeiling is bounded by i32::MAX")
            }
        }
    }
}

impl From<i32> for AiLimit {
    fn from(limit: i32) -> Self {
        let Ok(limit) = u32::try_from(limit) else {
            return Self::Disabled;
        };
        AiCeiling::new(limit).map_or(Self::Disabled, Self::Ceiling)
    }
}

/// number value, default: 4
///
/// `-aiPartialSim` sets in how many batches all simulable AIs will divided and processed.
///
/// e.g: 150 AIs, 100 simulable AIs (100 in LOD0, 50 in LOD 10), these 100 AIs divided by 4 will
/// make four batches of 25 AIs each.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct AiPartialSim(pub NonZeroU16);

impl AiPartialSim {
    pub const DEFAULT: Self = Self(NonZeroU16::new(4).expect("four is not zero"));
}

impl Default for AiPartialSim {
    fn default() -> Self {
        Self::DEFAULT
    }
}

/// `-disableNavmeshStreaming` disables navmesh streaming on all navmesh worlds.
///
/// 1.2.0 added navmesh projects list support (`BTRlike` for vehicles, `Soldiers` for
/// characters), separated by commas.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum DisableNavmeshStreaming {
    All,
    Projects(NonEmpty<ListName>),
}

impl TryFrom<Option<Vec<String>>> for DisableNavmeshStreaming {
    type Error = ParamErr<String>;

    fn try_from(projects: Option<Vec<String>>) -> Result<Self, Self::Error> {
        let Some(projects) = projects else {
            return Ok(Self::All);
        };
        let mut projects = projects.into_iter();
        let Some(head) = projects.next() else {
            return Err(ParamErr::new(
                "-disableNavmeshStreaming",
                String::new(),
                "the navmesh project list is empty; omit it to disable streaming on all worlds",
            ));
        };
        let head = ListName::parse("-disableNavmeshStreaming", head)?;
        let tail = projects
            .map(|project| ListName::parse("-disableNavmeshStreaming", project))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(Self::Projects(NonEmpty { head, tail }))
    }
}

/// alias: tdmf
///
/// `-autodeployFaction` overrides respawn faction (e.g US, USSR, FIA etc).
///
/// This parameter only works on diag exe!
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AutodeployFaction(pub ListName);

impl TryFrom<String> for AutodeployFaction {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-autodeployFaction", raw).map(Self)
    }
}

/// alias: tdml
///
/// This parameter only works on diag exe!
///
/// `-autodeployLoadout` overrides respawn role (using role name from scenario's `LoadoutManager`).
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AutodeployLoadout(pub ListName);

impl TryFrom<String> for AutodeployLoadout {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-autodeployLoadout", raw).map(Self)
    }
}

/// `-jobsysShortWorkerCount` sets the number of threads working on short jobs (jobs that must
/// finish in one update loop).
///
/// Value is limited to the number of CPUs or 16, whichever is the lowest.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct JobsysShortWorkerCount(pub NonZeroU16);

/// number value, range 1..CPUCount, default `jobsysShortWorkerCount / 2`
///
/// `-jobsysLongWorkerCount` sets the number of threads working on long jobs (jobs that can span
/// multiple iterations of update loop).
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct JobsysLongWorkerCount(pub NonZeroU16);
