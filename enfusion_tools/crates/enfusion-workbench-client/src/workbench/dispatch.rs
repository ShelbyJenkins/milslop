//! Endpoint identity evidence around one Workbench dispatch.

use std::{
    net::{SocketAddr, SocketAddrV4},
    num::{NonZeroU16, NonZeroU32},
};

use enfusion_logistics::launch::runtime::host::{
    ProcessExitWatch, engine_processes, ipv4_tcp_connection_owner, tcp_listeners,
};
use thiserror::Error;
use tokio::net::TcpStream;

use super::*;

/// Host proof that the NET API endpoint still belongs to the retained launch.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct EndpointIdentityObservation {
    pub pid: NonZeroU32,
    pub launch_id: String,
    pub port: NonZeroU16,
}

#[derive(Debug, Error)]
pub enum EndpointIdentityErr {
    #[error("managed Workbench operations require the IPv4 loopback host, not '{observed}'")]
    NonLocalHost { observed: String },
    #[error("managed Workbench operations require a nonzero NET API port")]
    ZeroPort,
    #[error("could not read host evidence for {purpose}: {source}")]
    HostEvidence {
        purpose: &'static str,
        #[source]
        source: std::io::Error,
    },
    #[error("no IPv4 loopback listener owns managed endpoint port {port}")]
    ListenerMissing { port: NonZeroU16 },
    #[error("managed endpoint port {port} has no attributable owning pid")]
    ListenerUnattributed { port: NonZeroU16 },
    #[error("managed endpoint port {port} belongs to pid {observed}, expected pid {expected}")]
    ListenerOwnerMismatch {
        port: NonZeroU16,
        expected: NonZeroU32,
        observed: NonZeroU32,
    },
    #[error("connected NET API peer {peer} has no attributable owning pid")]
    ConnectedPeerUnattributed { peer: SocketAddrV4 },
    #[error("connected NET API peer {peer} belongs to pid {observed}, expected pid {expected}")]
    ConnectedPeerMismatch {
        peer: SocketAddrV4,
        expected: NonZeroU32,
        observed: NonZeroU32,
    },
    #[error("retained Workbench pid {pid} is absent from the current engine process snapshot")]
    ProcessMissing { pid: NonZeroU32 },
    #[error("retained pid {pid} now names process image '{observed}', not Workbench")]
    UnexpectedProcessImage { pid: NonZeroU32, observed: String },
    #[error("retained Workbench pid {pid} has no readable argv identity")]
    ProcessIdentityUnreadable { pid: NonZeroU32 },
    #[error("retained pid {pid} now carries a different launch identity")]
    LaunchIdMismatch {
        pid: NonZeroU32,
        expected: String,
        observed: Option<String>,
    },
    #[error("cannot prove attached Workbench pid {pid} is still the inspected process")]
    AttachedProcessChanged { pid: NonZeroU32 },
    #[error("endpoint identity changed across dispatch")]
    ChangedAcrossDispatch,
}

#[derive(Debug)]
pub enum DispatchIdentity {
    Retained(WorkbenchIdentity),
    Attached { pid: NonZeroU32, created: u64 },
}

impl DispatchIdentity {
    pub fn verify_endpoint(&self, client: &WbClient) -> Result<(), EndpointIdentityErr> {
        match self {
            Self::Retained(identity) => observe_endpoint_identity(client, identity).map(|_| ()),
            Self::Attached { pid, .. } => {
                let port = loopback_api_port(client)?;
                self.verify_process()?;
                verify_listener(port, *pid)?;
                self.verify_process()
            }
        }
    }

    pub fn verify_connected_peer(
        &self,
        client: &WbClient,
        stream: &TcpStream,
    ) -> Result<(), EndpointIdentityErr> {
        match self {
            Self::Retained(identity) => {
                verify_connected_peer(stream, identity.pid())?;
                self.verify_process()
            }
            Self::Attached { pid, .. } => {
                verify_connected_peer(stream, *pid)?;
                self.verify_endpoint(client)
            }
        }
    }

    /// Whether an attached Workbench has exited. The owner of a retained
    /// launch watches its own child.
    pub fn exited(&self) -> bool {
        matches!(self, Self::Attached { pid, created } if !runs_as_created(*pid, *created))
    }

    fn verify_process(&self) -> Result<(), EndpointIdentityErr> {
        match self {
            Self::Retained(identity) => verify_process_identity(identity),
            Self::Attached { pid, created } if runs_as_created(*pid, *created) => Ok(()),
            Self::Attached { pid, .. } => {
                Err(EndpointIdentityErr::AttachedProcessChanged { pid: *pid })
            }
        }
    }
}

