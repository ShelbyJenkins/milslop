//! Workbench NET API protocol
//! ==========================
//!
//! Owns the JSON request boundary and the two-field response envelope. An
//! [`EncodedRequest`] proves that caller parameters formed an object and did
//! not claim the reserved `APIFunc` field. [`NetApiEnvelope`] proves that the
//! dispatcher returned `Ok` with a non-empty UTF-8 payload. Socket I/O remains
//! in the transport module.

use serde::Serialize;
use serde_json::{Map, Value};

/// Failures while forming a request or interpreting the dispatcher envelope.
#[derive(Debug, thiserror::Error)]
pub enum ProtocolErr {
    /// Params failed to serialize before any connection was opened.
    #[error("failed to serialize request params for '{api_func}': {source}")]
    Serialize {
        api_func: String,
        #[source]
        source: serde_json::Error,
    },

    /// NET API `JsonRPC` parameters must be an object. Unit and `null` are
    /// accepted as the empty object.
    #[error("request params for '{api_func}' must serialize to a JSON object or null, not {kind}")]
    RequestNotObject {
        api_func: String,
        kind: &'static str,
    },

    /// `APIFunc` is owned by the client so the function selected for
    /// diagnostics cannot diverge from the function sent on the wire.
    #[error("request params for '{api_func}' contain the reserved 'APIFunc' field")]
    ReservedApiFunc { api_func: String },

    /// The response carried a non-success dispatcher status. `status`
    /// preserves unknown values rather than treating them as success.
    #[error("Workbench NET API returned dispatcher status '{status}' for '{api_func}': {payload}")]
    EnvelopeStatus {
        api_func: String,
        status: NetApiStatus,
        payload: String,
    },

    /// A response field was not valid UTF-8.
    #[error("Workbench NET API response {field} for '{api_func}' was not valid UTF-8: {source}")]
    Utf8 {
        api_func: String,
        field: &'static str,
        #[source]
        source: std::string::FromUtf8Error,
    },

    /// A handler returned no JSON payload.
    #[error("Workbench returned an empty payload for '{api_func}' (handler produced no JSON)")]
    EmptyPayload { api_func: String },
}

impl ProtocolErr {
    /// Whether a mutating handler may have changed remote state despite this
    /// protocol failure.
    #[must_use]
    pub const fn outcome_uncertain(&self) -> bool {
        match self {
            Self::EnvelopeStatus {
                status: NetApiStatus::Unknown { .. },
                ..
            }
            | Self::Utf8 { .. }
            | Self::EmptyPayload { .. } => true,
            Self::Serialize { .. }
            | Self::RequestNotObject { .. }
            | Self::ReservedApiFunc { .. }
            | Self::EnvelopeStatus { .. } => false,
        }
    }
}

/// A complete JSON request body that is safe to hand to the transport.
#[derive(Debug)]
pub(super) struct EncodedRequest<'request> {
    api_func: &'request str,
    payload: Box<str>,
}

impl<'request> EncodedRequest<'request> {
    /// Validates and encodes one endpoint request before transport begins.
    pub(super) fn encode<P: Serialize>(
        api_func: &'request str,
        params: P,
    ) -> Result<Self, ProtocolErr> {
        let value = serde_json::to_value(params).map_err(|source| ProtocolErr::Serialize {
            api_func: api_func.to_string(),
            source,
        })?;

        let mut fields = match value {
            Value::Null => Map::new(),
            Value::Object(fields) => fields,
            value => {
                return Err(ProtocolErr::RequestNotObject {
                    api_func: api_func.to_string(),
                    kind: Self::value_kind(&value),
                });
            }
        };

        if fields.contains_key("APIFunc") {
            return Err(ProtocolErr::ReservedApiFunc {
                api_func: api_func.to_string(),
            });
        }
        fields.insert("APIFunc".to_string(), Value::String(api_func.to_string()));

        let payload = serde_json::to_string(&Value::Object(fields)).map_err(|source| {
            ProtocolErr::Serialize {
                api_func: api_func.to_string(),
                source,
            }
        })?;
        Ok(Self {
            api_func,
            payload: payload.into_boxed_str(),
        })
    }

    #[must_use]
    pub(super) const fn api_func(&self) -> &str {
        self.api_func
    }

