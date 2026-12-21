//! Placement and restoration of the World Editor perspective camera.

use std::{
    io,
    num::NonZeroU32,
    sync::{
        Arc,
        atomic::{AtomicU64, Ordering},
    },
    time::Duration,
};

use serde::{Deserialize, Serialize};
use serde_json::json;
use tokio::{runtime::Handle, sync::OwnedMutexGuard};

use crate::Workbench;

/// Observed perspective view in world space (meters, Y up).
#[derive(Debug, Serialize, Deserialize)]
pub struct CameraState {
    pub position: [f32; 3],
    pub forward: [f32; 3],
    pub up: [f32; 3],
    pub vertical_fov_deg: f32,
}

#[derive(Serialize)]
pub struct ScreenshotOptions {
    pub pixels: NonZeroU32,
    pub world_grid: bool,
}

#[derive(Deserialize)]
pub struct WorldGrid {
    pub spacing_m: Option<NonZeroU32>,
    pub height_agl_m: Option<f32>,
    pub center: Option<[f32; 3]>,
    // JsonApiStruct omits empty arrays, including in a sky-only view.
    #[serde(default)]
    pub intersections: Vec<GridIntersection>,
    /// Endpoints and marker screen positions use ten-thousandths of each viewport axis.
    #[serde(default)]
    pub segments: Vec<f32>,
}

#[derive(Deserialize)]
pub struct GridIntersection {
    pub position: [f32; 3],
    pub screen: [f32; 2],
}

#[derive(Debug, Serialize, Deserialize)]
#[serde(try_from = "LookAtFields")]
pub struct CameraLookAt {
    target: [f32; 3],
    #[serde(skip_serializing_if = "Option::is_none")]
    position: Option<[f32; 3]>,
    #[serde(skip_serializing_if = "Option::is_none")]
    vertical_fov_deg: Option<f32>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LookAtFields {
    target: [f32; 3],
    position: Option<[f32; 3]>,
    vertical_fov_deg: Option<f32>,
}

impl CameraLookAt {
    /// Aim at a world-space point. Omitted position and FOV retain the current values.
    pub fn new(
        target: [f32; 3],
        position: Option<[f32; 3]>,
        vertical_fov_deg: Option<f32>,
    ) -> Result<Self, &'static str> {
        if !target
            .iter()
            .chain(position.iter().flatten())
            .all(|v| v.is_finite())
        {
            return Err("camera coordinates must be finite");
        }
        if position == Some(target) {
            return Err("camera position and target must differ");
        }
        if vertical_fov_deg.is_some_and(|v| !(1.0..=179.0).contains(&v)) {
            return Err("vertical_fov_deg must be between 1 and 179");
        }
        Ok(Self {
            target,
            position,
            vertical_fov_deg,
        })
    }
}

impl TryFrom<LookAtFields> for CameraLookAt {
    type Error = &'static str;

    fn try_from(fields: LookAtFields) -> Result<Self, Self::Error> {
        Self::new(fields.target, fields.position, fields.vertical_fov_deg)
    }
}

#[derive(Deserialize)]
pub struct CameraReply {
    pub status: String,
    pub message: String,
    pub camera: Option<CameraState>,
    pub world_grid: Option<WorldGrid>,
}

impl CameraReply {
    pub fn observed(self) -> io::Result<CameraState> {
        self.camera
            .ok_or_else(|| io::Error::other("Workbench did not return a camera state"))
    }
}

/// Holds the native snapshot until the caller keeps the placement or restores it.
#[must_use]
pub struct CameraPlacement {
    workbench: Arc<Workbench>,
    guard: Option<OwnedMutexGuard<Option<String>>>,
    runtime: Handle,
}

impl Workbench {
    async fn camera_call(&self, request: impl Serialize) -> io::Result<CameraReply> {
        let reply: CameraReply = self
            .client()
            .call("EWC_Camera", request, None)
            .await
            .map_err(io::Error::other)?;
        match reply.status.as_str() {
            "ok" | "pending" | "restored" => Ok(reply),
            "missing" => Err(io::Error::new(
                io::ErrorKind::NotFound,
                "Workbench lost the original camera snapshot",
            )),
            _ => Err(io::Error::new(io::ErrorKind::InvalidInput, reply.message)),
        }
    }

    pub async fn camera_state(&self) -> io::Result<CameraState> {
        self.recover_idle_camera().await?;
        self.camera_call(json!({"action":"get"})).await?.observed()
    }

    /// Even a camera read retries an unresolved restoration.
    pub fn camera_restore_pending(&self) -> bool {
        !self
            .camera_restore
            .try_lock()
            .is_ok_and(|slot| slot.is_none())
    }

    pub(crate) async fn recover_idle_camera(&self) -> io::Result<()> {
        if let Ok(mut guard) = self.camera_restore.try_lock() {
            CameraPlacement::rollback(self, &mut guard).await?;
        }
        Ok(())
    }

    /// Applies an edit-mode placement and waits for the renderer to observe it.
    pub async fn place_camera(
        self: &Arc<Self>,
        view: &CameraLookAt,
    ) -> io::Result<CameraPlacement> {
        self.prepare_capture(Some(view), false)
            .await?
            .ok_or_else(|| io::Error::other("Missing requested camera placement"))
    }

