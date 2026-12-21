//! Heightmap measurements in World Editor coordinates, in metres.

use std::num::NonZeroU16;

use serde::{Deserialize, Serialize};

use crate::{CallErr, NotDone, Outcome, WorkbenchInspection, workbench::Read};

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found", rename_all(deserialize = "camelCase"))]
pub struct TerrainBounds {
    pub min: [f32; 3],
    pub max: [f32; 3],
    /// Heightmap resolution along X and Z.
    pub resolution: [u32; 2],
    pub cell_size: f32,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "found")]
pub struct TerrainHeight {
    pub height: f32,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(tag = "state", rename = "sampled")]
pub struct TerrainGrid {
    /// X and Z of the first sample.
    pub origin: [f32; 2],
    pub spacing: f32,
    pub columns: u32,
    pub rows: u32,
    /// Row by row. Rows advance along +Z and X increases within a row.
    pub heights: Vec<f32>,
}

struct Bounds;

impl Read for Bounds {
    const HANDLER: &'static str = "EWC_TerrainBounds";
    type Request = ();
    type Reply = TerrainBounds;

    fn request(&self) {}
}

#[derive(Clone, Copy, Serialize)]
struct TerrainPoint {
    x: f32,
    z: f32,
}

impl TerrainPoint {
    fn new(x: f32, z: f32) -> Result<Self, NotDone> {
        if x.is_finite() && z.is_finite() {
            Ok(Self { x, z })
        } else {
            Err(NotDone::Refused {
                code: "invalid-request".into(),
                message: "X and Z must be finite coordinates".into(),
            })
        }
    }
}

impl Read for TerrainPoint {
    const HANDLER: &'static str = "EWC_TerrainHeight";
    type Request = Self;
    type Reply = TerrainHeight;

    fn request(&self) -> Self {
        *self
    }
}

#[derive(Clone, Copy, Serialize)]
#[serde(rename_all = "camelCase")]
struct Sample {
    #[serde(flatten)]
    center: TerrainPoint,
    half_extent: f32,
    step: NonZeroU16,
}

impl Read for Sample {
    const HANDLER: &'static str = "EWC_TerrainSample";
    type Request = Self;
    type Reply = TerrainGrid;

    fn request(&self) -> Self {
        *self
    }
}

impl WorkbenchInspection<'_> {
    pub async fn terrain_bounds(&self) -> Result<Outcome<TerrainBounds>, CallErr> {
        self.read(&Bounds).await
    }

    pub async fn terrain_height(&self, x: f32, z: f32) -> Result<Outcome<TerrainHeight>, CallErr> {
        match TerrainPoint::new(x, z) {
            Ok(point) => self.read(&point).await,
            Err(refusal) => Ok(Outcome::NotDone(refusal)),
        }
    }

    /// Read every `step`th heightmap point inside the square, counted from
    /// the terrain minimum.
    pub async fn terrain_sample(
        &self,
        x: f32,
        z: f32,
        half_extent: f32,
        step: NonZeroU16,
    ) -> Result<Outcome<TerrainGrid>, CallErr> {
        let center = match TerrainPoint::new(x, z) {
            Ok(point) => point,
            Err(refusal) => return Ok(Outcome::NotDone(refusal)),
        };
        if !(0.0..=f32::MAX).contains(&half_extent) {
            return Ok(Outcome::NotDone(NotDone::Refused {
                code: "invalid-request".into(),
                message: "Half-extent must be a finite distance of 0 m or more".into(),
            }));
        }
        self.read(&Sample {
            center,
            half_extent,
            step,
        })
        .await
    }
}
