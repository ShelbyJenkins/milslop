mod preview;

use super::*;
use std::{
    io::{self, Write},
    num::NonZeroUsize,
};

use duct_ops_enfusion::state::{self, ProjectProfile};
use enfusion_connector::http::{HttpConfig, HttpSidecar};
use enfusion_workbench_client::{
    CameraLookAt, CameraPlacement, CameraState, ScreenshotOptions, Workbench, WorldGrid,
};
use rmcp::model::{PromptMessage, Role};

pub struct Screenshot {
    options: ScreenshotOptions,
    look_at: Option<CameraLookAt>,
    hide_visualizers: bool,
}

struct CapturedFrame {
    name: String,
    bytes: Vec<u8>,
    camera: CameraState,
    world_grid: Option<WorldGrid>,
}

pub enum CameraCommand {
    Get,
    LookAt(CameraLookAt),
    Capture(Screenshot),
}

impl CameraCommand {
    pub fn parse(op: &str, arguments: Value) -> Result<Self, ErrorData> {
        #[derive(serde::Deserialize)]
        #[serde(deny_unknown_fields)]
        struct Capture {
            megapixels: Option<f64>,
            look_at: Option<CameraLookAt>,
            #[serde(default)]
            hide_visualizers: bool,
            #[serde(default)]
            world_grid: bool,
        }
        let invalid = |e: serde_json::Error| ErrorData::invalid_params(e.to_string(), None);
        if !arguments.is_object() {
            return Err(ErrorData::invalid_params(
                "camera arguments must be an object",
                None,
            ));
        }
        match op {
            "get" if arguments == json!({}) => Ok(Self::Get),
            "get" => Err(ErrorData::invalid_params("get takes no arguments", None)),
            "look_at" => Ok(Self::LookAt(
                serde_json::from_value(arguments).map_err(invalid)?,
            )),
            "capture" => {
                let args: Capture = serde_json::from_value(arguments).map_err(invalid)?;
                Ok(Self::Capture(Screenshot {
                    options: ScreenshotOptions {
                        pixels: Screenshot::pixels(
                            args.megapixels.unwrap_or(Screenshot::DEFAULT_MP),
                        )?,
                        world_grid: args.world_grid,
                    },
                    look_at: args.look_at,
                    hide_visualizers: args.hide_visualizers,
                }))
            }
            _ => Err(ErrorData::invalid_params(
                format!("Unknown camera operation '{op}'"),
                None,
            )),
        }
    }

    pub fn changes_view(&self) -> bool {
        match self {
            Self::Get => false,
            Self::LookAt(_) => true,
            Self::Capture(shot) => shot.look_at.is_some() || shot.hide_visualizers,
        }
    }

    pub async fn run(
        self,
        workbench: Arc<Workbench>,
        project: &Path,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let failed = |e: io::Error| WorkbenchErr::refused("camera-failed", e);
        match self {
            Self::Get => Ok(CallToolResult::structured(json!(
                workbench.camera_state().await.map_err(failed)?
            ))),
            Self::LookAt(view) => {
                let state = workbench
                    .place_camera(&view)
                    .await
                    .map_err(failed)?
                    .keep()
                    .await
                    .map_err(failed)?;
                Ok(CallToolResult::structured(json!(state)))
            }
            Self::Capture(screenshot) => {
                let profile = ProjectProfile::Workbench
                    .directory(project)
                    .map_err(|e| WorkbenchErr::refused("screenshot-failed", e))?;
                let placement = workbench
                    .prepare_capture(screenshot.look_at.as_ref(), screenshot.hide_visualizers)
                    .await
                    .map_err(failed)?;
                task::spawn_blocking(move || {
                    let image = screenshot.receive(&workbench, &profile, placement.as_ref());
                    if let Some(placement) = placement {
                        tokio::runtime::Handle::current()
                            .block_on(placement.restore())
                            .map_err(|restore| match &image {
                                Ok(_) => restore,
                                Err(capture) => io::Error::other(format!("{capture}; {restore}")),
                            })?;
                    }
                    screenshot.save(image?)
                })
                .await
                .map_err(|e| WorkbenchErr::refused("screenshot-failed", e))?
                .map_err(failed)
            }
        }
    }
}

