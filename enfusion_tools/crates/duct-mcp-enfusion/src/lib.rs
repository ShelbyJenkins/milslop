//! duct-mcp-enfusion - Duct Tale MCP server for Windows
//! ====================================================
//!
//! Register `duct-tale-enfusion-mcp-proxy.exe` as the stdio MCP server.
//! Each [`Proxy`] connects to a shared [`Host`] over a named pipe. To start
//! the host, the proxy looks for `duct-tale-enfusion-host.exe` beside itself.
//!
//! See the [tool reference](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-mcp-enfusion/README.md#tools)
//! for Workbench, game, server and Workshop operations.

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
