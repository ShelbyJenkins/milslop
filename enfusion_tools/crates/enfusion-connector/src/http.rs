//! http - Loopback connector transport
//! ===================================
//!
//! Hosts the sidecar half of the game-initiated registration and exchange
//! protocol. [`HttpSidecar`] always binds an OS-selected IPv4 loopback port;
//! no API accepts a bind address or remote URL. A registered [`HttpSession`]
//! carries bounded, sequenced JSON-RPC records until either endpoint starts a
//! new session.

use std::{
    collections::{BTreeMap, VecDeque},
    error::Error,
    fmt,
    io::{self, BufRead, BufReader, Read, Write},
    net::{Ipv4Addr, SocketAddr, SocketAddrV4, TcpListener, TcpStream},
    num::{NonZeroU16, NonZeroU32, NonZeroUsize},
    sync::{
        Arc, Mutex, MutexGuard,
        atomic::{AtomicBool, AtomicU64, Ordering},
    },
    thread::{self, JoinHandle},
    time::{Duration, SystemTime, UNIX_EPOCH},
};

use serde::{Deserialize, Serialize};

mod transfer;
pub use transfer::{IncomingTransfer, TransferDestination};

use crate::protocol::{
    ConnectorRole, MethodName, PROTOCOL_VERSION, ProtocolErr, Record, RecordEncodeErr, RecordLimit,
    RpcMessage, RpcRequest, SchemaVersion, Sequence, SessionId,
};

/// Registration endpoint used by the game add-on.
pub const REGISTER_PATH: &str = "/v1/connectors/register";
/// Bidirectional batch endpoint used by a registered game add-on.
pub const EXCHANGE_PATH: &str = "/v1/connectors/exchange";
/// Version of the checked-in Enforce connector contract.
pub const ADDON_VERSION: u64 = 1;
/// Largest accepted HTTP request or response body.
pub const MAX_HTTP_BODY_BYTES: usize = 256 * 1024;
/// Largest compact JSON-RPC record admitted inside an exchange body.
pub const MAX_RECORD_BYTES: usize = 64 * 1024;
/// Largest record batch admitted in either exchange direction.
pub const MAX_BATCH_RECORDS: usize = 64;
/// Largest configured pending-record queue.
pub const MAX_PENDING_RECORDS: usize = 1024;

const MIN_HTTP_BODY_BYTES: usize = 4 * 1024;
const MAX_HTTP_FRAMING_BYTES: usize = 16 * 1024;
const MIN_POLL_INTERVAL_MS: u64 = 10;
const MAX_POLL_INTERVAL_MS: u64 = 60_000;
const CONNECTION_TIMEOUT: Duration = Duration::from_secs(5);
const MAX_DIAGNOSTICS: usize = 64;
const MAX_GAME_NONCE_BYTES: usize = 96;
const MAX_REGISTRATION_NONCE_BYTES: usize = 96;
const MAX_SESSION_TOKEN_BYTES: usize = 96;

static NEXT_TOKEN: AtomicU64 = AtomicU64::new(1);

/// Validated resource limits for one loopback sidecar.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct HttpConfig {
    poll_interval_ms: NonZeroU32,
    body_limit: NonZeroUsize,
    batch_limit: NonZeroUsize,
    pending_limit: NonZeroUsize,
}

impl HttpConfig {
    const DEFAULT: Self = Self {
        poll_interval_ms: NonZeroU32::new(100).expect("the default poll interval is nonzero"),
        body_limit: NonZeroUsize::new(MAX_HTTP_BODY_BYTES).expect("the body limit is nonzero"),
        batch_limit: NonZeroUsize::new(8).expect("the default batch limit is nonzero"),
        pending_limit: NonZeroUsize::new(64).expect("the default pending limit is nonzero"),
    };

    /// Validates linked polling, body, batch, and pending-queue limits.
    pub fn new(
        poll_interval: Duration,
        maximum_body_bytes: usize,
        maximum_batch_records: usize,
        maximum_pending_records: usize,
    ) -> Result<Self, ConfigErr> {
        let milliseconds = poll_interval.as_millis();
        if Duration::from_millis(u64::try_from(milliseconds).unwrap_or(u64::MAX)) != poll_interval {
            return Err(ConfigErr::PollIntervalNotWholeMilliseconds { poll_interval });
        }
        let milliseconds =
            u64::try_from(milliseconds).map_err(|_| ConfigErr::PollIntervalOutOfRange {
                milliseconds: u64::MAX,
            })?;
        if !(MIN_POLL_INTERVAL_MS..=MAX_POLL_INTERVAL_MS).contains(&milliseconds) {
            return Err(ConfigErr::PollIntervalOutOfRange { milliseconds });
        }
        let poll_interval_ms = NonZeroU32::new(
            u32::try_from(milliseconds)
                .map_err(|_| ConfigErr::PollIntervalOutOfRange { milliseconds })?,
        )
        .ok_or(ConfigErr::PollIntervalOutOfRange { milliseconds })?;

        if !(MIN_HTTP_BODY_BYTES..=MAX_HTTP_BODY_BYTES).contains(&maximum_body_bytes) {
            return Err(ConfigErr::BodyLimitOutOfRange {
                bytes: maximum_body_bytes,
            });
        }
        let body_limit = NonZeroUsize::new(maximum_body_bytes)
            .ok_or(ConfigErr::BodyLimitOutOfRange { bytes: 0 })?;

        if !(1..=MAX_BATCH_RECORDS).contains(&maximum_batch_records) {
            return Err(ConfigErr::BatchLimitOutOfRange {
                records: maximum_batch_records,
            });
        }
        let batch_limit = NonZeroUsize::new(maximum_batch_records)
            .ok_or(ConfigErr::BatchLimitOutOfRange { records: 0 })?;

        if maximum_pending_records < maximum_batch_records
            || maximum_pending_records > MAX_PENDING_RECORDS
        {
            return Err(ConfigErr::PendingLimitOutOfRange {
                records: maximum_pending_records,
                minimum: maximum_batch_records,
            });
        }
        let pending_limit = NonZeroUsize::new(maximum_pending_records).ok_or(
            ConfigErr::PendingLimitOutOfRange {
                records: 0,
                minimum: maximum_batch_records,
            },
        )?;

        Ok(Self {
            poll_interval_ms,
            body_limit,
            batch_limit,
            pending_limit,
        })
    }

