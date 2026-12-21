//! ping - Closed connector liveness command
//! ========================================
//!
//! Defines the smallest command that crosses the real transport. A ping
//! carries a caller challenge and returns that challenge together with the
//! connector role and the Enforce update tick on which it executed.

use std::{error::Error, fmt};

use serde::Deserialize;
use serde_json::json;

use crate::protocol::{
    ConnectorRole, MAX_ENFORCE_INTEGER, MethodName, NamedParams, ProtocolErr, RequestId,
    RpcMessage, RpcRequest,
};

/// Method name of the transport liveness command.
pub const PING_METHOD: &str = "connector.ping";
/// Parameter and result schema accepted by this implementation.
pub const PING_SCHEMA_VERSION: u64 = 1;
/// Maximum bytes in a ping challenge.
pub const MAX_PING_CHALLENGE_BYTES: usize = 64;

/// Transport- and log-safe caller token echoed by a ping response.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PingChallenge(String);

impl PingChallenge {
    /// Validates a challenge token.
    pub fn new(value: String) -> Result<Self, PingErr> {
        if value.is_empty() {
            return Err(PingErr::InvalidChallenge("must not be empty"));
        }
        if value.len() > MAX_PING_CHALLENGE_BYTES {
            return Err(PingErr::ChallengeTooLong {
                actual: value.len(),
                maximum: MAX_PING_CHALLENGE_BYTES,
            });
        }
        if value.bytes().any(|byte| {
            !byte.is_ascii_lowercase() && !byte.is_ascii_digit() && !matches!(byte, b'-' | b'_')
        }) {
            return Err(PingErr::InvalidChallenge(
                "must contain only lowercase transport-safe ASCII",
            ));
        }
        Ok(Self(value))
    }

    /// Returns the validated challenge.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

/// Builds a closed `connector.ping` request.
pub fn request(id: RequestId, challenge: &PingChallenge) -> Result<RpcRequest, PingErr> {
    let params = NamedParams::from_json(json!({
        "schema_version": PING_SCHEMA_VERSION,
        "challenge": challenge.as_str(),
    }))
    .map_err(PingErr::Protocol)?;
    let method = MethodName::new(PING_METHOD.to_owned()).map_err(PingErr::Protocol)?;
    Ok(RpcRequest::new(id, method, params))
}

/// Validated result of one game-update-path ping execution.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PingResult {
    challenge: PingChallenge,
    role: ConnectorRole,
    update_tick: u32,
}

impl PingResult {
    /// Echoed caller challenge.
    #[must_use]
    pub const fn challenge(&self) -> &PingChallenge {
        &self.challenge
    }

    /// Role of the connector that executed the command.
    #[must_use]
    pub const fn role(&self) -> ConnectorRole {
        self.role
    }

    /// Enforce tick count captured on the command execution path.
    #[must_use]
    pub const fn update_tick(&self) -> u32 {
        self.update_tick
    }
}

