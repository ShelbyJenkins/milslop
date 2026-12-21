//! Scheduler internals behind the [`crate::api`] surface.
//!
//! This directory is implementation layout, not API. Nothing outside the
//! crate can name these modules; the crate's public surface is what `api`
//! defines plus what `lib.rs` re-exports from here. Files here may freely
//! reorganize without an API conversation, and code that shares a type's
//! private members lives in that type's defining module subtree.

mod error;
mod fleet;
mod model;

pub use error::*;
pub use fleet::*;
pub use model::*;