    /// Recommended delay between completed exchanges.
    #[must_use]
    pub fn poll_interval(self) -> Duration {
        Duration::from_millis(u64::from(self.poll_interval_ms.get()))
    }

    /// Maximum complete HTTP body bytes.
    #[must_use]
    pub const fn maximum_body_bytes(self) -> usize {
        self.body_limit.get()
    }

    /// Maximum records carried in either direction by one exchange.
    #[must_use]
    pub const fn maximum_batch_records(self) -> usize {
        self.batch_limit.get()
    }

    /// Maximum unconsumed records retained for either direction.
    #[must_use]
    pub const fn maximum_pending_records(self) -> usize {
        self.pending_limit.get()
    }

    const fn maximum_record_bytes(self) -> usize {
        let body_bound = self.body_limit.get() / 2;
        if body_bound < MAX_RECORD_BYTES {
            body_bound
        } else {
            MAX_RECORD_BYTES
        }
    }
}

impl Default for HttpConfig {
    fn default() -> Self {
        Self::DEFAULT
    }
}

/// Invalid linked HTTP configuration.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ConfigErr {
    /// Polling has sub-millisecond precision the Enforce timer cannot keep.
    PollIntervalNotWholeMilliseconds {
        /// Requested duration.
        poll_interval: Duration,
    },
    /// Polling is outside 10 milliseconds through 60 seconds.
    PollIntervalOutOfRange {
        /// Requested whole milliseconds.
        milliseconds: u64,
    },
    /// HTTP body limit is outside 4 KiB through 256 KiB.
    BodyLimitOutOfRange {
        /// Requested bytes.
        bytes: usize,
    },
    /// Batch limit is zero or exceeds the protocol ceiling.
    BatchLimitOutOfRange {
        /// Requested records.
        records: usize,
    },
    /// Pending limit is below one batch or above the protocol ceiling.
    PendingLimitOutOfRange {
        /// Requested records.
        records: usize,
        /// Smallest value compatible with the configured batch.
        minimum: usize,
    },
}

impl fmt::Display for ConfigErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::PollIntervalNotWholeMilliseconds { poll_interval } => write!(
                formatter,
                "poll interval {poll_interval:?} is not an exact number of milliseconds"
            ),
            Self::PollIntervalOutOfRange { milliseconds } => write!(
                formatter,
                "poll interval {milliseconds} ms is outside {MIN_POLL_INTERVAL_MS}..={MAX_POLL_INTERVAL_MS} ms"
            ),
            Self::BodyLimitOutOfRange { bytes } => write!(
                formatter,
                "HTTP body limit {bytes} is outside {MIN_HTTP_BODY_BYTES}..={MAX_HTTP_BODY_BYTES} bytes"
            ),
            Self::BatchLimitOutOfRange { records } => write!(
                formatter,
                "batch limit {records} is outside 1..={MAX_BATCH_RECORDS} records"
            ),
            Self::PendingLimitOutOfRange { records, minimum } => write!(
                formatter,
                "pending limit {records} is outside {minimum}..={MAX_PENDING_RECORDS} records"
            ),
        }
    }
}

impl Error for ConfigErr {}

/// The only endpoint shape a connector launch can receive.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct LocalEndpoint {
    port: NonZeroU16,
}

impl LocalEndpoint {
    /// Loopback TCP port selected by the operating system.
    #[must_use]
    pub const fn port(self) -> NonZeroU16 {
        self.port
    }

    /// Complete IPv4 loopback socket address.
    #[must_use]
    pub const fn socket_addr(self) -> SocketAddrV4 {
        SocketAddrV4::new(Ipv4Addr::LOCALHOST, self.port.get())
    }
}

/// Metadata fixed for one successful registration.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SessionInfo {
    session_id: SessionId,
    game_instance_nonce: String,
    role: ConnectorRole,
    capabilities: BTreeMap<MethodName, SchemaVersion>,
}

impl SessionInfo {
    /// Ephemeral session identifier.
    #[must_use]
    pub const fn session_id(&self) -> &SessionId {
        &self.session_id
    }

    /// Game/script-VM instance nonce supplied at registration.
    #[must_use]
    pub fn game_instance_nonce(&self) -> &str {
        &self.game_instance_nonce
    }

    /// Authority role supplied at registration.
    #[must_use]
    pub const fn role(&self) -> ConnectorRole {
        self.role
    }

    /// Methods the game's handlers accept, with their schema versions.
    #[must_use]
    pub const fn capabilities(&self) -> &BTreeMap<MethodName, SchemaVersion> {
        &self.capabilities
    }
}

/// Running loopback HTTP listener and its in-memory registration runtime.
pub struct HttpSidecar {
    endpoint: LocalEndpoint,
    shared: Arc<Shared>,
    worker: Option<JoinHandle<()>>,
}

impl HttpSidecar {
    /// Binds an OS-selected IPv4 loopback port and starts the HTTP worker.
    pub fn bind(config: HttpConfig) -> Result<Self, StartErr> {
        let listener =
            TcpListener::bind(SocketAddrV4::new(Ipv4Addr::LOCALHOST, 0)).map_err(StartErr::Bind)?;
        let address = listener.local_addr().map_err(StartErr::InspectBind)?;
        let SocketAddr::V4(address) = address else {
            return Err(StartErr::UnexpectedBindAddress(address));
        };
        if address.ip() != &Ipv4Addr::LOCALHOST {
            return Err(StartErr::UnexpectedBindAddress(SocketAddr::V4(address)));
        }
        let Some(port) = NonZeroU16::new(address.port()) else {
            return Err(StartErr::ZeroPort);
        };

        let shared = Arc::new(Shared::new(config));
        let worker_shared = Arc::clone(&shared);
        let worker = thread::Builder::new()
            .name("enfusion-connector-http".to_owned())
            .spawn(move || serve(&listener, &worker_shared))
            .map_err(StartErr::Spawn)?;

        Ok(Self {
            endpoint: LocalEndpoint { port },
            shared,
            worker: Some(worker),
        })
    }

    /// Local endpoint to pass to the launcher.
    #[must_use]
    pub const fn endpoint(&self) -> LocalEndpoint {
        self.endpoint
    }

