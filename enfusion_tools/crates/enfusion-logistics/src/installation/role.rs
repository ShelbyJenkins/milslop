//! enfusion-logistics - Engine executable roles
//! ===================================
//!
//! The shared role vocabulary used by installation discovery, launch
//! planning, execution policy, diagnostics, and wire reports.

use std::fmt::{self, Display, Formatter};

/// Which Reforger executable role an operation addresses.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum EngineRole {
    /// The Arma Reforger game client.
    Game,
    /// The Arma Reforger dedicated server.
    Dedicated,
    /// The Enfusion Workbench.
    Workbench,
}

impl Display for EngineRole {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(match self {
            Self::Game => "Arma Reforger game",
            Self::Dedicated => "Arma Reforger dedicated server",
            Self::Workbench => "Enfusion Workbench",
        })
    }
}
