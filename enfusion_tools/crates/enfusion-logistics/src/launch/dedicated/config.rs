//! enfusion-logistics - Dedicated-server configuration
//! =========================================
//!
//! The one serialization model shared by acquisition and hosted dedicated
//! sessions. Callers own policy; this module owns the engine's JSON shape and
//! the readiness marker that shape leads the server to emit.

use std::{
    net::{IpAddr, Ipv4Addr},
    num::NonZeroU16,
};

use crate::{AddonVersion, ModId};

use super::Admins;

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ServerConfig {
    bind_address: IpAddr,
    bind_port: NonZeroU16,
    /// Left out when absent, so Bohemia's backend detects the address the
    /// server registers under.
    #[serde(skip_serializing_if = "Option::is_none")]
    public_address: Option<Ipv4Addr>,
    public_port: NonZeroU16,
    game: ServerGameConfig,
}

impl ServerConfig {
    pub const ADDONS_READY_MARKER: &'static str = "Required addons are ready to use.";

    /// `public_address` is what the server registers with the backend for
    /// players to reach it at; `None` leaves the key out and the backend
    /// detects it. The public port is always the bound one.
    pub const fn new(
        endpoint: ServerEndpoint,
        public_address: Option<Ipv4Addr>,
        game: ServerGameConfig,
    ) -> Self {
        Self {
            bind_address: endpoint.address,
            bind_port: endpoint.port,
            public_address,
            public_port: endpoint.port,
            game,
        }
    }
}

#[derive(Clone, Copy)]
pub struct ServerEndpoint {
    address: IpAddr,
    port: NonZeroU16,
}

impl ServerEndpoint {
    pub const fn new(address: IpAddr, port: NonZeroU16) -> Self {
        Self { address, port }
    }
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ServerGameConfig {
    pub name: String,
    pub password: String,
    pub password_admin: String,
    #[serde(skip_serializing_if = "Admins::is_empty")]
    pub admins: Admins,
    pub scenario_id: String,
    pub max_players: NonZeroU16,
    pub visible: bool,
    pub game_properties: ServerGameProperties,
    pub mods: Vec<ServerModConfig>,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ServerGameProperties {
    pub fast_validation: bool,
    #[serde(rename = "battlEye")]
    pub battleye: bool,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ServerModConfig {
    pub mod_id: ModId,
    pub name: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub version: Option<AddonVersion>,
}