    /// Returns a session-bound handle after a game has registered.
    pub fn current_session(&self) -> Result<Option<HttpSession>, SessionErr> {
        let runtime = self.shared.runtime()?;
        Ok(runtime.active.as_ref().map(|active| HttpSession {
            expected_session: active.info.session_id.clone(),
            shared: Arc::clone(&self.shared),
        }))
    }

    /// Removes and returns bounded listener diagnostics.
    ///
    /// Diagnostics contain framing and route failures but never request
    /// bodies or session tokens.
    pub fn take_diagnostics(&self) -> Result<Vec<String>, SessionErr> {
        let mut diagnostics = self.shared.diagnostics()?;
        Ok(diagnostics.drain(..).collect())
    }
}

impl Drop for HttpSidecar {
    fn drop(&mut self) {
        self.shared.shutdown.store(true, Ordering::Release);
        let _ = TcpStream::connect(self.endpoint.socket_addr());
        if let Some(worker) = self.worker.take() {
            let _ = worker.join();
        }
        if let Ok(mut runtime) = self.shared.runtime() {
            runtime.active = None;
        }
    }
}

/// Sidecar view of exactly one registered game session.
#[derive(Clone)]
pub struct HttpSession {
    expected_session: SessionId,
    shared: Arc<Shared>,
}

impl HttpSession {
    /// Returns immutable registration metadata while this session is current.
    pub fn info(&self) -> Result<SessionInfo, SessionErr> {
        Ok(self
            .shared
            .runtime()?
            .active_for_mut(&self.expected_session)?
            .info
            .clone())
    }

    /// Whether this handle still names the sidecar's active registration.
    /// The registration can outlive the game process. Use [`crate::ping`]
    /// to check that the game still responds.
    #[must_use]
    pub fn is_active(&self) -> bool {
        self.shared
            .runtime()
            .ok()
            .and_then(|runtime| {
                runtime
                    .active
                    .as_ref()
                    .map(|active| active.info.session_id == self.expected_session)
            })
            .unwrap_or(false)
    }

    /// Queues a reliable request for bounded exchange with the game.
    ///
    /// The game must have advertised the request's method at its params
    /// schema version.
    pub fn send_request(&self, request: RpcRequest) -> Result<Sequence, SessionErr> {
        let mut runtime = self.shared.runtime()?;
        let record_limit = runtime.config.maximum_record_bytes();
        let active = runtime.active_for_mut(&self.expected_session)?;

        let schema_version = request.params().schema_version();
        if active.info.capabilities.get(request.method()) != Some(&schema_version) {
            return Err(SessionErr::CapabilityUnavailable {
                method: request.method().as_str().to_owned(),
                schema_version: schema_version.get(),
            });
        }
        if active.pending_host.len() >= active.pending_limit {
            return Err(SessionErr::HostQueueFull {
                limit: active.pending_limit,
            });
        }

        let next = active
            .last_host_sequence
            .checked_add(1)
            .ok_or(SessionErr::Sequence(ProtocolErr::SequenceExhausted))?;
        let sequence = Sequence::new(next).map_err(SessionErr::Sequence)?;
        let record = Record::new(
            active.info.session_id.clone(),
            sequence,
            RpcMessage::Request(request),
        );
        let limit = RecordLimit::new(record_limit).map_err(SessionErr::Sequence)?;
        record
            .encode_json(limit)
            .map_err(SessionErr::RecordEncode)?;

        active.last_host_sequence = sequence.get();
        active.pending_host.push_back(record);
        drop(runtime);
        Ok(sequence)
    }

    /// Drains game responses and messages admitted since the previous call,
    /// in game sequence order.
    pub fn poll(&self) -> Result<Vec<Record>, SessionErr> {
        Ok(self
            .shared
            .runtime()?
            .active_for_mut(&self.expected_session)?
            .game_inbox
            .drain(..)
            .collect())
    }
}

/// Failure to start the loopback listener.
#[derive(Debug)]
pub enum StartErr {
    /// IPv4 loopback bind failed.
    Bind(io::Error),
    /// The bound address could not be read back.
    InspectBind(io::Error),
    /// The operating system returned a non-loopback or non-IPv4 address.
    UnexpectedBindAddress(SocketAddr),
    /// The operating system returned port zero after binding.
    ZeroPort,
    /// The listener thread could not be created.
    Spawn(io::Error),
}

impl fmt::Display for StartErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Bind(source) => write!(
                formatter,
                "could not bind connector loopback HTTP: {source}"
            ),
            Self::InspectBind(source) => {
                write!(formatter, "could not inspect connector HTTP bind: {source}")
            }
            Self::UnexpectedBindAddress(address) => write!(
                formatter,
                "connector HTTP bound unexpected address {address}; only 127.0.0.1 is legal"
            ),
            Self::ZeroPort => formatter.write_str("connector HTTP bind returned port zero"),
            Self::Spawn(source) => {
                write!(formatter, "could not start connector HTTP worker: {source}")
            }
        }
    }
}

impl Error for StartErr {
    fn source(&self) -> Option<&(dyn Error + 'static)> {
        match self {
            Self::Bind(source) | Self::InspectBind(source) | Self::Spawn(source) => Some(source),
            Self::UnexpectedBindAddress(_) | Self::ZeroPort => None,
        }
    }
}

/// Failure to use a session-bound sidecar handle.
#[derive(Debug)]
pub enum SessionErr {
    /// A synchronization primitive was poisoned by a prior panic.
    RuntimePoisoned,
    /// The expected session is no longer active.
    SessionChanged {
        /// Session captured by this handle.
        expected: String,
        /// Current session, or `None` before registration.
        received: Option<String>,
    },
    /// The registered game did not advertise the method at this schema
    /// version.
    CapabilityUnavailable {
        /// Requested method.
        method: String,
        /// Requested params schema version.
        schema_version: u64,
    },
    /// The bounded host queue has no free slot.
    HostQueueFull {
        /// Configured queue capacity.
        limit: usize,
    },
    /// A protocol sequence could not be created or advanced.
    Sequence(ProtocolErr),
    /// A complete request exceeded the negotiated record limit.
    RecordEncode(RecordEncodeErr),
}

