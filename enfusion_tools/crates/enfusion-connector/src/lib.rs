//! enfusion-connector - Loopback Reforger sidecar protocol
//! =======================================================
//!
//! Provides the strict, ephemeral data channel shared by an Arma Reforger
//! server or client and a native Rust sidecar on the same host. Reforger
//! initiates bounded HTTP exchanges with an IPv4-loopback Rust sidecar;
//! sessions, queues, acknowledgements, and duplicate tracking exist only in
//! memory.
//!
//! [`protocol`] owns the wire-level types and bounded record codec. The
//! sidecar calls methods that game add-ons register and advertise, and game
//! add-ons send named messages back. [`ping`] is the connector's own method.
//!
//! `DESIGN.md` is the crate charter.

#![warn(missing_docs)]

pub mod http;
pub mod ping;
pub mod protocol;

/// Enforce uploader embedded by hosts that supply their own managed add-on.
pub const TRANSFER_SCRIPT: &str = include_str!("../addon/Scripts/Game/DTC_Transfer.c");
