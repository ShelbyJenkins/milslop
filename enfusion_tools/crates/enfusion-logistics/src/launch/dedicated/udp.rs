//! enfusion-logistics - UDP binding reservation
//! ===================================
//!
//! Reserves a dedicated-server endpoint across fallible preparation and
//! releases it only at the close-to-spawn handoff.

use std::{
    io,
    net::{IpAddr, UdpSocket},
    num::NonZeroU16,
};

#[must_use = "dropping the reservation releases the UDP binding"]
pub struct UdpReservation {
    _socket: UdpSocket,
    port: NonZeroU16,
}

impl UdpReservation {
    pub fn reserve(address: IpAddr, requested_port: Option<NonZeroU16>) -> Result<Self, io::Error> {
        let socket = UdpSocket::bind((address, requested_port.map_or(0, NonZeroU16::get)))?;
        let port = match requested_port {
            Some(port) => port,
            None => NonZeroU16::new(socket.local_addr()?.port())
                .ok_or_else(|| io::Error::other("the operating system allocated UDP port zero"))?,
        };
        Ok(Self {
            _socket: socket,
            port,
        })
    }
    pub const fn port(&self) -> NonZeroU16 {
        self.port
    }
}
