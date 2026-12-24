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
//! # Connect to the game
//!
//! Load the bundled `addon/DuctReforgerConnector.gproj` in your project.
//! Bind [`http::HttpSidecar`] before starting Reforger and pass its port
//! as `-ductConnectorPort <port>`. Keep the sidecar alive. The add-on
//! registers when the game mode starts. Until it registers,
//! [`http::HttpSidecar::current_session`] returns `Ok(None)`.
//!
//! # Send a first ping
//!
//! Once you have a `session`, queue a ping. The game caches recent replies
//! by request ID, so give each new request a fresh ID within the session.
//!
//! ```no_run
//! use enfusion_connector::{ping, protocol::RequestId};
//!
//! # use enfusion_connector::http::HttpSession;
//! # fn first_ping(session: &HttpSession) -> Result<(), Box<dyn std::error::Error>> {
//! let id = RequestId::new("ping-1".into())?;
//! let challenge = ping::PingChallenge::new("ready".into())?;
//! session.send_request(ping::request(id.clone(), &challenge)?)?;
//! # Ok(())
//! # }
//! ```
//!
//! Drain [`http::HttpSession::poll`] until your deadline. Notifications
//! can arrive before the reply. For the success or failure matching `id`,
//! call [`ping::validate_response`] with `record.rpc()`, `&id` and `&challenge`.

#![warn(missing_docs)]

pub mod http;
pub mod ping;
pub mod protocol;

/// Enforce uploader embedded by hosts that supply their own managed add-on.
pub const TRANSFER_SCRIPT: &str = include_str!("../addon/Scripts/Game/DTC_Transfer.c");
