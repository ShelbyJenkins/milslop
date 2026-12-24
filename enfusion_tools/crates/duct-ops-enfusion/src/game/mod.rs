//! Launch, control and stop managed Reforger games.

#[cfg(windows)]
mod retail;
mod script;
mod start;
mod stop;

use enfusion_logistics::GameProcessKind;

#[cfg(windows)]
pub use retail::Retail;
pub use script::{Execution, Script};
pub use start::{GameProject, LaunchMode, ServerAddress, Started};
pub use stop::{Outcome, Stopped};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum GameRole {
    Standalone,
    Join,
    ListenServer,
    Dedicated,
}

impl GameRole {
    #[must_use]
    pub const fn kind(self) -> GameProcessKind {
        match self {
            Self::Dedicated => GameProcessKind::DedicatedServer,
            Self::Standalone | Self::Join | Self::ListenServer => GameProcessKind::Client,
        }
    }

    #[must_use]
    pub const fn command(self) -> &'static str {
        match self {
            Self::Standalone => "standalone",
            Self::Join => "join",
            Self::ListenServer => "listen-server",
            Self::Dedicated => "dedicated",
        }
    }
}
