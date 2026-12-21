//! protocol - Strict sidecar wire records
//! =======================================
//!
//! Defines the validated outer protocol shared by the Reforger connector
//! and its local Rust sidecar. [`Record`] parses and emits one bounded,
//! compact JSON record carried inside an HTTP exchange. [`SessionId`],
//! [`Sequence`], [`RequestId`], and [`NamedParams`] carry the invariants
//! established at that boundary.
//!
//! A decoded [`RpcRequest`] is structurally valid but is not executable.
//! The game runs it only through the handler registered for its method and
//! schema version, and that handler validates the remaining parameters.

use std::{
    error::Error,
    fmt,
    num::{NonZeroU32, NonZeroUsize},
    str::FromStr,
};

use serde::{Deserialize, Deserializer, Serialize, Serializer, de};
use serde_json::{Map, Value};

/// The only accepted outer protocol version.
pub const PROTOCOL_VERSION: u16 = 1;

/// Maximum UTF-8 byte length of a session ID.
pub const MAX_SESSION_ID_BYTES: usize = 64;

/// Largest integer the Enforce VM can represent exactly in the shared wire
/// protocol.
#[expect(
    clippy::as_conversions,
    reason = "lossless widening, and `u64::from` is not callable in a constant"
)]
pub const MAX_ENFORCE_INTEGER: u64 = i32::MAX as u64;

const JSON_RPC_VERSION: &str = "2.0";

/// Authority role of one registered game connector.
#[derive(Clone, Copy, Debug, Deserialize, Eq, Hash, PartialEq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum ConnectorRole {
    /// Dedicated-server authority.
    Server,
    /// Client-local authority.
    Client,
}

/// An opaque, transport-safe identifier for one live connector session.
///
/// IDs contain one through [`MAX_SESSION_ID_BYTES`] lowercase ASCII letters,
/// digits, hyphens, or underscores. The restricted alphabet keeps the token
/// identical across Rust, Enforce, JSON, logs, and case-insensitive hosts.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(transparent)]
pub struct SessionId(String);

impl SessionId {
    /// Validates a sidecar-generated session ID.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::EmptySessionId`],
    /// [`ProtocolErr::SessionIdTooLong`], or
    /// [`ProtocolErr::InvalidSessionIdByte`] when the value is not a legal
    /// transport token.
    pub fn new(value: String) -> Result<Self, ProtocolErr> {
        if value.is_empty() {
            return Err(ProtocolErr::EmptySessionId);
        }

        let actual = value.len();
        if actual > MAX_SESSION_ID_BYTES {
            return Err(ProtocolErr::SessionIdTooLong {
                actual,
                maximum: MAX_SESSION_ID_BYTES,
            });
        }

        if let Some((index, byte)) = value.bytes().enumerate().find(|(_, byte)| {
            !byte.is_ascii_lowercase() && !byte.is_ascii_digit() && !matches!(byte, b'-' | b'_')
        }) {
            return Err(ProtocolErr::InvalidSessionIdByte { index, byte });
        }

        Ok(Self(value))
    }

    /// Returns the validated token.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl FromStr for SessionId {
    type Err = ProtocolErr;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        Self::new(value.to_owned())
    }
}

impl TryFrom<String> for SessionId {
    type Error = ProtocolErr;

    fn try_from(value: String) -> Result<Self, Self::Error> {
        Self::new(value)
    }
}

impl fmt::Display for SessionId {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.as_str())
    }
}

/// A one-based sequence number within one direction of one session.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(transparent)]
pub struct Sequence(NonZeroU32);

impl Sequence {
    /// The first sequence in either direction of a new session.
    pub const FIRST: Self = Self(NonZeroU32::MIN);