    #[must_use]
    pub(super) fn payload(&self) -> &str {
        &self.payload
    }

    fn value_kind(value: &Value) -> &'static str {
        match value {
            Value::Null => "null",
            Value::Bool(_) => "a boolean",
            Value::Number(_) => "a number",
            Value::String(_) => "a string",
            Value::Array(_) => "an array",
            Value::Object(_) => "an object",
        }
    }
}

/// Raw length-prefixed response fields read by the transport.
#[derive(Debug)]
pub(super) struct RawEnvelope {
    status: Vec<u8>,
    payload: Vec<u8>,
}

impl RawEnvelope {
    #[must_use]
    pub(super) const fn new(status: Vec<u8>, payload: Vec<u8>) -> Self {
        Self { status, payload }
    }

    #[must_use]
    fn into_parts(self) -> (Vec<u8>, Vec<u8>) {
        (self.status, self.payload)
    }
}

/// A dispatcher-approved, non-empty handler payload.
#[derive(Debug)]
pub(super) struct NetApiEnvelope {
    payload: Box<str>,
}

impl NetApiEnvelope {
    /// Decodes UTF-8 and applies only the outer NET API dispatcher verdict.
    pub(super) fn parse(api_func: &str, raw: RawEnvelope) -> Result<Self, ProtocolErr> {
        let (status, payload) = raw.into_parts();
        let status = String::from_utf8(status).map_err(|source| ProtocolErr::Utf8 {
            api_func: api_func.to_string(),
            field: "status",
            source,
        })?;
        let payload = String::from_utf8(payload).map_err(|source| ProtocolErr::Utf8 {
            api_func: api_func.to_string(),
            field: "payload",
            source,
        })?;

        let status = NetApiStatus::from_wire(status);
        if status != NetApiStatus::Ok {
            return Err(ProtocolErr::EnvelopeStatus {
                api_func: api_func.to_string(),
                status,
                payload,
            });
        }
        if payload.trim().is_empty() {
            return Err(ProtocolErr::EmptyPayload {
                api_func: api_func.to_string(),
            });
        }

        Ok(Self {
            payload: payload.into_boxed_str(),
        })
    }

    #[must_use]
    pub(super) fn into_payload(self) -> Box<str> {
        self.payload
    }
}

/// Status carried in the first field of a Workbench NET API response.
///
/// This dispatcher-level verdict is distinct from a handler-level `status`
/// property inside the JSON payload. Unrecognized values remain available in
/// [`Self::Unknown`] so a Workbench update cannot silently become success.
#[non_exhaustive]
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum NetApiStatus {
    /// The dispatcher accepted the request and the payload contains the
    /// handler's response.
    Ok,
    /// No native or script handler is registered for the requested `APIFunc`.
    UndefinedApiFunc,
    /// A required request field was absent.
    MissingParameter { parameter: String },
    /// Script compilation failed while handling `ReloadScripts`.
    CompilationFailed,
    /// `ValidateScripts` received an unknown script configuration.
    UnknownConfiguration,
    /// A status introduced by a Workbench build this crate does not know yet.
    Unknown { value: String },
}

impl NetApiStatus {
    #[must_use]
    fn from_wire(value: String) -> Self {
        match value.as_str() {
            "Ok" => Self::Ok,
            "Undefined API func" => Self::UndefinedApiFunc,
            "Compilation failed" => Self::CompilationFailed,
            "unknown configuration" => Self::UnknownConfiguration,
            _ => {
                if let Some(rest) = value.strip_prefix("Parameter ")
                    && let Some(parameter) = rest.strip_suffix(" required")
                    && !parameter.is_empty()
                {
                    Self::MissingParameter {
                        parameter: parameter.to_string(),
                    }
                } else {
                    Self::Unknown { value }
                }
            }
        }
    }
}

impl std::fmt::Display for NetApiStatus {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Ok => formatter.write_str("Ok"),
            Self::UndefinedApiFunc => formatter.write_str("Undefined API func"),
            Self::MissingParameter { parameter } => {
                write!(formatter, "Parameter {parameter} required")
            }
            Self::CompilationFailed => formatter.write_str("Compilation failed"),
            Self::UnknownConfiguration => formatter.write_str("unknown configuration"),
            Self::Unknown { value } => formatter.write_str(value),
        }
    }
}