impl fmt::Display for SessionErr {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::RuntimePoisoned => formatter.write_str("connector HTTP runtime lock is poisoned"),
            Self::SessionChanged { expected, received } => match received {
                Some(received) => write!(
                    formatter,
                    "connector session changed from {expected} to {received}"
                ),
                None => write!(
                    formatter,
                    "connector session {expected} is no longer active"
                ),
            },
            Self::CapabilityUnavailable {
                method,
                schema_version,
            } => write!(
                formatter,
                "registered game did not advertise {method:?} at schema version {schema_version}"
            ),
            Self::HostQueueFull { limit } => {
                write!(
                    formatter,
                    "host command queue reached its {limit}-record limit"
                )
            }
            Self::Sequence(source) => source.fmt(formatter),
            Self::RecordEncode(source) => source.fmt(formatter),
        }
    }
}

impl Error for SessionErr {
    fn source(&self) -> Option<&(dyn Error + 'static)> {
        match self {
            Self::Sequence(source) => Some(source),
            Self::RecordEncode(source) => Some(source),
            Self::RuntimePoisoned
            | Self::SessionChanged { .. }
            | Self::CapabilityUnavailable { .. }
            | Self::HostQueueFull { .. } => None,
        }
    }
}

struct Shared {
    runtime: Mutex<Runtime>,
    transfer: Mutex<Option<transfer::Upload>>,
    transfer_ready: std::sync::Condvar,
    diagnostics: Mutex<VecDeque<String>>,
    shutdown: AtomicBool,
}

impl Shared {
    const fn new(config: HttpConfig) -> Self {
        Self {
            runtime: Mutex::new(Runtime {
                config,
                active: None,
            }),
            diagnostics: Mutex::new(VecDeque::new()),
            transfer: Mutex::new(None),
            transfer_ready: std::sync::Condvar::new(),
            shutdown: AtomicBool::new(false),
        }
    }

    fn runtime(&self) -> Result<MutexGuard<'_, Runtime>, SessionErr> {
        self.runtime.lock().map_err(|_| SessionErr::RuntimePoisoned)
    }

    fn diagnostics(&self) -> Result<MutexGuard<'_, VecDeque<String>>, SessionErr> {
        self.diagnostics
            .lock()
            .map_err(|_| SessionErr::RuntimePoisoned)
    }

    fn diagnose(&self, diagnosis: impl Into<String>) {
        let Ok(mut diagnostics) = self.diagnostics.lock() else {
            return;
        };
        if diagnostics.len() == MAX_DIAGNOSTICS {
            diagnostics.pop_front();
        }
        diagnostics.push_back(diagnosis.into());
    }
}

struct Runtime {
    config: HttpConfig,
    active: Option<ActiveSession>,
}

impl Runtime {
    fn register(&mut self, request: RegisterRequest) -> Result<RegisterResponse, ApiErr> {
        let key = RegistrationKey::validate(request)?;
        if let Some(active) = &self.active
            && active.registration == key
        {
            return Ok(active.registration_response(self.config));
        }

        let session_id = SessionId::new(generated_token("s"))
            .map_err(|source| ApiErr::internal(format!("could not mint session id: {source}")))?;
        let connector_id = generated_token("c");
        let session_token = generated_token("t");
        let active = ActiveSession {
            info: SessionInfo {
                session_id,
                game_instance_nonce: key.game_instance_nonce.clone(),
                role: key.role,
                capabilities: key.capabilities.clone(),
            },
            registration: key,
            connector_id,
            session_token,
            pending_limit: self.config.maximum_pending_records(),
            last_host_sequence: 0,
            highest_host_ack: 0,
            pending_host: VecDeque::new(),
            highest_game_sequence: 0,
            recent_game: VecDeque::new(),
            game_inbox: VecDeque::new(),
        };
        let response = active.registration_response(self.config);
        self.active = Some(active);
        Ok(response)
    }

    fn exchange(&mut self, request: &ExchangeRequest) -> Result<Vec<u8>, ApiErr> {
        let Some(active) = self.active.as_ref() else {
            return Err(ApiErr::invalid_session("no connector session is active"));
        };
        request.validate_credentials(active)?;

        let authenticated_result = Self::validate_exchange(self.config, active, request);
        let validated = match authenticated_result {
            Ok(validated) => validated,
            Err(error) if error.ends_session => {
                self.active = None;
                return Err(error);
            }
            Err(error) => return Err(error),
        };

        let active = self
            .active
            .as_mut()
            .ok_or_else(|| ApiErr::internal("active session disappeared during exchange"))?;
        active.highest_host_ack = request.highest_host_sequence_admitted;
        active.pending_host = validated.pending_host;
        active.highest_game_sequence = validated.highest_game_sequence;
        active.recent_game = validated.recent_game;
        active.game_inbox = validated.game_inbox;
        let batch_limit = self.config.maximum_batch_records();
        let maximum = usize::try_from(request.maximum_host_records)
            .map_or(batch_limit, |requested| requested.min(batch_limit));
        let mut host_records = Vec::new();
        for record in active.pending_host.iter().take(maximum) {
            let mut candidate = host_records.clone();
            candidate.push(record.clone());
            let response = active.exchange_response(self.config, candidate);
            let encoded = serde_json::to_vec(&response).map_err(|source| {
                ApiErr::internal(format!("could not encode exchange: {source}"))
            })?;
            if encoded.len() > self.config.maximum_body_bytes() {
                break;
            }
            host_records.push(record.clone());
        }

        let response = active.exchange_response(self.config, host_records);
        let body = serde_json::to_vec(&response)
            .map_err(|source| ApiErr::internal(format!("could not encode exchange: {source}")))?;
        if body.len() > self.config.maximum_body_bytes() {
            return Err(ApiErr::internal(
                "empty exchange response exceeds configured body limit",
            ));
        }
        Ok(body)
    }

