//! Workbench NET API calls
//! =======================
//!
//! This module orchestrates request encoding, transport, envelope
//! validation, and final JSON deserialization without assigning
//! endpoint-specific meaning to fields inside a handler payload. Only a
//! client that carries a proven Workbench identity dispatches.

use std::time::Duration;

use serde::{Serialize, de::DeserializeOwned};
use serde_json::Value;
use tokio::sync::oneshot;

use crate::{EndpointIdentityErr, workbench::dispatch::DispatchIdentity};

use super::{
    initialization::WbClient,
    protocol::{EncodedRequest, NetApiEnvelope, ProtocolErr},
    transport::{Transport, TransportErr},
};

impl WbClient {
    /// Low-level call that returns the handler payload as generic JSON.
    ///
    /// `params` must serialize to an object. Unit and `null` are treated as
    /// the empty object; scalar and array payloads are rejected before a
    /// connection is opened. `APIFunc` is reserved and inserted by the
    /// client after validation.
    ///
    /// This method validates only the outer NET API dispatcher envelope.
    /// Handler-level fields such as `status`, `code`, or `message` retain
    /// their endpoint-specific meaning and are returned unchanged.
    ///
    /// Connecting and exchanging the request/reply are timed independently,
    /// each against the selected budget. Pass `None` for the default or
    /// `Some(duration)` to override both stage budgets for this call.
    pub(crate) async fn call_raw<P: Serialize>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
    ) -> Result<Value, CallErr> {
        self.raw_payload(api_func, params, timeout_budget, None)
            .await
    }

    /// A raw call for the fixtures of a live test.
    #[cfg(feature = "test-fixtures")]
    pub async fn fixture_call<P: Serialize>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
    ) -> Result<Value, CallErr> {
        self.call_raw(api_func, params, timeout_budget).await
    }

    /// Signal when the complete request was flushed, independently of its reply.
    pub(crate) async fn call_raw_with_flush<P: Serialize>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
        flushed: oneshot::Sender<()>,
    ) -> Result<Value, CallErr> {
        self.raw_payload(api_func, params, timeout_budget, Some(flushed))
            .await
    }

    async fn raw_payload<P: Serialize>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
        flushed: Option<oneshot::Sender<()>>,
    ) -> Result<Value, CallErr> {
        let payload = self
            .handler_payload(api_func, params, timeout_budget, flushed)
            .await?;
        serde_json::from_str(&payload).map_err(|source| CallErr::Deserialize {
            api_func: api_func.to_string(),
            source,
        })
    }

    /// Calls an endpoint and deserializes its handler payload into `R`.
    ///
    /// This is the typed counterpart to [`Self::call_raw`]. It does not
    /// interpret endpoint-specific status fields; typed endpoint wrappers own
    /// that policy after deserializing their wire response.
    pub(crate) async fn call<P: Serialize, R: DeserializeOwned>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
    ) -> Result<R, CallErr> {
        let payload = self
            .handler_payload(api_func, params, timeout_budget, None)
            .await?;
        serde_json::from_str(&payload).map_err(|source| CallErr::Deserialize {
            api_func: api_func.to_string(),
            source,
        })
    }

    async fn handler_payload<P: Serialize>(
        &self,
        api_func: &str,
        params: P,
        timeout_budget: Option<Duration>,
        flushed: Option<oneshot::Sender<()>>,
    ) -> Result<Box<str>, CallErr> {
        let request = EncodedRequest::encode(api_func, params)?;
        let dispatch = self.dispatch_identity();
        // A live test's fixtures also call a Workbench they did not inspect.
        if dispatch.is_none() && !cfg!(feature = "test-fixtures") {
            return Err(CallErr::Unproven);
        }
        if let Some(identity) = dispatch {
            identity
                .verify_endpoint(self)
                .map_err(|source| CallErr::EndpointIdentityBefore { source })?;
        }
        let transport = Transport::new(self.socket_addr(), self.client_id(), timeout_budget);
        let result = match transport.connect(&request).await {
            Ok(stream) => {
                if let Some(identity) = dispatch {
                    identity
                        .verify_connected_peer(self, &stream)
                        .map_err(|source| CallErr::EndpointIdentityBefore { source })?;
                }
                transport
                    .exchange(stream, &request, flushed, || {
                        dispatch.is_some_and(DispatchIdentity::exited)
                    })
                    .await
                    .map_err(CallErr::from)
                    .and_then(|raw| {
                        NetApiEnvelope::parse(api_func, raw)
                            .map(NetApiEnvelope::into_payload)
                            .map_err(Into::into)
                    })
            }
            Err(error) => Err(error.into()),
        };

        if let Some(identity) = dispatch
            && let Err(source) = identity.verify_endpoint(self)
        {
            return Err(CallErr::EndpointIdentityAfter {
                source,
                call_error: result.err().map(Box::new),
            });
        }
        result
    }
}