    /// Validates a transported sequence number.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::ZeroSequence`] because zero is never part of a
    /// live session.
    pub fn new(value: u64) -> Result<Self, ProtocolErr> {
        if value == 0 {
            return Err(ProtocolErr::ZeroSequence);
        }
        if value > MAX_ENFORCE_INTEGER {
            return Err(ProtocolErr::SequenceOutOfRange {
                received: value,
                maximum: MAX_ENFORCE_INTEGER,
            });
        }

        let narrowed = u32::try_from(value).map_err(|_| ProtocolErr::SequenceOutOfRange {
            received: value,
            maximum: MAX_ENFORCE_INTEGER,
        })?;
        NonZeroU32::new(narrowed)
            .map(Self)
            .ok_or(ProtocolErr::ZeroSequence)
    }

    /// Returns the transported integer.
    #[must_use]
    pub fn get(self) -> u64 {
        u64::from(self.0.get())
    }

    /// Advances a writer to the next sequence.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::SequenceExhausted`] at the largest transported
    /// Enforce integer; the owning runtime must end the session rather than
    /// wrap or reuse a sequence.
    pub fn checked_next(self) -> Result<Self, ProtocolErr> {
        self.get()
            .checked_add(1)
            .filter(|next| *next <= MAX_ENFORCE_INTEGER)
            .and_then(|next| u32::try_from(next).ok())
            .and_then(NonZeroU32::new)
            .map(Self)
            .ok_or(ProtocolErr::SequenceExhausted)
    }
}

/// A non-empty JSON-RPC request identifier.
///
/// The record-size limit bounds its encoded length. Its contents otherwise
/// remain opaque so the original ID can be returned unchanged.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(transparent)]
pub struct RequestId(String);

impl RequestId {
    /// Validates a request ID.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::EmptyRequestId`] for an empty string.
    pub fn new(value: String) -> Result<Self, ProtocolErr> {
        if value.is_empty() {
            return Err(ProtocolErr::EmptyRequestId);
        }
        Ok(Self(value))
    }

    /// Returns the opaque identifier.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl FromStr for RequestId {
    type Err = ProtocolErr;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        Self::new(value.to_owned())
    }
}

impl TryFrom<String> for RequestId {
    type Error = ProtocolErr;

    fn try_from(value: String) -> Result<Self, Self::Error> {
        Self::new(value)
    }
}

impl fmt::Display for RequestId {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.as_str())
    }
}

/// A case-sensitive, namespaced JSON-RPC method name.
///
/// A legal value has at least two non-empty dot-separated segments. The
/// game's registered handlers, not this structural type, decide which exact
/// names are supported.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(transparent)]
pub struct MethodName(String);

impl MethodName {
    /// Validates a namespaced method name.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::EmptyMethodName`],
    /// [`ProtocolErr::UnnamespacedMethodName`], or
    /// [`ProtocolErr::EmptyMethodNameSegment`] when the namespace shape is
    /// invalid.
    pub fn new(value: String) -> Result<Self, ProtocolErr> {
        if value.is_empty() {
            return Err(ProtocolErr::EmptyMethodName);
        }
        if !value.contains('.') {
            return Err(ProtocolErr::UnnamespacedMethodName);
        }
        if value.split('.').any(str::is_empty) {
            return Err(ProtocolErr::EmptyMethodNameSegment);
        }
        Ok(Self(value))
    }

    /// Returns the case-sensitive method name.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl FromStr for MethodName {
    type Err = ProtocolErr;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        Self::new(value.to_owned())
    }
}

impl TryFrom<String> for MethodName {
    type Error = ProtocolErr;

    fn try_from(value: String) -> Result<Self, Self::Error> {
        Self::new(value)
    }
}

impl fmt::Display for MethodName {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.as_str())
    }
}

/// A positive parameter schema version.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct SchemaVersion(NonZeroU32);

impl SchemaVersion {
    /// Validates a parameter schema version.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::InvalidSchemaVersion`] for zero.
    pub fn new(value: u64) -> Result<Self, ProtocolErr> {
        if value == 0 || value > MAX_ENFORCE_INTEGER {
            return Err(ProtocolErr::InvalidSchemaVersion);
        }

        let narrowed = u32::try_from(value).map_err(|_| ProtocolErr::InvalidSchemaVersion)?;
        NonZeroU32::new(narrowed)
            .map(Self)
            .ok_or(ProtocolErr::InvalidSchemaVersion)
    }