/// Validates that a terminal message completes the expected ping exactly.
pub fn validate_response(
    message: &RpcMessage,
    expected_id: &RequestId,
    expected_challenge: &PingChallenge,
) -> Result<PingResult, PingErr> {
    match message {
        RpcMessage::Success(success) => {
            if success.id() != expected_id {
                return Err(PingErr::ResponseIdMismatch {
                    expected: expected_id.as_str().to_owned(),
                    received: success.id().as_str().to_owned(),
                });
            }
            let wire: WirePingResult = serde_json::from_value(success.result().as_json().clone())
                .map_err(PingErr::ResultJson)?;
            if wire.schema_version != PING_SCHEMA_VERSION {
                return Err(PingErr::UnsupportedResultSchema {
                    received: wire.schema_version,
                });
            }
            if wire.update_tick > MAX_ENFORCE_INTEGER {
                return Err(PingErr::UpdateTickOutOfRange {
                    received: wire.update_tick,
                });
            }
            let update_tick =
                u32::try_from(wire.update_tick).map_err(|_| PingErr::UpdateTickOutOfRange {
                    received: wire.update_tick,
                })?;
            let challenge = PingChallenge::new(wire.challenge)?;
            if &challenge != expected_challenge {
                return Err(PingErr::ChallengeMismatch {
                    expected: expected_challenge.as_str().to_owned(),
                    received: challenge.as_str().to_owned(),
                });
            }
            Ok(PingResult {
                challenge,
                role: wire.role,
                update_tick,
            })
        }
        RpcMessage::Failure(failure) => {
            if failure.id() != expected_id {
                return Err(PingErr::ResponseIdMismatch {
                    expected: expected_id.as_str().to_owned(),
                    received: failure.id().as_str().to_owned(),
                });
            }
            Err(PingErr::Remote {
                code: failure.error().code(),
                message: failure.error().message().to_owned(),
            })
        }
        RpcMessage::Request(_) | RpcMessage::Notification(_) => Err(PingErr::NotTerminal),
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WirePingResult {
    schema_version: u64,
    challenge: String,
    role: ConnectorRole,
    update_tick: u64,
}

/// Invalid ping request or terminal response.
#[derive(Debug)]
pub enum PingErr {
    /// Challenge grammar is invalid.
    InvalidChallenge(&'static str),
    /// Challenge exceeds its explicit bound.
    ChallengeTooLong {
        /// Actual UTF-8 bytes.
        actual: usize,
        /// Maximum UTF-8 bytes.
        maximum: usize,
    },
    /// Building the outer request violated a protocol primitive.
    Protocol(ProtocolErr),
    /// Success result is malformed or has unknown fields.
    ResultJson(serde_json::Error),
    /// Result schema is not supported.
    UnsupportedResultSchema {
        /// Transported schema.
        received: u64,
    },
    /// A result tick exceeds the Enforce integer range.
    UpdateTickOutOfRange {
        /// Transported tick.
        received: u64,
    },
    /// Terminal response completes another request.
    ResponseIdMismatch {
        /// Expected ID.
        expected: String,
        /// Transported ID.
        received: String,
    },
    /// Connector did not echo the original challenge.
    ChallengeMismatch {
        /// Sent challenge.
        expected: String,
        /// Returned challenge.
        received: String,
    },
    /// Connector returned a terminal JSON-RPC failure.
    Remote {
        /// Project error code.
        code: i32,
        /// Project error message.
        message: String,
    },
    /// Message is a request or notification, not a terminal response.
    NotTerminal,
}

impl fmt::Display for PingErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidChallenge(reason) => write!(formatter, "ping challenge {reason}"),
            Self::ChallengeTooLong { actual, maximum } => write!(
                formatter,
                "ping challenge is {actual} bytes; maximum is {maximum} bytes"
            ),
            Self::Protocol(source) => source.fmt(formatter),
            Self::ResultJson(source) => {
                write!(formatter, "invalid connector.ping result: {source}")
            }
            Self::UnsupportedResultSchema { received } => write!(
                formatter,
                "unsupported connector.ping result schema {received}; expected {PING_SCHEMA_VERSION}"
            ),
            Self::UpdateTickOutOfRange { received } => write!(
                formatter,
                "connector.ping update tick {received} exceeds the Enforce integer range"
            ),
            Self::ResponseIdMismatch { expected, received } => write!(
                formatter,
                "ping response id {received:?} does not match request id {expected:?}"
            ),
            Self::ChallengeMismatch { expected, received } => write!(
                formatter,
                "ping response challenge {received:?} does not match {expected:?}"
            ),
            Self::Remote { code, message } => {
                write!(formatter, "connector.ping failed with {code}: {message}")
            }
            Self::NotTerminal => formatter.write_str("connector.ping response is not terminal"),
        }
    }
}

impl Error for PingErr {
    fn source(&self) -> Option<&(dyn Error + 'static)> {
        match self {
            Self::Protocol(source) => Some(source),
            Self::ResultJson(source) => Some(source),
            Self::InvalidChallenge(_)
            | Self::ChallengeTooLong { .. }
            | Self::UnsupportedResultSchema { .. }
            | Self::UpdateTickOutOfRange { .. }
            | Self::ResponseIdMismatch { .. }
            | Self::ChallengeMismatch { .. }
            | Self::Remote { .. }
            | Self::NotTerminal => None,
        }
    }
}
