#![cfg(windows)]

mod diagnostics;
mod games;
mod host;
mod operations;
#[path = "windows.rs"]
mod platform;
mod proxy;
mod tools;
mod workbench;

pub use host::Host;
pub use platform::EndpointName;
pub use proxy::Proxy;

pub(crate) const ORPHAN_GRACE: std::time::Duration = std::time::Duration::from_secs(30);
