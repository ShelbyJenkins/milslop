//! Operations built on the operation path.
//!
//! Code here reaches Workbench only through the `Change` and `Read` of
//! [`crate::workbench`]. Each operation's helper handler lives in `scripts/`.

mod entity;
mod entity_list;
mod layer;
mod resource_search;
mod selection;
mod terrain;
mod world_query;

pub use entity::{
    ArrayItem, ComponentEdited, EntityArrayEdited, EntityArrayItems, EntityClassEdited,
    EntityComponents, EntityCreated, EntityDeleted, EntityDuplicated, EntityEdited, EntityInfo,
    EntityProperties, EntityProperty, EntityPropertyKey, EntityWorldTransform, Property,
    PropertyEdited, PropertyOrigin,
};
pub use entity_list::{EntityList, EntityPage, ListedEntity};
pub use layer::{
    ActiveLayer, LayerActivated, LayerInfo, LayerLock, LayerLockChanged, ListedLayer, WorldLayers,
};
pub use resource_search::{FoundResource, ResourcePage, ResourceSearch};
pub use selection::SelectionChanged;
pub use terrain::{TerrainBounds, TerrainGrid, TerrainHeight};
pub use world_query::{
    QueryScope, RadiusFilter, RadiusMatches, TraceHit, TraceShape, TraceTarget, WorldTrace,
};