    /// Returns the transported integer.
    #[must_use]
    pub fn get(self) -> u64 {
        u64::from(self.0.get())
    }
}

/// A validated named parameter object.
///
/// This type proves only that the JSON value is an object with a positive
/// integer `schema_version`. The method's handler validates the remaining
/// fields.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct NamedParams {
    fields: Map<String, Value>,
    schema_version: SchemaVersion,
}

impl NamedParams {
    /// Validates a generic JSON value as named parameters.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::ParamsNotObject`],
    /// [`ProtocolErr::MissingSchemaVersion`], or
    /// [`ProtocolErr::InvalidSchemaVersion`] when the outer shape is invalid.
    pub fn from_json(value: Value) -> Result<Self, ProtocolErr> {
        let Value::Object(fields) = value else {
            return Err(ProtocolErr::ParamsNotObject);
        };
        Self::from_fields(fields)
    }

    /// Returns the parameter schema version found at validation.
    #[must_use]
    pub const fn schema_version(&self) -> SchemaVersion {
        self.schema_version
    }

    /// Borrows the validated JSON object.
    #[must_use]
    pub const fn as_json_object(&self) -> &Map<String, Value> {
        &self.fields
    }

    /// Returns the validated JSON object.
    #[must_use]
    pub fn into_json(self) -> Value {
        Value::Object(self.fields)
    }

    fn from_fields(fields: Map<String, Value>) -> Result<Self, ProtocolErr> {
        let Some(raw_version) = fields.get("schema_version") else {
            return Err(ProtocolErr::MissingSchemaVersion);
        };
        let Some(raw_version) = raw_version.as_u64() else {
            return Err(ProtocolErr::InvalidSchemaVersion);
        };
        let schema_version = SchemaVersion::new(raw_version)?;
        Ok(Self {
            fields,
            schema_version,
        })
    }
}

impl Serialize for NamedParams {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        self.fields.serialize(serializer)
    }
}

/// Arbitrary JSON carried as a result or JSON-RPC error datum.
///
/// Method-specific code is responsible for converting this value to a
/// project-owned result or error type.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
#[serde(transparent)]
pub struct JsonPayload(Value);

impl JsonPayload {
    /// Wraps a JSON value for transport.
    #[must_use]
    pub const fn new(value: Value) -> Self {
        Self(value)
    }

    /// Borrows the transported JSON value.
    #[must_use]
    pub const fn as_json(&self) -> &Value {
        &self.0
    }

    /// Returns the transported JSON value.
    #[must_use]
    pub fn into_json(self) -> Value {
        self.0
    }
}

/// A structurally valid JSON-RPC request.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct RpcRequest {
    jsonrpc: JsonRpcVersion,
    id: RequestId,
    method: MethodName,
    params: NamedParams,
}

impl RpcRequest {
    /// Creates a request from validated components.
    #[must_use]
    pub const fn new(id: RequestId, method: MethodName, params: NamedParams) -> Self {
        Self {
            jsonrpc: JsonRpcVersion,
            id,
            method,
            params,
        }
    }

    /// Returns the request ID.
    #[must_use]
    pub const fn id(&self) -> &RequestId {
        &self.id
    }

    /// Returns the unclassified method name.
    #[must_use]
    pub const fn method(&self) -> &MethodName {
        &self.method
    }

    /// Returns the structurally validated parameters.
    #[must_use]
    pub const fn params(&self) -> &NamedParams {
        &self.params
    }
}

/// A structurally valid JSON-RPC notification: a named message that needs no
/// response.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct RpcNotification {
    jsonrpc: JsonRpcVersion,
    method: MethodName,
    params: NamedParams,
}

impl RpcNotification {
    /// Creates a notification from validated components.
    #[must_use]
    pub const fn new(method: MethodName, params: NamedParams) -> Self {
        Self {
            jsonrpc: JsonRpcVersion,
            method,
            params,
        }
    }

