//! The public callable Workbench handle.
//!
//! [`Workbench`] is the singleton for one live Workbench, owned by its
//! holder: not `Clone`, minted only by the connect workflows, and carrying
//! protocol and UI Automation authority. Process
//! custody deliberately stays outside — duct-fleet retains the launcher's
//! `RunningRun` as its `Process` implementation and offers no lend-back,
//! so the process handle and this protocol handle must be separable
//! values; [`crate::WorkbenchConnect`] borrows the run (`&mut`) only across
//! its callability proof.

use crate::{UiaStartErr, WbClient, WorkbenchIdentity, WorkbenchUia, workbench::ProvenWorkbench};

/// One live, identity-proven, script-ready Workbench: protocol and UI
/// Automation authority, owned by its holder.
///
/// Not `Clone`, and only the connect workflows mint one, so holding it is
/// the authority to dispatch mutations at that Workbench.
#[derive(Debug)]
pub struct Workbench {
    /// The private workbench the workflow layer passes while calling
    /// primitives.
    pub(crate) inner: ProvenWorkbench,
    pub(crate) camera_restore: std::sync::Arc<tokio::sync::Mutex<Option<String>>>,
}

impl Workbench {
    /// Requests a native viewport capture into a reserved connector upload. The
    /// staging directory must already exist immediately under the Workbench profile.
    /// A placement binds the request to its view. Camera and grid use the same observation.
    pub async fn request_screenshot(
        &self,
        destination: &enfusion_connector::http::TransferDestination,
        stage: &str,
        options: &crate::ScreenshotOptions,
        placement: Option<&crate::CameraPlacement>,
    ) -> std::io::Result<(crate::CameraState, Option<crate::WorldGrid>)> {
        #[derive(serde::Serialize)]
        struct Request<'a> {
            #[serde(flatten)]
            destination: &'a enfusion_connector::http::TransferDestination,
            stage: &'a str,
            #[serde(flatten)]
            options: &'a crate::ScreenshotOptions,
            camera_token: &'a str,
        }
        if placement.is_none() {
            self.recover_idle_camera().await?;
        }
        let mut response: crate::camera::CameraReply = self
            .client()
            .call(
                "EWC_Screenshot",
                Request {
                    destination,
                    stage,
                    options,
                    camera_token: placement.map_or("", crate::CameraPlacement::token),
                },
                None,
            )
            .await
            .map_err(std::io::Error::other)?;
        if response.status != "ok" {
            return Err(std::io::Error::other(response.message));
        }
        if options.world_grid != response.world_grid.is_some() {
            return Err(std::io::Error::other(
                "Screenshot grid does not match the request",
            ));
        }
        let grid = response.world_grid.take();
        Ok((response.observed()?, grid))
    }

    /// The identity-guarded NET API half of this Workbench's calling authority.
    #[must_use]
    pub const fn client(&self) -> &WbClient {
        self.inner.client()
    }

    /// The UI Automation half: the shared event/observation service for
    /// this Workbench process, started on first use and cached.
    pub fn uia(&self) -> Result<WorkbenchUia, UiaStartErr> {
        self.inner.uia()
    }

    #[must_use]
    pub const fn identity(&self) -> &WorkbenchIdentity {
        self.inner.identity()
    }
}
