//! Workbench client initialization
//! ===============================
//!
//! Defines [`WbClient`] and its endpoint configuration. Call orchestration,
//! protocol validation, and framed I/O live in the sibling `call`, `protocol`,
//! and `transport` modules.

use std::{
    net::{IpAddr, Ipv4Addr, SocketAddr},
    num::{NonZeroU16, NonZeroU32},
};

use enfusion_logistics::launch::RunningRun;

use crate::{WorkbenchIdentity, workbench::dispatch::DispatchIdentity};

/// Connection settings for the Workbench NET API. Every call opens and
/// closes its own TCP connection - the server does not multiplex - so this
/// type carries no socket state.
///
/// Use [`Self::inspect_project`] to reach an open Workbench.
//
// Typed endpoints hang off the tier facets `native`, `stock` and `helper`, so
// every callsite shows which tier it depends on. A client dispatches only for
// a Workbench proven by inspection or by its retained launch. The facets are
// hidden from the docs because a raw call skips `workbench::operation`.
#[derive(Debug)]
pub struct WbClient {
    host: SocketAddr,
    client_id: String,
    dispatch_identity: Option<DispatchIdentity>,
}

impl Default for WbClient {
    fn default() -> Self {
        Self::new(None, None, None)
    }
}

impl WbClient {
    /// Default loopback address for the Workbench NET API.
    pub const DEFAULT_HOST: IpAddr = IpAddr::V4(Ipv4Addr::LOCALHOST);

    /// Default port for the Workbench NET API.
    pub const DEFAULT_PORT: u16 = 5775;

    const DEFAULT_CLIENT_ID: &'static str = "enfusion-workbench-client";

    #[must_use]
    pub fn new(host: Option<IpAddr>, port: Option<u16>, client_id: Option<String>) -> Self {
        Self {
            host: SocketAddr::new(
                host.unwrap_or(Self::DEFAULT_HOST),
                port.unwrap_or(Self::DEFAULT_PORT),
            ),
            client_id: client_id.unwrap_or_else(|| Self::DEFAULT_CLIENT_ID.to_string()),
            dispatch_identity: None,
        }
    }

    /// Construct the identity-guarded client for an exact retained launch.
    ///
    /// No launch role or origin is accepted here. Those are provenance for
    /// the launcher; protocol authority comes from the retained child handle.
    pub(in crate::workbench) fn for_retained_run(
        running: &RunningRun,
        port: NonZeroU16,
        client_id: Option<String>,
    ) -> Self {
        Self {
            host: SocketAddr::new(Self::DEFAULT_HOST, port.get()),
            client_id: client_id.unwrap_or_else(|| Self::DEFAULT_CLIENT_ID.to_string()),
            dispatch_identity: Some(DispatchIdentity::Retained(WorkbenchIdentity::new(
                running.pid(),
                running.launch_id().to_string(),
            ))),
        }
    }

    pub(in crate::workbench) fn for_inspected_process(
        &self,
        port: NonZeroU16,
        pid: NonZeroU32,
        created: u64,
    ) -> Self {
        Self {
            host: SocketAddr::new(Self::DEFAULT_HOST, port.get()),
            client_id: self.client_id.clone(),
            dispatch_identity: Some(DispatchIdentity::Attached { pid, created }),
        }
    }

    #[must_use]
    pub const fn host(&self) -> IpAddr {
        self.host.ip()
    }

    #[must_use]
    pub const fn port(&self) -> u16 {
        self.host.port()
    }

    /// The five engine built-ins - available on every running Workbench.
    #[doc(hidden)]
    #[must_use]
    pub const fn native(&self) -> crate::Native<'_> {
        crate::Native { client: self }
    }

    /// Stock script handlers - available whenever game scripts are loaded.
    #[doc(hidden)]
    #[must_use]
    pub const fn stock(&self) -> crate::Stock<'_> {
        crate::Stock { client: self }
    }

    /// The scene-CRUD helper add-on - only present when the Workbench was
    /// launched with the helper in `-addons` (the launcher's
    /// `WorkbenchOptions` carries the flag).
    #[doc(hidden)]
    #[must_use]
    pub const fn helper(&self) -> crate::Helper<'_> {
        crate::Helper { client: self }
    }

    pub(super) const fn socket_addr(&self) -> SocketAddr {
        self.host
    }

    pub(super) fn client_id(&self) -> &str {
        &self.client_id
    }

    pub(crate) const fn retained_identity(&self) -> Option<&WorkbenchIdentity> {
        match self.dispatch_identity.as_ref() {
            Some(DispatchIdentity::Retained(identity)) => Some(identity),
            Some(DispatchIdentity::Attached { .. }) | None => None,
        }
    }

    pub(super) const fn dispatch_identity(&self) -> Option<&DispatchIdentity> {
        self.dispatch_identity.as_ref()
    }
}