    /// Returns the message name.
    #[must_use]
    pub const fn method(&self) -> &MethodName {
        &self.method
    }

    /// Returns the structurally validated parameters.
    #[must_use]
    pub const fn params(&self) -> &NamedParams {
        &self.params
    }
}

/// A terminal JSON-RPC success response.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct RpcSuccess {
    jsonrpc: JsonRpcVersion,
    id: RequestId,
    result: JsonPayload,
}

impl RpcSuccess {
    /// Creates a terminal success response.
    #[must_use]
    pub const fn new(id: RequestId, result: JsonPayload) -> Self {
        Self {
            jsonrpc: JsonRpcVersion,
            id,
            result,
        }
    }

    /// Returns the request ID being completed.
    #[must_use]
    pub const fn id(&self) -> &RequestId {
        &self.id
    }

    /// Returns the method-specific result payload.
    #[must_use]
    pub const fn result(&self) -> &JsonPayload {
        &self.result
    }
}

/// A project-owned JSON-RPC error object.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct RpcErrorObject {
    code: i32,
    message: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    data: Option<JsonPayload>,
}

impl RpcErrorObject {
    /// Creates an error object with an optional structured datum.
    #[must_use]
    pub const fn new(code: i32, message: String, data: Option<JsonPayload>) -> Self {
        Self {
            code,
            message,
            data,
        }
    }

    /// Returns the project error code.
    #[must_use]
    pub const fn code(&self) -> i32 {
        self.code
    }

    /// Returns the human-readable error message.
    #[must_use]
    pub fn message(&self) -> &str {
        &self.message
    }

    /// Returns optional structured error data.
    #[must_use]
    pub const fn data(&self) -> Option<&JsonPayload> {
        self.data.as_ref()
    }
}

/// A terminal JSON-RPC error response.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct RpcFailure {
    jsonrpc: JsonRpcVersion,
    id: RequestId,
    error: RpcErrorObject,
}

impl RpcFailure {
    /// Creates a terminal error response.
    #[must_use]
    pub const fn new(id: RequestId, error: RpcErrorObject) -> Self {
        Self {
            jsonrpc: JsonRpcVersion,
            id,
            error,
        }
    }

    /// Returns the request ID being completed.
    #[must_use]
    pub const fn id(&self) -> &RequestId {
        &self.id
    }

    /// Returns the project-owned error object.
    #[must_use]
    pub const fn error(&self) -> &RpcErrorObject {
        &self.error
    }
}

/// One JSON-RPC object admitted by the outer protocol.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
#[serde(untagged)]
pub enum RpcMessage {
    /// Reliable work or an event that requires a terminal response.
    Request(RpcRequest),
    /// A named message that needs no response.
    Notification(RpcNotification),
    /// A terminal success response.
    Success(RpcSuccess),
    /// A terminal error response.
    Failure(RpcFailure),
}

/// One structurally validated sidecar transport record.
///
/// Decoding proves the outer protocol shape and primitive invariants. The
/// runtime must separately prove that the session is current, the sequence is
/// exactly next, and the method is legal for the connector role.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
pub struct Record {
    protocol_version: ProtocolVersion,
    session_id: SessionId,
    sequence: Sequence,
    rpc: RpcMessage,
}

impl Record {
    /// Creates a record from validated components.
    #[must_use]
    pub const fn new(session_id: SessionId, sequence: Sequence, rpc: RpcMessage) -> Self {
        Self {
            protocol_version: ProtocolVersion,
            session_id,
            sequence,
            rpc,
        }
    }

    /// Returns the session named by the record.
    #[must_use]
    pub const fn session_id(&self) -> &SessionId {
        &self.session_id
    }

    /// Returns this direction's sequence number.
    #[must_use]
    pub const fn sequence(&self) -> Sequence {
        self.sequence
    }

    /// Returns the structurally validated JSON-RPC object.
    #[must_use]
    pub const fn rpc(&self) -> &RpcMessage {
        &self.rpc
    }

