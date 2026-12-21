//! Workbench NET API transport
//! ===========================
//!
//! Owns TCP connection setup, bounded length-prefixed framing, stage
//! timeouts, and the request flush boundary. It exchanges an already encoded
//! request for raw envelope fields and does not inspect JSON or dispatcher
//! status values.

use std::{net::SocketAddr, pin::pin, time::Duration};

use tokio::{
    io::{AsyncReadExt, AsyncWriteExt},
    net::TcpStream,
    sync::oneshot,
    time::{Instant, timeout},
};

use super::protocol::{EncodedRequest, RawEnvelope};

/// How far a request had progressed when transport failed.
///
/// The phase decides what a failure proves about remote dispatch. Before the
/// complete frame is flushed, the handler almost certainly did not receive
/// it. After the flush boundary, local cancellation or I/O failure is not
/// evidence that remote execution stopped.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum WirePhase {
    /// Connected, but the complete request frame was not flushed.
    PreFlush,
    /// The complete request frame was flushed to the socket.
    PostFlush,
}

impl WirePhase {
    #[must_use]
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::PreFlush => "pre-flush",
            Self::PostFlush => "post-flush",
        }
    }
}

impl std::fmt::Display for WirePhase {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        formatter.write_str(self.as_str())
    }
}

/// Failures opening a NET API connection or exchanging its framed fields.
#[derive(Debug, thiserror::Error)]
pub enum TransportErr {
    /// The TCP connection attempt completed with an I/O failure.
    #[error("failed to connect to Workbench NET API at {addr}: {source}")]
    ConnectFailed {
        addr: SocketAddr,
        #[source]
        source: std::io::Error,
    },

    /// The connect stage exceeded its independent timeout budget.
    #[error("timed out connecting to Workbench NET API at {addr} after {timeout:?}")]
    ConnectTimedOut { addr: SocketAddr, timeout: Duration },

    /// An outbound handshake field exceeded the framing ceiling. This is
    /// checked before opening a connection.
    #[error(
        "outbound {field} for '{api_func}' was {actual} bytes, over the {max} byte framing limit"
    )]
    OutboundFrameTooLarge {
        api_func: String,
        field: &'static str,
        actual: usize,
        max: u32,
    },

    /// A response length prefix exceeded the framing ceiling.
    #[error(
        "response {field} for '{api_func}' was {actual} bytes, over the {max} byte framing limit"
    )]
    ResponseFrameTooLarge {
        api_func: String,
        field: &'static str,
        actual: u32,
        max: u32,
    },

    /// Any socket failure after the TCP connection opened.
    #[error("i/o error ({phase}) talking to Workbench NET API during '{api_func}': {source}")]
    Io {
        api_func: String,
        #[source]
        source: std::io::Error,
        phase: WirePhase,
    },

    /// The connected exchange exceeded its independent timeout budget.
    #[error("call to '{api_func}' timed out ({phase}) after {timeout:?}")]
    TimedOut {
        api_func: String,
        timeout: Duration,
        phase: WirePhase,
    },

    /// The Workbench process exited before it replied. Its crash reporter
    /// inherits the connection, so the socket itself reports nothing.
    #[error("the Workbench process exited ({phase}) during '{api_func}'")]
    PeerExited { api_func: String, phase: WirePhase },
}

impl TransportErr {
    /// Whether it is unknown if the complete request reached the handler.
    #[must_use]
    pub const fn dispatch_uncertain(&self) -> bool {
        matches!(
            self,
            Self::Io {
                phase: WirePhase::PostFlush,
                ..
            } | Self::TimedOut {
                phase: WirePhase::PostFlush,
                ..
            } | Self::PeerExited {
                phase: WirePhase::PostFlush,
                ..
            }
        )
    }

    /// Whether a mutating handler may have changed remote state despite the
    /// transport failure.
    #[must_use]
    pub const fn outcome_uncertain(&self) -> bool {
        self.dispatch_uncertain() || matches!(self, Self::ResponseFrameTooLarge { .. })
    }
}

/// Stateless execution context for one NET API exchange.
#[derive(Debug, Clone, Copy)]
pub(super) struct Transport<'client> {
    addr: SocketAddr,
    client_id: &'client str,
    timeout_budget: Duration,
}

impl<'client> Transport<'client> {
    const CONTENT_TYPE: &'static str = "JsonRPC";
    const PROTOCOL_VERSION: i32 = 1;
    const MAX_FRAME_LEN: u32 = 64 * 1024 * 1024;

    /// Default timeout applied independently to connect and exchange.
    const DEFAULT_TIMEOUT: Duration = Duration::from_secs(10);

    const EXIT_POLL: Duration = Duration::from_millis(250);

    #[must_use]
    pub(super) const fn new(
        addr: SocketAddr,
        client_id: &'client str,
        timeout_budget: Option<Duration>,
    ) -> Self {
        Self {
            addr,
            client_id,
            timeout_budget: match timeout_budget {
                Some(timeout_budget) => timeout_budget,
                None => Self::DEFAULT_TIMEOUT,
            },
        }
    }

    /// Validates the outgoing frame and opens a fresh connection.
    pub(super) async fn connect(
        self,
        request: &EncodedRequest<'_>,
    ) -> Result<TcpStream, TransportErr> {
        Self::validate_outbound(request.api_func(), "client id", self.client_id.as_bytes())?;
        Self::validate_outbound(
            request.api_func(),
            "content type",
            Self::CONTENT_TYPE.as_bytes(),
        )?;
        Self::validate_outbound(
            request.api_func(),
            "request payload",
            request.payload().as_bytes(),
        )?;

        match timeout(self.timeout_budget, TcpStream::connect(self.addr)).await {
            Ok(Ok(stream)) => Ok(stream),
            Ok(Err(source)) => Err(TransportErr::ConnectFailed {
                addr: self.addr,
                source,
            }),
            Err(_) => Err(TransportErr::ConnectTimedOut {
                addr: self.addr,
                timeout: self.timeout_budget,
            }),
        }
    }