    fn validate_exchange(
        config: HttpConfig,
        active: &ActiveSession,
        request: &ExchangeRequest,
    ) -> Result<ValidatedExchange, ApiErr> {
        if request.protocol_version != u64::from(PROTOCOL_VERSION) {
            return Err(ApiErr::bad_request(format!(
                "unsupported protocol_version {}",
                request.protocol_version
            )));
        }
        if request.maximum_host_records == 0
            || request.maximum_host_records
                > u64::try_from(config.maximum_batch_records()).unwrap_or(u64::MAX)
        {
            return Err(ApiErr::bad_request(
                "maximum_host_records is outside the negotiated limit",
            ));
        }
        if request.game_records.len() > config.maximum_batch_records() {
            return Err(ApiErr::bad_request(
                "game_records exceeds the negotiated batch limit",
            ));
        }
        if request.highest_host_sequence_admitted < active.highest_host_ack
            || request.highest_host_sequence_admitted > active.last_host_sequence
        {
            return Err(ApiErr::invalid_transport(
                "highest_host_sequence_admitted regressed or exceeds the last issued sequence",
            ));
        }

        let mut pending_host = active.pending_host.clone();
        while pending_host
            .front()
            .is_some_and(|record| record.sequence().get() <= request.highest_host_sequence_admitted)
        {
            pending_host.pop_front();
        }

        let mut highest_game_sequence = active.highest_game_sequence;
        let mut recent_game = active.recent_game.clone();
        let mut game_inbox = active.game_inbox.clone();
        let limit = RecordLimit::new(config.maximum_record_bytes())
            .map_err(|error| ApiErr::internal(error.to_string()))?;
        for record in &request.game_records {
            if record.session_id() != &active.info.session_id {
                return Err(ApiErr::invalid_transport(
                    "game record names a different session",
                ));
            }
            if matches!(record.rpc(), RpcMessage::Request(_)) {
                return Err(ApiErr::invalid_transport(
                    "game-to-host records cannot contain JSON-RPC requests",
                ));
            }

            let received = record.sequence().get();
            if received <= highest_game_sequence {
                let duplicate = recent_game
                    .iter()
                    .find(|accepted| accepted.sequence().get() == received);
                if duplicate != Some(record) {
                    return Err(ApiErr::invalid_transport(
                        "retransmitted game sequence changed or fell outside the duplicate cache",
                    ));
                }
                continue;
            }
            let expected = highest_game_sequence
                .checked_add(1)
                .ok_or_else(|| ApiErr::invalid_transport("game sequence exhausted"))?;
            if received != expected {
                return Err(ApiErr::invalid_transport(format!(
                    "game sequence gap: expected {expected}, received {received}"
                )));
            }
            if game_inbox.len() >= config.maximum_pending_records() {
                return Err(ApiErr::backpressure("game record inbox is full"));
            }
            record
                .encode_json(limit)
                .map_err(|error| ApiErr::bad_request(error.to_string()))?;

            highest_game_sequence = received;
            recent_game.push_back(record.clone());
            while recent_game.len() > config.maximum_batch_records() {
                recent_game.pop_front();
            }
            game_inbox.push_back(record.clone());
        }

        Ok(ValidatedExchange {
            pending_host,
            highest_game_sequence,
            recent_game,
            game_inbox,
        })
    }

    fn active_for_mut(&mut self, expected: &SessionId) -> Result<&mut ActiveSession, SessionErr> {
        match self.active.as_mut() {
            Some(active) if &active.info.session_id == expected => Ok(active),
            Some(active) => Err(SessionErr::SessionChanged {
                expected: expected.as_str().to_owned(),
                received: Some(active.info.session_id.as_str().to_owned()),
            }),
            None => Err(SessionErr::SessionChanged {
                expected: expected.as_str().to_owned(),
                received: None,
            }),
        }
    }
}

struct ActiveSession {
    info: SessionInfo,
    registration: RegistrationKey,
    connector_id: String,
    session_token: String,
    pending_limit: usize,
    last_host_sequence: u64,
    highest_host_ack: u64,
    pending_host: VecDeque<Record>,
    highest_game_sequence: u64,
    recent_game: VecDeque<Record>,
    game_inbox: VecDeque<Record>,
}

impl ActiveSession {
    fn registration_response(&self, config: HttpConfig) -> RegisterResponse {
        RegisterResponse {
            protocol_version: PROTOCOL_VERSION,
            connector_id: self.connector_id.clone(),
            session_id: self.info.session_id.as_str().to_owned(),
            session_token: self.session_token.clone(),
            poll_interval_ms: config.poll_interval_ms.get(),
            maximum_body_bytes: config.maximum_body_bytes(),
            maximum_record_bytes: config.maximum_record_bytes(),
            maximum_batch_records: config.maximum_batch_records(),
        }
    }

    fn exchange_response(&self, config: HttpConfig, host_records: Vec<Record>) -> ExchangeResponse {
        ExchangeResponse {
            protocol_version: PROTOCOL_VERSION,
            session_id: self.info.session_id.as_str().to_owned(),
            highest_game_sequence_admitted: self.highest_game_sequence,
            host_records,
            next_poll_delay_ms: config.poll_interval_ms.get(),
        }
    }
}

#[derive(Clone, Debug, Eq, PartialEq)]
struct RegistrationKey {
    registration_nonce: String,
    game_instance_nonce: String,
    role: ConnectorRole,
    capabilities: BTreeMap<MethodName, SchemaVersion>,
}