    async fn visualizers_visible(&self) -> io::Result<bool> {
        if self
            .client()
            .helper()
            .world_binding()
            .await
            .map_err(io::Error::other)?
            .in_play_mode
        {
            return Ok(false);
        }
        self.uia()
            .map_err(io::Error::other)?
            .visualizers_visible()
            .await
    }

    /// Hold any temporary view changes under the same token until the screenshot finishes.
    pub async fn prepare_capture(
        self: &Arc<Self>,
        view: Option<&CameraLookAt>,
        hide_visualizers: bool,
    ) -> io::Result<Option<CameraPlacement>> {
        #[derive(Serialize)]
        struct Place<'a> {
            action: &'static str,
            token: &'a str,
            hide_visualizers: bool,
            #[serde(flatten)]
            view: Option<&'a CameraLookAt>,
        }
        static NEXT: AtomicU64 = AtomicU64::new(1);
        if view.is_none() && !hide_visualizers {
            return Ok(None);
        }
        let mut guard = self.camera_restore.clone().try_lock_owned().map_err(|_| {
            io::Error::new(io::ErrorKind::WouldBlock, "a camera placement is active")
        })?;
        CameraPlacement::rollback(self, &mut guard).await?;
        let hide_visualizers = hide_visualizers && self.visualizers_visible().await?;
        if view.is_none() && !hide_visualizers {
            return Ok(None);
        }
        *guard = Some(format!(
            "{}-{}",
            std::process::id(),
            NEXT.fetch_add(1, Ordering::Relaxed)
        ));
        let mut placement = CameraPlacement {
            workbench: self.clone(),
            guard: Some(guard),
            runtime: Handle::current(),
        };
        let placed = async {
            let request = Place {
                action: "place",
                token: placement.token(),
                hide_visualizers,
                view,
            };
            if let Err(error) = self.camera_call(request).await {
                // A native refusal of "place" precedes any mutation.
                if error.kind() == io::ErrorKind::InvalidInput {
                    placement.release();
                }
                return Err(error);
            }
            CameraPlacement::wait(self, placement.token(), "settled").await
        }
        .await;
        if let Err(error) = placed {
            if placement.guard.is_some() {
                placement
                    .restore()
                    .await
                    .map_err(|restore| io::Error::other(format!("{error}; {restore}")))?;
            }
            return Err(error);
        }
        Ok(Some(placement))
    }
}

impl CameraPlacement {
    pub(crate) fn token(&self) -> &str {
        self.guard
            .as_deref()
            .and_then(Option::as_deref)
            .expect("active camera placement")
    }

    fn release(&mut self) {
        if let Some(mut guard) = self.guard.take() {
            *guard = None;
        }
    }

    async fn wait(workbench: &Workbench, token: &str, action: &str) -> io::Result<CameraState> {
        let deadline = tokio::time::Instant::now() + Duration::from_secs(5);
        loop {
            let reply = workbench
                .camera_call(json!({"action":action,"token":token}))
                .await?;
            if reply.status != "pending" {
                return reply.observed();
            }
            if tokio::time::Instant::now() >= deadline {
                return Err(io::Error::other(
                    "Workbench did not render a new camera frame",
                ));
            }
            tokio::time::sleep(Duration::from_millis(30)).await;
        }
    }

    pub async fn keep(mut self) -> io::Result<CameraState> {
        match Self::wait(&self.workbench, self.token(), "finish").await {
            Ok(state) => {
                self.release();
                Ok(state)
            }
            Err(error) => {
                self.restore()
                    .await
                    .map_err(|restore| io::Error::other(format!("{error}; {restore}")))?;
                Err(error)
            }
        }
    }

    pub async fn restore(mut self) -> io::Result<()> {
        let guard = self.guard.as_mut().expect("active camera placement");
        let result = Self::rollback(&self.workbench, guard).await;
        self.guard.take();
        result
    }

    async fn rollback(workbench: &Workbench, slot: &mut Option<String>) -> io::Result<()> {
        let Some(token) = slot.as_deref() else {
            return Ok(());
        };
        let attempt = || async {
            let reply = workbench
                .camera_call(json!({"action":"restore","token":token}))
                .await?;
            if reply.status != "restored" {
                Self::wait(workbench, token, "finish_restore").await?;
            }
            Ok::<_, io::Error>(())
        };
        let mut result = attempt().await;
        if result
            .as_ref()
            .is_err_and(|err| err.kind() != io::ErrorKind::NotFound)
        {
            tokio::time::sleep(Duration::from_millis(100)).await;
            result = attempt().await;
        }
        // Keep an unresolved token on this Workbench so the next call can recover.
        if result.is_ok()
            || result
                .as_ref()
                .is_err_and(|err| err.kind() == io::ErrorKind::NotFound)
        {
            *slot = None;
        }
        result
            .map_err(|e| io::Error::other(format!("camera restoration could not be verified: {e}")))
    }
}

impl Drop for CameraPlacement {
    fn drop(&mut self) {
        if let Some(mut guard) = self.guard.take() {
            let workbench = self.workbench.clone();
            self.runtime.spawn(async move {
                let _ = Self::rollback(&workbench, &mut guard).await;
            });
        }
    }
}
