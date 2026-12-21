//! Enforce builtins
//! ================
//!
//! Typed wrappers over [`crate::WbClient::call`], one module per
//! surface grouping in `docs/NET_API.md` / `docs/AUTOMATION_TARGETS.md`,
//! organized into three **tier facets** so every callsite shows what it
//! depends on:
//!
//! - [`WbClient::native`] → [`Native`] — all six engine built-ins,
//!   present on every running Workbench, no scripts involved. A documented
//!   seventh name, `EvaluateScript`, is not dispatched by the server and
//!   deliberately has no wrapper; see `docs/NET_API.md` §2.
//! - [`WbClient::stock`] → [`Stock`] — stock script handlers
//!   (projects, resources, prefabs, materials, asset pipeline);
//!   present whenever the game's shipped scripts are loaded, i.e.
//!   effectively always on a normal launch.
//!
//! The third tier, the `EWC_*` helper add-on, lives in
//! [`super::installed`]: it is **absent unless launched with the add-on**,
//! so it is grouped with the payload that installs it rather than with the
//! surfaces that are always there.
//!
//! Every method is a thin wrapper: a discoverable, compile-time-checked
//! name and a typed request/response shape, instead of a bare string handed
//! to [`crate::WbClient::call_raw`]. Nothing here holds state; the
//! facets are `Copy` views borrowing the client.
//!
//! **Schema provenance** (per the evidence policy in `docs/README.md`):
//!
//! - [`net_api_builtins`] — all six natives, with live-verified
//!   behavior. The documented but unavailable `EvaluateScript` has no wrapper.
//! - [`projects`], [`resources`], [`prefabs`], [`materials`], [`export`]
//!   — stock script handlers; field names read directly from the shipped
//!   handler sources (`[SRC]`), several verified live. Some generic project,
//!   resource, and prefab queries are co-located under
//!   `EnfusionBlenderTools/*`; they are classified by behavior rather than
//!   directory name. Blender integrations, importers, exporters, and
//!   interchange formats remain unsupported.
//!
//! [`crate::WbClient::call_raw`] remains a protocol escape hatch for
//! general Workbench handlers that are not part of the typed surface.

pub mod export;
pub mod materials;
pub mod net_api_builtins;
pub mod prefabs;
pub mod projects;
pub mod resources;
mod stock;

use crate::WbClient;

pub use stock::Stock;

/// The native tier: engine built-ins, available on every running Workbench.
/// Methods in [`net_api_builtins`].
#[derive(Debug, Clone, Copy)]
pub struct Native<'c> {
    pub(crate) client: &'c WbClient,
}