/// Failure to complete or interpret one Workbench endpoint call.
///
/// Protocol and transport retain their owning error types. This call-level
/// error adds typed JSON decoding and endpoint semantic failures while
/// preserving dispatch and outcome uncertainty across all three layers.
#[derive(Debug, thiserror::Error)]
pub enum CallErr {
    #[error("a call requires a Workbench proven by inspection or by its retained launch")]
    Unproven,

    #[error("endpoint identity could not be proven immediately before dispatch: {source}")]
    EndpointIdentityBefore {
        #[source]
        source: EndpointIdentityErr,
    },

    #[error(
        "endpoint identity could not be proven immediately after dispatch: {source}; prior call failure: {call_error:?}"
    )]
    EndpointIdentityAfter {
        #[source]
        source: EndpointIdentityErr,
        call_error: Option<Box<Self>>,
    },

    #[error(transparent)]
    Protocol(#[from] ProtocolErr),

    #[error(transparent)]
    Transport(#[from] TransportErr),

    /// The handler payload was valid UTF-8 but not the expected JSON shape.
    #[error("failed to parse response payload for '{api_func}': {source}")]
    Deserialize {
        api_func: String,
        #[source]
        source: serde_json::Error,
    },

    /// The endpoint explicitly reported that the requested operation failed.
    #[error("Workbench rejected '{api_func}': {message}")]
    Rejected {
        api_func: String,
        message: String,
        code: Option<String>,
    },

    /// A reply arrived but its endpoint-level verdict was missing or unknown.
    #[error("Workbench returned an invalid handler response for '{api_func}': {reason}")]
    InvalidHandlerResponse { api_func: String, reason: String },
}

impl CallErr {
    /// Whether it is unknown if the complete request reached the handler.
    #[must_use]
    pub fn dispatch_uncertain(&self) -> bool {
        match self {
            Self::EndpointIdentityAfter { call_error, .. } => {
                call_error.as_deref().is_some_and(Self::dispatch_uncertain)
            }
            Self::Transport(source) => source.dispatch_uncertain(),
            Self::Unproven
            | Self::EndpointIdentityBefore { .. }
            | Self::Protocol(_)
            | Self::Deserialize { .. }
            | Self::Rejected { .. }
            | Self::InvalidHandlerResponse { .. } => false,
        }
    }

    /// Whether a mutating handler may have changed remote state despite this
    /// failure.
    #[must_use]
    pub fn outcome_uncertain(&self) -> bool {
        match self {
            Self::EndpointIdentityAfter { call_error, .. } => {
                call_error.as_deref().is_none_or(Self::outcome_uncertain)
            }
            Self::Protocol(source) => source.outcome_uncertain(),
            Self::Transport(source) => source.outcome_uncertain(),
            Self::Deserialize { .. } | Self::InvalidHandlerResponse { .. } => true,
            Self::Unproven | Self::EndpointIdentityBefore { .. } | Self::Rejected { .. } => false,
        }
    }
}
