//! Workbench NET API client
//! ========================
//!
//! Separates client construction, call orchestration, protocol validation,
//! and framed transport. [`WbClient`] owns connection settings and
//! surfaces the shared UI Automation service through `WbClient::uia`;
//! [`CallErr`] composes the module-owned [`ProtocolErr`] and
//! [`TransportErr`] failure types.

mod call;
mod initialization;
mod protocol;
mod transport;
mod wire;

pub use call::CallErr;
pub use initialization::WbClient;
pub use protocol::{NetApiStatus, ProtocolErr};
pub use transport::{TransportErr, WirePhase};
pub use wire::{IntBool, PresentValue};