/// Whether `pid` still names the running process created at `created`. An
/// exited process keeps its creation time while any handle to it is open.
pub fn runs_as_created(pid: NonZeroU32, created: u64) -> bool {
    ProcessExitWatch::attach(pid, created).is_ok()
}

pub fn observe_endpoint_identity(
    client: &WbClient,
    identity: &WorkbenchIdentity,
) -> Result<EndpointIdentityObservation, EndpointIdentityErr> {
    let port = loopback_api_port(client)?;
    verify_listener(port, identity.pid())?;
    verify_process_identity(identity)?;
    Ok(EndpointIdentityObservation {
        pid: identity.pid(),
        launch_id: identity.launch_id().to_string(),
        port,
    })
}

fn loopback_api_port(client: &WbClient) -> Result<NonZeroU16, EndpointIdentityErr> {
    if client.host() != WbClient::DEFAULT_HOST {
        return Err(EndpointIdentityErr::NonLocalHost {
            observed: client.host().to_string(),
        });
    }
    NonZeroU16::new(client.port()).ok_or(EndpointIdentityErr::ZeroPort)
}

fn verify_listener(port: NonZeroU16, pid: NonZeroU32) -> Result<(), EndpointIdentityErr> {
    let listeners = tcp_listeners().map_err(|source| EndpointIdentityErr::HostEvidence {
        purpose: "managed endpoint listener ownership",
        source,
    })?;
    let mut matching = listeners
        .iter()
        .filter(|entry| entry.port == port && !entry.v6 && entry.loopback_reachable)
        .peekable();
    if matching.peek().is_none() {
        return Err(EndpointIdentityErr::ListenerMissing { port });
    }
    for listener in matching {
        let owner = listener
            .pid
            .ok_or(EndpointIdentityErr::ListenerUnattributed { port })?;
        if owner != pid {
            return Err(EndpointIdentityErr::ListenerOwnerMismatch {
                port,
                expected: pid,
                observed: owner,
            });
        }
    }
    Ok(())
}

fn verify_connected_peer(stream: &TcpStream, pid: NonZeroU32) -> Result<(), EndpointIdentityErr> {
    let local = loopback_socket(stream.local_addr())?;
    let peer = loopback_socket(stream.peer_addr())?;
    let owner = ipv4_tcp_connection_owner(peer, local)
        .map_err(|source| EndpointIdentityErr::HostEvidence {
            purpose: "connected Workbench peer ownership",
            source,
        })?
        .ok_or(EndpointIdentityErr::ConnectedPeerUnattributed { peer })?;
    if owner != pid {
        return Err(EndpointIdentityErr::ConnectedPeerMismatch {
            peer,
            expected: pid,
            observed: owner,
        });
    }
    Ok(())
}

fn loopback_socket(
    address: std::io::Result<SocketAddr>,
) -> Result<SocketAddrV4, EndpointIdentityErr> {
    let address = address.map_err(|source| EndpointIdentityErr::HostEvidence {
        purpose: "connected Workbench socket addresses",
        source,
    })?;
    if let SocketAddr::V4(loopback) = address
        && loopback.ip().is_loopback()
    {
        return Ok(loopback);
    }
    Err(EndpointIdentityErr::NonLocalHost {
        observed: address.ip().to_string(),
    })
}

fn verify_process_identity(identity: &WorkbenchIdentity) -> Result<(), EndpointIdentityErr> {
    let processes = engine_processes().map_err(|source| EndpointIdentityErr::HostEvidence {
        purpose: "Workbench argv identity",
        source,
    })?;
    let process = processes
        .into_iter()
        .find(|process| process.process.pid == identity.pid())
        .ok_or(EndpointIdentityErr::ProcessMissing {
            pid: identity.pid(),
        })?;
    if !process.process.is_workbench() {
        return Err(EndpointIdentityErr::UnexpectedProcessImage {
            pid: identity.pid(),
            observed: process.process.image,
        });
    }
    let evidence = process
        .evidence
        .ok_or(EndpointIdentityErr::ProcessIdentityUnreadable {
            pid: identity.pid(),
        })?;
    let observed = evidence.markers.launch_id;
    if observed.as_deref() != Some(identity.launch_id()) {
        return Err(EndpointIdentityErr::LaunchIdMismatch {
            pid: identity.pid(),
            expected: identity.launch_id().to_string(),
            observed,
        });
    }
    Ok(())
}

/// Endpoint identity evidence spanning one helper dispatch.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkbenchDispatchEvidence {
    pub endpoint_before: EndpointIdentityObservation,
    pub endpoint_after: Option<EndpointIdentityObservation>,
}
