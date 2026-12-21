//! Spatial queries against the runtime objects of the open World.

use std::num::NonZeroU32;

use serde::{Deserialize, Serialize};

use crate::{CallErr, ListedEntity, NotDone, Outcome, WorkbenchInspection, workbench::Read};

#[derive(Debug, Default, Serialize)]
#[serde(rename_all = "camelCase")]
#[cfg_attr(feature = "cli", derive(clap::Args))]
pub struct RadiusFilter {
    #[cfg_attr(feature = "cli", arg(long, value_enum, default_value_t = QueryScope::All))]
    pub scope: QueryScope,
    /// Case-sensitive substring of the entity class name.
    #[cfg_attr(feature = "cli", arg(long, default_value = ""))]
    pub class_name: String,
    /// Only objects with a visual object component.
    #[cfg_attr(feature = "cli", arg(long))]
    pub require_object: bool,
}

#[derive(Clone, Copy, Debug, Default, Serialize)]
#[cfg_attr(feature = "cli", derive(clap::ValueEnum))]
#[serde(rename_all = "lowercase")]
pub enum QueryScope {
    #[default]
    All,
    Static,
    Dynamic,
}

#[derive(Debug, Serialize, Deserialize)]
#[serde(
    tag = "state",
    rename = "listed",
    rename_all(deserialize = "camelCase")
)]
pub struct RadiusMatches {
    /// All matches, including those without an editor id and beyond the row limit.
    pub total_count: u32,
    pub without_editor_id: u32,
    #[serde(default)]
    pub entities: Vec<ListedEntity>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[cfg_attr(feature = "cli", derive(clap::ValueEnum))]
pub enum TraceTarget {
    Entities,
    Terrain,
    Ocean,
}

#[derive(Debug, Clone, Copy, Serialize)]
#[serde(transparent)]
pub struct TraceShape(Geometry);

impl TraceShape {
    pub const LINE: Self = Self(Geometry::Line);

    pub fn sphere(radius: f32) -> Result<Self, NotDone> {
        Ok(Self(Geometry::Sphere {
            radius: Radius::new(radius)?,
        }))
    }

    pub fn box_bounds(mins: [f32; 3], maxs: [f32; 3]) -> Result<Self, NotDone> {
        if !mins
            .into_iter()
            .zip(maxs)
            .all(|(min, max)| (0.0..=100_000.0).contains(&(max - min)))
        {
            return Err(invalid_request(
                "Box bounds must be finite and each max minus min must be in [0, 100000] m",
            ));
        }
        Ok(Self(Geometry::Box { mins, maxs }))
    }
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "traced")]
pub struct WorldTrace {
    pub fraction: f32,
    pub hit: Option<TraceHit>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(rename_all(deserialize = "camelCase"))]
pub struct TraceHit {
    /// Position of the swept shape's origin at impact.
    pub position: [f32; 3],
    pub normal: [f32; 3],
    pub distance: f32,
    pub entity_id: Option<String>,
    pub class_name: Option<String>,
    pub collider_name: String,
    pub material: String,
}

#[derive(Clone, Copy, Serialize)]
struct SphereQuery<'a> {
    center: [f32; 3],
    radius: Radius,
    limit: u32,
    #[serde(flatten)]
    filter: &'a RadiusFilter,
}

impl Read for SphereQuery<'_> {
    const HANDLER: &'static str = "EWC_WorldQueryRadius";
    type Request = Self;
    type Reply = RadiusMatches;

    fn request(&self) -> Self {
        *self
    }
}

#[derive(Debug, Clone, Copy, Serialize)]
#[serde(tag = "shape", rename_all = "lowercase")]
enum Geometry {
    Line,
    Sphere { radius: Radius },
    Box { mins: [f32; 3], maxs: [f32; 3] },
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct Trace {
    start: [f32; 3],
    end: [f32; 3],
    #[serde(flatten)]
    shape: TraceShape,
    entities: bool,
    terrain: bool,
    ocean: bool,
    #[serde(skip_serializing_if = "Option::is_none")]
    target_layers: Option<i32>,
}

impl Read for Trace {
    const HANDLER: &'static str = "EWC_WorldQueryTrace";
    type Request = Self;
    type Reply = WorldTrace;

    fn request(&self) -> Self {
        *self
    }
}

impl WorkbenchInspection<'_> {
    pub async fn world_query_radius(
        &self,
        center: [f32; 3],
        radius: f32,
        limit: u32,
        filter: &RadiusFilter,
    ) -> Result<Outcome<RadiusMatches>, CallErr> {
        if !center.into_iter().all(f32::is_finite) {
            return Ok(Outcome::NotDone(invalid_request(
                "The radius query center must be finite",
            )));
        }
        let radius = match Radius::new(radius) {
            Ok(radius) => radius,
            Err(refusal) => return Ok(Outcome::NotDone(refusal)),
        };
        if !(1..=100).contains(&limit) {
            return Ok(Outcome::NotDone(invalid_request(
                "The row limit must be in [1, 100]",
            )));
        }
        self.read(&SphereQuery {
            center,
            radius,
            limit,
            filter,
        })
        .await
    }

    pub async fn world_query_trace(
        &self,
        start: [f32; 3],
        end: [f32; 3],
        shape: TraceShape,
        targets: &[TraceTarget],
        target_layers: Option<NonZeroU32>,
    ) -> Result<Outcome<WorldTrace>, CallErr> {
        let delta = start
            .into_iter()
            .zip(end)
            .map(|(a, b)| f64::from(b) - f64::from(a));
        let squared_length: f64 = delta.map(|d| d * d).sum();
        if !(0.0..=100_000.0_f64.powi(2)).contains(&squared_length) {
            return Ok(Outcome::NotDone(invalid_request(
                "Trace endpoints must be finite and length must be in [0, 100000] m",
            )));
        }
        if targets.is_empty() {
            return Ok(Outcome::NotDone(invalid_request(
                "Choose at least one trace target",
            )));
        }
        self.read(&Trace {
            start,
            end,
            shape,
            entities: targets.contains(&TraceTarget::Entities),
            terrain: targets.contains(&TraceTarget::Terrain),
            ocean: targets.contains(&TraceTarget::Ocean),
            target_layers: target_layers.map(|mask| mask.get().cast_signed()),
        })
        .await
    }
}

#[derive(Debug, Clone, Copy, Serialize)]
struct Radius(f32);

impl Radius {
    fn new(value: f32) -> Result<Self, NotDone> {
        if (0.01..=50_000.0).contains(&value) {
            Ok(Self(value))
        } else {
            Err(invalid_request("Radius must be in [0.01, 50000] m"))
        }
    }
}

fn invalid_request(message: &str) -> NotDone {
    NotDone::Refused {
        code: "invalid-request".into(),
        message: message.into(),
    }
}