    /// Exchanges one complete request/reply on the caller's connected socket.
    /// `peer_exited` is polled while the reply is awaited.
    pub(super) async fn exchange(
        self,
        mut stream: TcpStream,
        request: &EncodedRequest<'_>,
        flushed: Option<oneshot::Sender<()>>,
        peer_exited: impl Fn() -> bool,
    ) -> Result<RawEnvelope, TransportErr> {
        let mut phase = WirePhase::PreFlush;
        let started = Instant::now();
        let ended = {
            let mut exchange = pin!(Self::exchange_connected(
                &mut stream,
                self.client_id,
                request,
                &mut phase,
                flushed
            ));
            loop {
                let left = self.timeout_budget.saturating_sub(started.elapsed());
                match timeout(left.min(Self::EXIT_POLL), exchange.as_mut()).await {
                    Ok(result) => break Ok(result),
                    Err(_) if left <= Self::EXIT_POLL => break Err(false),
                    Err(_) if peer_exited() => break Err(true),
                    Err(_) => {}
                }
            }
        };
        let api_func = request.api_func().to_string();
        match ended {
            Ok(result) => result,
            Err(true) => Err(TransportErr::PeerExited { api_func, phase }),
            Err(false) => Err(TransportErr::TimedOut {
                api_func,
                timeout: self.timeout_budget,
                phase,
            }),
        }
    }

    async fn exchange_connected(
        stream: &mut TcpStream,
        client_id: &str,
        request: &EncodedRequest<'_>,
        phase: &mut WirePhase,
        flushed: Option<oneshot::Sender<()>>,
    ) -> Result<RawEnvelope, TransportErr> {
        Self::write_all(
            stream,
            &Self::PROTOCOL_VERSION.to_le_bytes(),
            request.api_func(),
            *phase,
        )
        .await?;
        Self::write_pascal_string(stream, client_id, request.api_func(), *phase).await?;
        Self::write_pascal_string(stream, Self::CONTENT_TYPE, request.api_func(), *phase).await?;
        Self::write_pascal_string(stream, request.payload(), request.api_func(), *phase).await?;
        stream.flush().await.map_err(|source| TransportErr::Io {
            api_func: request.api_func().to_string(),
            source,
            phase: *phase,
        })?;
        *phase = WirePhase::PostFlush;
        if let Some(flushed) = flushed {
            let _ = flushed.send(());
        }

        let status = Self::read_pascal_bytes(stream, request.api_func(), "status").await?;
        let payload = Self::read_pascal_bytes(stream, request.api_func(), "payload").await?;
        Ok(RawEnvelope::new(status, payload))
    }

    async fn write_pascal_string(
        stream: &mut TcpStream,
        value: &str,
        api_func: &str,
        phase: WirePhase,
    ) -> Result<(), TransportErr> {
        let bytes = value.as_bytes();
        let len = u32::try_from(bytes.len()).map_err(|_| TransportErr::OutboundFrameTooLarge {
            api_func: api_func.to_string(),
            field: "request field",
            actual: bytes.len(),
            max: Self::MAX_FRAME_LEN,
        })?;
        Self::write_all(stream, &len.to_le_bytes(), api_func, phase).await?;
        Self::write_all(stream, bytes, api_func, phase).await
    }

    async fn write_all(
        stream: &mut TcpStream,
        bytes: &[u8],
        api_func: &str,
        phase: WirePhase,
    ) -> Result<(), TransportErr> {
        stream
            .write_all(bytes)
            .await
            .map_err(|source| TransportErr::Io {
                api_func: api_func.to_string(),
                source,
                phase,
            })
    }

    async fn read_pascal_bytes(
        stream: &mut TcpStream,
        api_func: &str,
        field: &'static str,
    ) -> Result<Vec<u8>, TransportErr> {
        let mut len_bytes = [0_u8; 4];
        stream
            .read_exact(&mut len_bytes)
            .await
            .map_err(|source| TransportErr::Io {
                api_func: api_func.to_string(),
                source,
                phase: WirePhase::PostFlush,
            })?;

        let frame_len = u32::from_le_bytes(len_bytes);
        if frame_len > Self::MAX_FRAME_LEN {
            return Err(TransportErr::ResponseFrameTooLarge {
                api_func: api_func.to_string(),
                field,
                actual: frame_len,
                max: Self::MAX_FRAME_LEN,
            });
        }

        let len = usize::try_from(frame_len).map_err(|_| TransportErr::ResponseFrameTooLarge {
            api_func: api_func.to_string(),
            field,
            actual: frame_len,
            max: Self::MAX_FRAME_LEN,
        })?;
        let mut bytes = vec![0_u8; len];
        stream
            .read_exact(&mut bytes)
            .await
            .map_err(|source| TransportErr::Io {
                api_func: api_func.to_string(),
                source,
                phase: WirePhase::PostFlush,
            })?;
        Ok(bytes)
    }

    fn validate_outbound(
        api_func: &str,
        field: &'static str,
        bytes: &[u8],
    ) -> Result<(), TransportErr> {
        if bytes.len() > Self::MAX_FRAME_LEN as usize {
            return Err(TransportErr::OutboundFrameTooLarge {
                api_func: api_func.to_string(),
                field,
                actual: bytes.len(),
                max: Self::MAX_FRAME_LEN,
            });
        }
        Ok(())
    }
}