    /// Encodes one compact JSON record after checking its byte length.
    ///
    /// # Errors
    ///
    /// Returns [`RecordEncodeErr::Json`] if serialization fails or
    /// [`RecordEncodeErr::TooLarge`] if the complete JSON object exceeds the
    /// negotiated limit.
    pub fn encode_json(&self, limit: RecordLimit) -> Result<EncodedRecord, RecordEncodeErr> {
        let encoded = serde_json::to_vec(self).map_err(RecordEncodeErr::Json)?;
        if encoded.len() > limit.get() {
            return Err(RecordEncodeErr::TooLarge {
                actual: encoded.len(),
                limit: limit.get(),
            });
        }
        Ok(EncodedRecord(encoded))
    }

    /// Decodes exactly one bounded JSON record.
    ///
    /// # Errors
    ///
    /// Returns [`RecordDecodeErr`] when size, JSON structure, or a protocol
    /// primitive is invalid.
    pub fn decode_json(encoded: &[u8], limit: RecordLimit) -> Result<Self, RecordDecodeErr> {
        if encoded.len() > limit.get() {
            return Err(RecordDecodeErr::TooLarge {
                actual: encoded.len(),
                limit: limit.get(),
            });
        }

        serde_json::from_slice(encoded).map_err(RecordDecodeErr::Json)
    }
}

impl<'de> Deserialize<'de> for Record {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        let wire = WireRecord::deserialize(deserializer)?;
        Self::try_from(wire).map_err(de::Error::custom)
    }
}

/// A positive maximum number of compact JSON bytes in one transport record.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct RecordLimit(NonZeroUsize);

impl RecordLimit {
    /// Validates a negotiated record limit.
    ///
    /// # Errors
    ///
    /// Returns [`ProtocolErr::ZeroRecordLimit`] for zero.
    pub fn new(maximum_json_bytes: usize) -> Result<Self, ProtocolErr> {
        NonZeroUsize::new(maximum_json_bytes)
            .map(Self)
            .ok_or(ProtocolErr::ZeroRecordLimit)
    }

    /// Returns the maximum compact JSON byte length.
    #[must_use]
    pub const fn get(self) -> usize {
        self.0.get()
    }
}

/// One compact, fully serialized, size-checked JSON record.
///
/// Values are constructed only by [`Record::encode_json`].
#[derive(Debug, Eq, PartialEq)]
pub struct EncodedRecord(Vec<u8>);

impl EncodedRecord {
    /// Borrows the complete JSON bytes.
    #[must_use]
    pub fn as_bytes(&self) -> &[u8] {
        &self.0
    }

    /// Returns the complete JSON bytes.
    #[must_use]
    pub fn into_bytes(self) -> Vec<u8> {
        self.0
    }
}

/// A protocol primitive or outer-shape refusal.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ProtocolErr {
    /// The outer protocol version is not supported.
    UnsupportedProtocolVersion {
        /// Version carried by the record.
        received: u64,
    },
    /// The nested JSON-RPC version is not `2.0`.
    InvalidJsonRpcVersion {
        /// Version string carried by the message.
        received: String,
    },
    /// A session ID is empty.
    EmptySessionId,
    /// A session ID exceeds the transport-token limit.
    SessionIdTooLong {
        /// Actual UTF-8 byte length.
        actual: usize,
        /// Maximum accepted UTF-8 byte length.
        maximum: usize,
    },
    /// A session ID contains a byte outside its ASCII token alphabet.
    InvalidSessionIdByte {
        /// Zero-based byte position.
        index: usize,
        /// Rejected byte.
        byte: u8,
    },
    /// Sequence zero is outside a live session.
    ZeroSequence,
    /// A sequence is larger than the Enforce VM can represent.
    SequenceOutOfRange {
        /// Transported sequence.
        received: u64,
        /// Largest accepted sequence.
        maximum: u64,
    },
    /// The sequence cannot advance without wrapping.
    SequenceExhausted,
    /// A request or response ID is empty.
    EmptyRequestId,
    /// A method name is empty.
    EmptyMethodName,
    /// A method name has no namespace separator.
    UnnamespacedMethodName,
    /// A method name has an empty namespace segment.
    EmptyMethodNameSegment,
    /// Parameters are not a named JSON object.
    ParamsNotObject,
    /// Parameters have no `schema_version` field.
    MissingSchemaVersion,
    /// The parameter schema version is not a positive JSON integer.
    InvalidSchemaVersion,
    /// A negotiated record limit is zero.
    ZeroRecordLimit,
}