impl RegistrationKey {
    fn validate(request: RegisterRequest) -> Result<Self, ApiErr> {
        if request.protocol_version != u64::from(PROTOCOL_VERSION) {
            return Err(ApiErr::bad_request(format!(
                "unsupported protocol_version {}",
                request.protocol_version
            )));
        }
        if request.addon_version != ADDON_VERSION {
            return Err(ApiErr::bad_request(format!(
                "unsupported addon_version {}",
                request.addon_version
            )));
        }
        validate_token(
            "registration_nonce",
            &request.registration_nonce,
            MAX_REGISTRATION_NONCE_BYTES,
        )?;
        validate_token(
            "game_instance_nonce",
            &request.game_instance_nonce,
            MAX_GAME_NONCE_BYTES,
        )?;
        let capabilities = request
            .capabilities
            .into_iter()
            .map(|(method, schema_version)| {
                let method = MethodName::new(method).map_err(|source| {
                    ApiErr::bad_request(format!("invalid capability method: {source}"))
                })?;
                let schema_version = SchemaVersion::new(schema_version).map_err(|source| {
                    ApiErr::bad_request(format!("invalid capability {method}: {source}"))
                })?;
                Ok((method, schema_version))
            })
            .collect::<Result<_, ApiErr>>()?;
        Ok(Self {
            registration_nonce: request.registration_nonce,
            game_instance_nonce: request.game_instance_nonce,
            role: request.role,
            capabilities,
        })
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct RegisterRequest {
    protocol_version: u64,
    registration_nonce: String,
    game_instance_nonce: String,
    role: ConnectorRole,
    addon_version: u64,
    capabilities: BTreeMap<String, u64>,
}

#[derive(Serialize)]
struct RegisterResponse {
    protocol_version: u16,
    connector_id: String,
    session_id: String,
    session_token: String,
    poll_interval_ms: u32,
    maximum_body_bytes: usize,
    maximum_record_bytes: usize,
    maximum_batch_records: usize,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ExchangeRequest {
    protocol_version: u64,
    connector_id: String,
    session_id: String,
    session_token: String,
    highest_host_sequence_admitted: u64,
    game_records: Vec<Record>,
    maximum_host_records: u64,
}

impl ExchangeRequest {
    fn validate_credentials(&self, active: &ActiveSession) -> Result<(), ApiErr> {
        validate_token("connector_id", &self.connector_id, MAX_SESSION_TOKEN_BYTES)?;
        validate_token(
            "session_id",
            &self.session_id,
            crate::protocol::MAX_SESSION_ID_BYTES,
        )?;
        validate_token(
            "session_token",
            &self.session_token,
            MAX_SESSION_TOKEN_BYTES,
        )?;
        if self.connector_id != active.connector_id
            || self.session_id != active.info.session_id.as_str()
            || self.session_token != active.session_token
        {
            return Err(ApiErr::invalid_session(
                "connector_id, session_id, or session_token is stale",
            ));
        }
        Ok(())
    }
}

#[derive(Serialize)]
struct ExchangeResponse {
    protocol_version: u16,
    session_id: String,
    highest_game_sequence_admitted: u64,
    host_records: Vec<Record>,
    next_poll_delay_ms: u32,
}

struct ValidatedExchange {
    pending_host: VecDeque<Record>,
    highest_game_sequence: u64,
    recent_game: VecDeque<Record>,
    game_inbox: VecDeque<Record>,
}

fn generated_token(prefix: &str) -> String {
    let serial = NEXT_TOKEN.fetch_add(1, Ordering::Relaxed);
    let nanos = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let token = format!("{prefix}{:x}-{serial:x}-{nanos:x}", std::process::id());
    debug_assert!(token.len() <= MAX_SESSION_TOKEN_BYTES);
    token
}

fn validate_token(field: &'static str, value: &str, maximum: usize) -> Result<(), ApiErr> {
    if value.is_empty() || value.len() > maximum {
        return Err(ApiErr::bad_request(format!(
            "{field} must contain 1 through {maximum} bytes"
        )));
    }
    if value.bytes().any(|byte| {
        !byte.is_ascii_lowercase() && !byte.is_ascii_digit() && !matches!(byte, b'-' | b'_')
    }) {
        return Err(ApiErr::bad_request(format!(
            "{field} contains a byte outside lowercase token ASCII"
        )));
    }
    Ok(())
}

fn serve(listener: &TcpListener, shared: &Shared) {
    for accepted in listener.incoming() {
        if shared.shutdown.load(Ordering::Acquire) {
            break;
        }
        match accepted {
            Ok(mut stream) => {
                let peer = stream.peer_addr();
                if !peer.is_ok_and(|address| address.ip().is_loopback()) {
                    shared.diagnose("refused non-loopback HTTP peer");
                    let response = ApiErr::forbidden("only loopback peers are accepted").response();
                    let _ = write_response(&mut stream, &response);
                    continue;
                }
                if let Err(error) = handle_connection(&mut stream, shared) {
                    shared.diagnose(error);
                }
            }
            Err(source) => {
                shared.diagnose(format!("HTTP accept failed: {source}"));
                if shared.shutdown.load(Ordering::Acquire) {
                    break;
                }
            }
        }
    }
}

fn handle_connection(stream: &mut TcpStream, shared: &Shared) -> Result<(), String> {
    stream
        .set_read_timeout(Some(CONNECTION_TIMEOUT))
        .map_err(|source| format!("could not set HTTP read timeout: {source}"))?;
    stream
        .set_write_timeout(Some(CONNECTION_TIMEOUT))
        .map_err(|source| format!("could not set HTTP write timeout: {source}"))?;

    let body_limit = shared
        .runtime
        .lock()
        .map_err(|_| "connector HTTP runtime lock is poisoned".to_owned())?
        .config
        .maximum_body_bytes();
    let request = match read_request(stream, body_limit) {
        Ok(request) => request,
        Err(error) => {
            let diagnosis = error.message.clone();
            write_response(stream, &error.response())
                .map_err(|source| format!("could not write HTTP refusal: {source}"))?;
            return Err(diagnosis);
        }
    };

    if request.method != "POST" {
        let error = ApiErr::method_not_allowed("connector endpoints accept only POST");
        write_response(stream, &error.response())
            .map_err(|source| format!("could not write method refusal: {source}"))?;
        return Ok(());
    }

    let route = match request.path.as_str() {
        transfer::PATH => transfer::receive(shared, &request.body),
        REGISTER_PATH => {
            let parsed: Result<RegisterRequest, ApiErr> = serde_json::from_slice(&request.body)
                .map_err(|source| {
                    ApiErr::bad_request(format!("invalid registration JSON: {source}"))
                });
            parsed.and_then(|parsed| {
                let response = shared
                    .runtime
                    .lock()
                    .map_err(|_| ApiErr::internal("connector HTTP runtime lock is poisoned"))?
                    .register(parsed)?;
                let body = serde_json::to_vec(&response).map_err(|source| {
                    ApiErr::internal(format!("could not encode registration: {source}"))
                })?;
                Ok(HttpResponse::json(200, body))
            })
        }
        EXCHANGE_PATH => {
            let parsed: Result<ExchangeRequest, ApiErr> = serde_json::from_slice(&request.body)
                .map_err(|source| ApiErr::bad_request(format!("invalid exchange JSON: {source}")));
            parsed.and_then(|parsed| {
                let body = shared
                    .runtime
                    .lock()
                    .map_err(|_| ApiErr::internal("connector HTTP runtime lock is poisoned"))?
                    .exchange(&parsed)?;
                Ok(HttpResponse::json(200, body))
            })
        }
        _ => Err(ApiErr::not_found("unknown connector endpoint")),
    };

    match route {
        Ok(response) => write_response(stream, &response)
            .map_err(|source| format!("could not write HTTP response: {source}")),
        Err(error) => {
            let diagnosis = format!("HTTP {}: {}", error.status, error.message);
            write_response(stream, &error.response())
                .map_err(|source| format!("could not write HTTP error: {source}"))?;
            Err(diagnosis)
        }
    }
}

struct HttpRequest {
    method: String,
    path: String,
    body: Vec<u8>,
}

fn read_request(stream: &mut TcpStream, body_limit: usize) -> Result<HttpRequest, ApiErr> {
    let reader_stream = stream
        .try_clone()
        .map_err(|source| ApiErr::bad_request(format!("could not clone HTTP socket: {source}")))?;
    let mut reader = BufReader::new(reader_stream);
    let mut header_bytes = 0;
    let request_line = read_header_line(&mut reader, &mut header_bytes)?;
    let (method, path) = parse_request_line(&request_line)?;
    let headers = read_body_headers(&mut reader, &mut header_bytes)?;

    if headers.expect_continue {
        stream
            .write_all(b"HTTP/1.1 100 Continue\r\n\r\n")
            .map_err(|source| {
                ApiErr::bad_request(format!("could not send 100 Continue: {source}"))
            })?;
        stream.flush().map_err(|source| {
            ApiErr::bad_request(format!("could not flush 100 Continue: {source}"))
        })?;
    }

    let body = match headers.framing {
        BodyFraming::ContentLength(length) => {
            read_content_length_body(&mut reader, length, body_limit)?
        }
        BodyFraming::Chunked => read_chunked_body(&mut reader, body_limit, &mut header_bytes)?,
    };
    Ok(HttpRequest { method, path, body })
}

fn parse_request_line(line: &str) -> Result<(String, String), ApiErr> {
    let mut parts = line.split_whitespace();
    let (Some(method), Some(path), Some(version), None) =
        (parts.next(), parts.next(), parts.next(), parts.next())
    else {
        return Err(ApiErr::bad_request("malformed HTTP request line"));
    };
    if version != "HTTP/1.1" {
        return Err(ApiErr::bad_request("HTTP version must be 1.1"));
    }
    if !path.starts_with('/') || path.contains('?') || path.contains('#') {
        return Err(ApiErr::bad_request(
            "connector route must be an absolute path without query",
        ));
    }
    Ok((method.to_owned(), path.to_owned()))
}

struct BodyHeaders {
    framing: BodyFraming,
    expect_continue: bool,
}

fn read_body_headers(
    reader: &mut impl BufRead,
    header_bytes: &mut usize,
) -> Result<BodyHeaders, ApiErr> {
    let mut content_length = None;
    let mut content_type = None;
    let mut transfer_encoding = None;
    let mut expect_continue = false;
    loop {
        let line = read_header_line(reader, header_bytes)?;
        if line.is_empty() {
            break;
        }
        let Some((name, value)) = line.split_once(':') else {
            return Err(ApiErr::bad_request("HTTP header line is missing a colon"));
        };
        let name = name.trim().to_ascii_lowercase();
        let value = value.trim();
        match name.as_str() {
            "content-length" => {
                if content_length.is_some() {
                    return Err(ApiErr::bad_request("duplicate Content-Length header"));
                }
                content_length = Some(
                    value
                        .parse::<usize>()
                        .map_err(|_| ApiErr::bad_request("Content-Length is not an integer"))?,
                );
            }
            "content-type" => {
                if content_type.is_some() {
                    return Err(ApiErr::bad_request("duplicate Content-Type header"));
                }
                content_type = Some(value.to_ascii_lowercase());
            }
            "transfer-encoding" => {
                if transfer_encoding.is_some() {
                    return Err(ApiErr::bad_request("duplicate Transfer-Encoding header"));
                }
                transfer_encoding = Some(value.to_ascii_lowercase());
            }
            "expect" if value.eq_ignore_ascii_case("100-continue") => {
                expect_continue = true;
            }
            _ => {}
        }
    }

    let content_type = content_type
        .as_deref()
        .unwrap_or_default()
        .split(';')
        .next()
        .unwrap_or_default()
        .trim();
    if content_type != "application/json" {
        return Err(ApiErr::unsupported_media_type(
            "Content-Type must be application/json",
        ));
    }

    let framing = match (content_length, transfer_encoding.as_deref()) {
        (Some(_), Some(_)) => {
            return Err(ApiErr::bad_request(
                "Content-Length and Transfer-Encoding cannot be combined",
            ));
        }
        (Some(length), None) => BodyFraming::ContentLength(length),
        (None, Some(encoding)) if encoding.eq_ignore_ascii_case("chunked") => BodyFraming::Chunked,
        (None, Some(_)) => {
            return Err(ApiErr::bad_request(
                "Transfer-Encoding must be exactly chunked",
            ));
        }
        (None, None) => {
            return Err(ApiErr::bad_request(
                "Content-Length or Transfer-Encoding: chunked is required",
            ));
        }
    };
    Ok(BodyHeaders {
        framing,
        expect_continue,
    })
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum BodyFraming {
    ContentLength(usize),
    Chunked,
}

fn read_content_length_body(
    reader: &mut impl Read,
    length: usize,
    body_limit: usize,
) -> Result<Vec<u8>, ApiErr> {
    if length > body_limit {
        return Err(ApiErr::payload_too_large(format!(
            "HTTP body is {length} bytes; limit is {body_limit} bytes"
        )));
    }

    let mut body = vec![0; length];
    reader
        .read_exact(&mut body)
        .map_err(|source| ApiErr::bad_request(format!("HTTP body ended early: {source}")))?;
    Ok(body)
}

fn read_chunked_body(
    reader: &mut impl BufRead,
    body_limit: usize,
    framing_bytes: &mut usize,
) -> Result<Vec<u8>, ApiErr> {
    let mut body = Vec::new();
    loop {
        let size_line = read_header_line(reader, framing_bytes)?;
        if size_line.contains(';') {
            return Err(ApiErr::bad_request("chunk extensions are not accepted"));
        }
        if size_line.is_empty() || !size_line.bytes().all(|byte| byte.is_ascii_hexdigit()) {
            return Err(ApiErr::bad_request("HTTP chunk size is not hexadecimal"));
        }
        let chunk_size = usize::from_str_radix(&size_line, 16)
            .map_err(|_| ApiErr::bad_request("HTTP chunk size is out of range"))?;
        if chunk_size == 0 {
            let trailer = read_header_line(reader, framing_bytes)?;
            if !trailer.is_empty() {
                return Err(ApiErr::bad_request("HTTP chunk trailers are not accepted"));
            }
            return Ok(body);
        }

        let total = body
            .len()
            .checked_add(chunk_size)
            .ok_or_else(|| ApiErr::payload_too_large("HTTP chunked body length overflowed"))?;
        if total > body_limit {
            return Err(ApiErr::payload_too_large(format!(
                "HTTP body exceeds {body_limit} bytes"
            )));
        }

        let mut chunk = vec![0; chunk_size];
        reader
            .read_exact(&mut chunk)
            .map_err(|source| ApiErr::bad_request(format!("HTTP chunk ended early: {source}")))?;
        body.append(&mut chunk);
        let mut terminator = [0; 2];
        reader.read_exact(&mut terminator).map_err(|source| {
            ApiErr::bad_request(format!("HTTP chunk terminator ended early: {source}"))
        })?;
        charge_http_framing(framing_bytes, terminator.len())?;
        if terminator != *b"\r\n" {
            return Err(ApiErr::bad_request(
                "HTTP chunk is missing its terminating CRLF",
            ));
        }
    }
}

fn read_header_line(reader: &mut impl BufRead, header_bytes: &mut usize) -> Result<String, ApiErr> {
    let mut line = Vec::new();
    let remaining = MAX_HTTP_FRAMING_BYTES.saturating_sub(*header_bytes);
    let allowance = remaining.saturating_add(1);
    let read = reader
        .take(u64::try_from(allowance).unwrap_or(u64::MAX))
        .read_until(b'\n', &mut line)
        .map_err(|source| ApiErr::bad_request(format!("could not read HTTP headers: {source}")))?;
    if read == 0 {
        return Err(ApiErr::bad_request("connection ended inside HTTP headers"));
    }
    charge_http_framing(header_bytes, read)?;
    if line.last() != Some(&b'\n') {
        return Err(ApiErr::bad_request("connection ended inside HTTP headers"));
    }
    line.pop();
    if line.last() != Some(&b'\r') {
        return Err(ApiErr::bad_request("HTTP header line is missing CRLF"));
    }
    line.pop();
    String::from_utf8(line).map_err(|_| ApiErr::bad_request("HTTP headers are not UTF-8"))
}

fn charge_http_framing(total: &mut usize, additional: usize) -> Result<(), ApiErr> {
    *total = total.saturating_add(additional);
    if *total > MAX_HTTP_FRAMING_BYTES {
        return Err(ApiErr::payload_too_large(
            "HTTP headers and chunk framing exceed 16 KiB",
        ));
    }
    Ok(())
}

struct HttpResponse {
    status: u16,
    body: Vec<u8>,
}

impl HttpResponse {
    const fn json(status: u16, body: Vec<u8>) -> Self {
        Self { status, body }
    }
}

fn write_response(stream: &mut TcpStream, response: &HttpResponse) -> io::Result<()> {
    let reason = match response.status {
        200 => "OK",
        400 => "Bad Request",
        403 => "Forbidden",
        404 => "Not Found",
        405 => "Method Not Allowed",
        409 => "Conflict",
        413 => "Payload Too Large",
        415 => "Unsupported Media Type",
        429 => "Too Many Requests",
        _ => "Internal Server Error",
    };
    let headers = format!(
        "HTTP/1.1 {} {}\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n",
        response.status,
        reason,
        response.body.len()
    );
    stream.write_all(headers.as_bytes())?;
    stream.write_all(&response.body)?;
    stream.flush()
}

#[derive(Serialize)]
struct ErrorBody<'a> {
    protocol_version: u16,
    error: ErrorDescription<'a>,
}

#[derive(Serialize)]
struct ErrorDescription<'a> {
    code: &'a str,
    message: &'a str,
}

struct ApiErr {
    status: u16,
    code: &'static str,
    message: String,
    ends_session: bool,
}

impl ApiErr {
    fn bad_request(message: impl Into<String>) -> Self {
        Self::new(400, "invalid_request", message, false)
    }

    fn forbidden(message: impl Into<String>) -> Self {
        Self::new(403, "loopback_required", message, false)
    }

    fn not_found(message: impl Into<String>) -> Self {
        Self::new(404, "not_found", message, false)
    }

    fn method_not_allowed(message: impl Into<String>) -> Self {
        Self::new(405, "method_not_allowed", message, false)
    }

    fn invalid_session(message: impl Into<String>) -> Self {
        Self::new(409, "invalid_session", message, false)
    }

    fn invalid_transport(message: impl Into<String>) -> Self {
        Self::new(409, "invalid_transport", message, true)
    }

    fn payload_too_large(message: impl Into<String>) -> Self {
        Self::new(413, "body_too_large", message, false)
    }

    fn unsupported_media_type(message: impl Into<String>) -> Self {
        Self::new(415, "unsupported_media_type", message, false)
    }

    fn backpressure(message: impl Into<String>) -> Self {
        Self::new(429, "backpressure", message, false)
    }

    fn internal(message: impl Into<String>) -> Self {
        Self::new(500, "internal", message, false)
    }

    fn new(
        status: u16,
        code: &'static str,
        message: impl Into<String>,
        ends_session: bool,
    ) -> Self {
        Self {
            status,
            code,
            message: message.into(),
            ends_session,
        }
    }

    fn response(&self) -> HttpResponse {
        let body = serde_json::to_vec(&ErrorBody {
            protocol_version: PROTOCOL_VERSION,
            error: ErrorDescription {
                code: self.code,
                message: &self.message,
            },
        })
        .unwrap_or_else(|_| {
            b"{\"error\":{\"code\":\"internal\",\"message\":\"encoding failed\"}}".to_vec()
        });
        HttpResponse::json(self.status, body)
    }
}