impl Screenshot {
    pub const DEFAULT_MP: f64 = 2.0736;
    pub const MAX_MP: f64 = 8.2944;
    // Base64 expands by 4/3. Leave room for metadata in a 16 MiB MCP message.
    const INLINE_BYTES: usize = 11 * 1024 * 1024;

    fn pixels(value: f64) -> Result<NonZeroU32, ErrorData> {
        if !(0.000001..=Self::MAX_MP).contains(&value) {
            return Err(ErrorData::invalid_params(
                "megapixels must be between 0.000001 and 8.2944",
                None,
            ));
        }
        Ok(NonZeroU32::new((value * 1_000_000.0) as u32).expect("at least one pixel"))
    }

    fn receive(
        &self,
        workbench: &Workbench,
        profile: &Path,
        placement: Option<&CameraPlacement>,
    ) -> io::Result<CapturedFrame> {
        let stage = tempfile::Builder::new()
            .prefix("wb-shot-")
            .tempdir_in(profile.join("profile"))?;
        let name = stage
            .path()
            .file_name()
            .and_then(|s| s.to_str())
            .expect("ASCII staging name")
            .to_owned();
        let sidecar = HttpSidecar::bind(HttpConfig::default()).map_err(io::Error::other)?;
        // RGBA8 scanlines plus room for PNG filter bytes, chunks and deflate overhead.
        let limit = NonZeroUsize::new(self.options.pixels.get() as usize * 8 + 65536)
            .expect("positive byte limit");
        let upload = sidecar.begin_transfer(limit)?;
        let (camera, world_grid) = tokio::runtime::Handle::current().block_on(
            workbench.request_screenshot(upload.destination(), &name, &self.options, placement),
        )?;
        let bytes = upload.finish(Duration::from_secs(90))?;
        stage.close()?;
        Ok(CapturedFrame {
            name,
            bytes,
            camera,
            world_grid,
        })
    }

    fn save(&self, frame: CapturedFrame) -> io::Result<CallToolResult> {
        let CapturedFrame {
            name,
            mut bytes,
            camera,
            world_grid,
        } = frame;
        let invalid = || {
            io::Error::other(
                "Workbench did not transfer a complete PNG within the requested pixel budget",
            )
        };
        let header = bytes.get(..33).ok_or_else(invalid)?;
        if !header.starts_with(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR")
            || !bytes.ends_with(b"\0\0\0\0IEND\xaeB\x60\x82")
        {
            return Err(invalid());
        }
        let width = u32::from_be_bytes(header[16..20].try_into().expect("IHDR width"));
        let height = u32::from_be_bytes(header[20..24].try_into().expect("IHDR height"));
        if width == 0
            || height == 0
            || u64::from(width) * u64::from(height) > self.options.pixels.get().into()
        {
            return Err(invalid());
        }
        let directory = state::directory()
            .map_err(io::Error::other)?
            .join("screenshots");
        std::fs::create_dir_all(&directory)?;
        let path = directory.join(format!("{name}.png"));
        let mut output = tempfile::NamedTempFile::new_in(directory)?;
        output.write_all(&bytes)?;
        // GDI+ opens its own read handle.
        let mut output = output.into_temp_path();
        let mut metadata = json!({"path":EnginePath::plain(&path).to_string(), "width":width, "height":height, "camera":camera});
        if let Some(grid) = world_grid {
            let (annotated, labels) = preview::annotate(&output, width, height, &camera, grid)?;
            output = annotated;
            let png = std::fs::read(&output)?;
            debug_assert_eq!(
                png.get(16..24),
                bytes.get(16..24),
                "grid changed the PNG dimensions"
            );
            bytes = png;
            metadata["world_grid"] = labels;
        }
        metadata["bytes"] = json!(bytes.len());
        let inline = if bytes.len() <= Self::INLINE_BYTES {
            Some(bytes)
        } else {
            match preview::thumbnail(&output, width, height) {
                Ok((png, w, h)) => {
                    metadata["preview"] = json!({"width": w, "height": h});
                    Some(png)
                }
                Err(error) => {
                    metadata["preview_error"] = json!(error.to_string());
                    None
                }
            }
        };
        output.persist_noclobber(&path)?;
        let mut result = CallToolResult::structured(metadata);
        if let Some(inline) = inline {
            result.content.push(
                PromptMessage::new_image(Role::Assistant, &inline, "image/png", None, None).content,
            );
        }
        Ok(result)
    }
}