impl fmt::Display for ProtocolErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::UnsupportedProtocolVersion { received } => write!(
                formatter,
                "unsupported protocol_version {received}; expected {PROTOCOL_VERSION}"
            ),
            Self::InvalidJsonRpcVersion { received } => write!(
                formatter,
                "invalid jsonrpc version {received:?}; expected {JSON_RPC_VERSION:?}"
            ),
            Self::EmptySessionId => formatter.write_str("session_id must not be empty"),
            Self::SessionIdTooLong { actual, maximum } => write!(
                formatter,
                "session_id is {actual} bytes; maximum is {maximum} bytes"
            ),
            Self::InvalidSessionIdByte { index, byte } => write!(
                formatter,
                "session_id byte 0x{byte:02x} at index {index} is not lowercase transport-safe ASCII"
            ),
            Self::ZeroSequence => formatter.write_str("sequence must start at one"),
            Self::SequenceOutOfRange { received, maximum } => write!(
                formatter,
                "sequence {received} exceeds the Enforce integer maximum {maximum}"
            ),
            Self::SequenceExhausted => {
                formatter.write_str("sequence exhausted; the session must end")
            }
            Self::EmptyRequestId => formatter.write_str("JSON-RPC id must not be empty"),
            Self::EmptyMethodName => formatter.write_str("JSON-RPC method must not be empty"),
            Self::UnnamespacedMethodName => {
                formatter.write_str("JSON-RPC method must contain a namespace separator")
            }
            Self::EmptyMethodNameSegment => {
                formatter.write_str("JSON-RPC method namespace segments must not be empty")
            }
            Self::ParamsNotObject => formatter.write_str("JSON-RPC params must be a named object"),
            Self::MissingSchemaVersion => {
                formatter.write_str("JSON-RPC params must contain schema_version")
            }
            Self::InvalidSchemaVersion => {
                formatter.write_str("schema_version must be a positive JSON integer")
            }
            Self::ZeroRecordLimit => formatter.write_str("record size limit must be positive"),
        }
    }
}

impl Error for ProtocolErr {}

/// Failure to encode a complete bounded record.
#[derive(Debug)]
pub enum RecordEncodeErr {
    /// The validated record could not be serialized as JSON.
    Json(serde_json::Error),
    /// The complete JSON object exceeds the negotiated record limit.
    TooLarge {
        /// Encoded JSON byte length.
        actual: usize,
        /// Negotiated maximum JSON byte length.
        limit: usize,
    },
}

impl fmt::Display for RecordEncodeErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Json(source) => write!(formatter, "could not encode JSON-RPC record: {source}"),
            Self::TooLarge { actual, limit } => write!(
                formatter,
                "encoded JSON-RPC record is {actual} bytes; limit is {limit} bytes"
            ),
        }
    }
}

impl Error for RecordEncodeErr {
    fn source(&self) -> Option<&(dyn Error + 'static)> {
        match self {
            Self::Json(source) => Some(source),
            Self::TooLarge { .. } => None,
        }
    }
}

/// Failure to decode one complete bounded record.
#[derive(Debug)]
pub enum RecordDecodeErr {
    /// The complete JSON object exceeds the negotiated record limit.
    TooLarge {
        /// Encoded JSON byte length.
        actual: usize,
        /// Negotiated maximum JSON byte length.
        limit: usize,
    },
    /// The bytes are not one structurally valid JSON-RPC record.
    Json(serde_json::Error),
}

impl fmt::Display for RecordDecodeErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::TooLarge { actual, limit } => write!(
                formatter,
                "encoded JSON-RPC record is {actual} bytes; limit is {limit} bytes"
            ),
            Self::Json(source) => write!(formatter, "invalid JSON-RPC record: {source}"),
        }
    }
}

impl Error for RecordDecodeErr {
    fn source(&self) -> Option<&(dyn Error + 'static)> {
        match self {
            Self::Json(source) => Some(source),
            Self::TooLarge { .. } => None,
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct ProtocolVersion;

impl Serialize for ProtocolVersion {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        serializer.serialize_u16(PROTOCOL_VERSION)
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct JsonRpcVersion;

impl Serialize for JsonRpcVersion {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        serializer.serialize_str(JSON_RPC_VERSION)
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRecord {
    protocol_version: u64,
    session_id: String,
    sequence: u64,
    rpc: WireRpcMessage,
}

#[derive(Deserialize)]
#[serde(untagged)]
enum WireRpcMessage {
    Request(WireRpcRequest),
    Notification(WireRpcNotification),
    Success(WireRpcSuccess),
    Failure(WireRpcFailure),
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRpcRequest {
    jsonrpc: String,
    id: String,
    method: String,
    params: Map<String, Value>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRpcNotification {
    jsonrpc: String,
    method: String,
    params: Map<String, Value>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRpcSuccess {
    jsonrpc: String,
    id: String,
    result: Value,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRpcFailure {
    jsonrpc: String,
    id: String,
    error: WireRpcErrorObject,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct WireRpcErrorObject {
    code: i32,
    message: String,
    data: Option<Value>,
}

impl TryFrom<WireRecord> for Record {
    type Error = ProtocolErr;

    fn try_from(wire: WireRecord) -> Result<Self, Self::Error> {
        if wire.protocol_version != u64::from(PROTOCOL_VERSION) {
            return Err(ProtocolErr::UnsupportedProtocolVersion {
                received: wire.protocol_version,
            });
        }

        Ok(Self::new(
            SessionId::new(wire.session_id)?,
            Sequence::new(wire.sequence)?,
            wire.rpc.try_into()?,
        ))
    }
}

impl TryFrom<WireRpcMessage> for RpcMessage {
    type Error = ProtocolErr;

    fn try_from(wire: WireRpcMessage) -> Result<Self, Self::Error> {
        match wire {
            WireRpcMessage::Request(wire) => {
                validate_json_rpc_version(wire.jsonrpc)?;
                Ok(Self::Request(RpcRequest::new(
                    RequestId::new(wire.id)?,
                    MethodName::new(wire.method)?,
                    NamedParams::from_fields(wire.params)?,
                )))
            }
            WireRpcMessage::Notification(wire) => {
                validate_json_rpc_version(wire.jsonrpc)?;
                Ok(Self::Notification(RpcNotification::new(
                    MethodName::new(wire.method)?,
                    NamedParams::from_fields(wire.params)?,
                )))
            }
            WireRpcMessage::Success(wire) => {
                validate_json_rpc_version(wire.jsonrpc)?;
                Ok(Self::Success(RpcSuccess::new(
                    RequestId::new(wire.id)?,
                    JsonPayload::new(wire.result),
                )))
            }
            WireRpcMessage::Failure(wire) => {
                validate_json_rpc_version(wire.jsonrpc)?;
                Ok(Self::Failure(RpcFailure::new(
                    RequestId::new(wire.id)?,
                    RpcErrorObject::new(
                        wire.error.code,
                        wire.error.message,
                        wire.error.data.map(JsonPayload::new),
                    ),
                )))
            }
        }
    }
}

fn validate_json_rpc_version(received: String) -> Result<(), ProtocolErr> {
    if received == JSON_RPC_VERSION {
        Ok(())
    } else {
        Err(ProtocolErr::InvalidJsonRpcVersion { received })
    }
}
