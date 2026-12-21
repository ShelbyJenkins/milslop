use super::{
    super::{CameraState, Value, WorldGrid, json},
    Handle, Image, Path, TempPath, checked, gdip, io, ptr, transform,
};
use gdip::*;
use std::result::Result::Ok;

const DARK: u32 = 0xeb091926;
const MINT: u32 = 0xff87ffec;
const GOLD: u32 = 0xffffce56;
const WHITE: u32 = 0xfff6fbff;

pub fn annotate(
    source: &Path,
    width: u32,
    height: u32,
    camera: &CameraState,
    grid: WorldGrid,
) -> io::Result<(TempPath, Value)> {
    let (width, height) = (width as f32, height as f32);
    let scale = (height / 680.)
        .max(0.85)
        .min(width / 550.)
        .min(height / 300.);
    let (w, h) = (width / scale, height / scale);
    transform(source, |image| {
        let canvas = Canvas::new(&image, scale)?;
        let (sx, sy) = (w / 10_000., h / 10_000.);
        canvas.grid(&grid.segments, sx, sy)?;
        let (cx, cy) = (w * 0.5, h * 0.5);
        let mut labels = Vec::<[f32; 2]>::new();
        let mut intersections = Vec::new();
        for point in grid.intersections {
            let [x, y] = [point.screen[0] * sx, point.screen[1] * sy];
            if x < 20.
                || x > w - 20.
                || y < 20.
                || y > h - 20.
                || (x < 280. && y < 128.)
                || (x > w * 0.87 && y < h * 0.25) // World Editor axis cube
                || ((x - cx).abs() < 280. && y > h - 91.)
                || (x - cx).hypot(y - cy) < 48.
                || labels.iter().any(|[a, b]| (x - a).hypot(y - b) < 92.)
            {
                continue;
            }
            let id = labels.len() + 1;
            canvas.disc(x, y, 14., DARK, MINT)?;
            canvas.text(x, y, WHITE, &id.to_string())?;
            labels.push([x, y]);
            intersections.push(json!({"id":id, "position":point.position}));
        }
        let [x, y, z] = camera.forward;
        let [ux, _, uz] = camera.up;
        // Straight down, the top edge of the frame defines the bearing.
        let yaw = if x.hypot(z) < 0.001 {
            (-y * ux).atan2(-y * uz)
        } else {
            x.atan2(z)
        };
        let heading = yaw.to_degrees().rem_euclid(360.);
        let pitch = y.atan2(x.hypot(z)).to_degrees();
        canvas.compass(yaw, heading, pitch, grid.spacing_m.map(|s| s.get()))?;

        let coords = |[x, y, z]: [f32; 3]| format!("X {x:.1}    Y {y:.1}    Z {z:.1}");
        let agl = grid
            .height_agl_m
            .map(|m| format!("{m:.1} m AGL"))
            .unwrap_or_default();
        canvas.panel(cx - 250., h - 68., 500., 56.)?;
        canvas.row(cx, h - 53., MINT, "CAM", &coords(camera.position), &agl)?;
        let center = if let Some(hit) = grid.center {
            let [a, b, c] = camera.position;
            let distance = (a - hit[0]).hypot(b - hit[1]).hypot(c - hit[2]);
            canvas.row(
                cx,
                h - 28.,
                GOLD,
                "AIM",
                &coords(hit),
                &format!("{distance:.1} m"),
            )?;
            Some(json!({"position":hit,"distance_m":distance}))
        } else {
            canvas.row(cx, h - 28., GOLD, "AIM", "No hit", "")?;
            None
        };
        for (dx, dy) in [(1., 0.), (-1., 0.), (0., 1.), (0., -1.)] {
            canvas.stroke(
                (cx + dx * 5., cy + dy * 5.),
                (cx + dx * 16., cy + dy * 16.),
                GOLD,
            )?;
        }
        drop(canvas);
        Ok((
            image,
            json!({
                "heading_deg":heading, "pitch_deg":pitch, "spacing_m":grid.spacing_m,
                "height_agl_m":grid.height_agl_m, "center":center, "intersections":intersections,
            }),
        ))
    })
}

struct Canvas<'a> {
    _image: &'a Image,
    font: Handle<GpFont>,
    _family: Handle<GpFontFamily>,
    format: Handle<GpStringFormat>,
    brush: Handle<GpBrush>,
    pen: Handle<GpPen>,
    graphics: Handle<GpGraphics>,
}

impl<'a> Canvas<'a> {
    fn new(image: &'a Image, scale: f32) -> io::Result<Self> {
        // SAFETY: The image and GDI+ session outlive this local canvas. Each successful
        // creation transfers one handle, guarded before the next fallible operation.
        unsafe {
            let mut graphics = ptr::null_mut();
            checked(GdipGetImageGraphicsContext(image.0, &mut graphics))?;
            let graphics = Handle(graphics, GdipDeleteGraphics);
            checked(GdipSetSmoothingMode(graphics.0, SmoothingModeAntiAlias))?;
            checked(GdipSetTextRenderingHint(
                graphics.0,
                TextRenderingHintAntiAliasGridFit,
            ))?;
            checked(GdipScaleWorldTransform(
                graphics.0,
                scale,
                scale,
                MatrixOrderAppend,
            ))?;
            let mut pen = ptr::null_mut();
            checked(GdipCreatePen1(MINT, 1., UnitPixel, &mut pen))?;
            let pen = Handle(pen, GdipDeletePen);
            checked(GdipSetPenLineJoin(pen.0, LineJoinRound))?;
            let mut brush = ptr::null_mut();
            checked(GdipCreateSolidFill(WHITE, &mut brush))?;
            let brush = Handle(brush.cast(), GdipDeleteBrush);
            let mut format = ptr::null_mut();
            checked(GdipCreateStringFormat(
                StringFormatFlagsNoWrap,
                0,
                &mut format,
            ))?;
            let format = Handle(format, GdipDeleteStringFormat);
            checked(GdipSetStringFormatAlign(format.0, StringAlignmentCenter))?;
            checked(GdipSetStringFormatLineAlign(
                format.0,
                StringAlignmentCenter,
            ))?;
            let mut family = ptr::null_mut();
            checked(GdipCreateFontFamilyFromName(
                windows_sys::core::w!("Segoe UI"),
                ptr::null_mut(),
                &mut family,
            ))?;
            let family = Handle(family, GdipDeleteFontFamily);
            let mut font = ptr::null_mut();
            checked(GdipCreateFont(
                family.0,
                16.,
                FontStyleBold,
                UnitPixel,
                &mut font,
            ))?;
            Ok(Self {
                _image: image,
                graphics,
                pen,
                brush,
                format,
                _family: family,
                font: Handle(font, GdipDeleteFont),
            })
        }
    }

    fn grid(&self, segments: &[f32], sx: f32, sy: f32) -> io::Result<()> {
        let (lines, tail) = segments.as_chunks::<4>();
        if !tail.is_empty() || !segments.iter().all(|v| (-1000.0..=11000.0).contains(v)) {
            return Err(io::Error::other("Invalid projected grid segment"));
        }
        if lines.is_empty() {
            return Ok(());
        }
        // SAFETY: The path owns its geometry and stays live through both draw calls.
        unsafe {
            let mut path = ptr::null_mut();
            checked(GdipCreatePath(FillModeAlternate, &mut path))?;
            let path = Handle(path, GdipDeletePath);
            let mut last = None;
            for &[x, y, u, v] in lines {
                if last != Some((x, y)) {
                    checked(GdipStartPathFigure(path.0))?;
                }
                checked(GdipAddPathLine(path.0, sx * x, sy * y, sx * u, sy * v))?;
                last = Some((u, v));
            }
            for (color, width) in [(0x9c03101b, 3.4), (0xcf86fff0, 1.35)] {
                self.pen(color, width)?;
                checked(GdipDrawPath(self.graphics.0, self.pen.0, path.0))?;
            }
        }
        Ok(())
    }

    fn compass(&self, yaw: f32, heading: f32, pitch: f32, spacing: Option<u32>) -> io::Result<()> {
        self.panel(14., 14., 235., 88.)?;
        self.disc(58., 58., 36., DARK, 0xff657782)?;
        let (s, c) = yaw.sin_cos();
        let at = |r: f32| (58. - s * r, 58. - c * r);
        let (x, y) = at(16.);
        self.stroke(at(-18.), (x, y), GOLD)?;
        let (a, b) = at(5.);
        for side in [-6., 6.] {
            self.stroke((x, y), (a + c * side, b - s * side), GOLD)?;
        }
        let (x, y) = at(26.);
        self.text(x, y, GOLD, "N")?;
        let dirs = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"];
        let dir = dirs[(heading / 45.).round() as usize % 8];
        self.text(
            172.,
            33.,
            WHITE,
            &format!("{:03}°  {dir}", heading.round() as i32 % 360),
        )?;
        self.text(172., 58., WHITE, &format!("Pitch {pitch:+.0}°"))?;
        self.text(
            172.,
            83.,
            MINT,
            &spacing
                .map(|s| format!("Grid  {s} m"))
                .unwrap_or_else(|| "No ground".into()),
        )
    }

    fn row(
        &self,
        cx: f32,
        y: f32,
        color: u32,
        key: &str,
        coordinates: &str,
        range: &str,
    ) -> io::Result<()> {
        self.text(cx - 213., y, color, key)?;
        self.text(cx - 28., y, WHITE, coordinates)?;
        self.text(cx + 182., y, color, range)
    }

    fn text(&self, x: f32, y: f32, color: u32, s: &str) -> io::Result<()> {
        let text: Vec<_> = s.encode_utf16().chain([0]).collect();
        let bounds = RectF {
            X: x - 250.,
            Y: y - 16.,
            Width: 500.,
            Height: 32.,
        };
        self.fill(color)?;
        // SAFETY: The terminated UTF-16 string and bounds outlive the synchronous draw.
        unsafe {
            checked(GdipDrawString(
                self.graphics.0,
                text.as_ptr(),
                -1,
                self.font.0,
                &bounds,
                self.format.0,
                self.brush.0,
            ))
        }
    }

    fn panel(&self, x: f32, y: f32, w: f32, h: f32) -> io::Result<()> {
        self.fill(DARK)?;
        // SAFETY: All drawing handles belong to this live canvas.
        unsafe { checked(GdipFillRectangle(self.graphics.0, self.brush.0, x, y, w, h)) }
    }

    fn disc(&self, x: f32, y: f32, r: f32, color: u32, rim: u32) -> io::Result<()> {
        self.fill(color)?;
        self.pen(rim, 1.5)?;
        // SAFETY: All drawing handles belong to this live canvas.
        unsafe {
            checked(GdipFillEllipse(
                self.graphics.0,
                self.brush.0,
                x - r,
                y - r,
                2. * r,
                2. * r,
            ))?;
            checked(GdipDrawEllipse(
                self.graphics.0,
                self.pen.0,
                x - r,
                y - r,
                2. * r,
                2. * r,
            ))
        }
    }

    fn stroke(&self, (x, y): (f32, f32), (a, b): (f32, f32), color: u32) -> io::Result<()> {
        for (ink, width) in [(DARK, 5.), (color, 2.5)] {
            self.pen(ink, width)?;
            // SAFETY: The graphics and pen belong to this live canvas.
            unsafe {
                checked(GdipDrawLine(self.graphics.0, self.pen.0, x, y, a, b))?;
            }
        }
        Ok(())
    }

    fn pen(&self, color: u32, width: f32) -> io::Result<()> {
        // SAFETY: The pen belongs to this live canvas.
        unsafe {
            checked(GdipSetPenColor(self.pen.0, color))?;
            checked(GdipSetPenWidth(self.pen.0, width))
        }
    }

    fn fill(&self, color: u32) -> io::Result<()> {
        // SAFETY: This brush was created by GdipCreateSolidFill.
        unsafe { checked(GdipSetSolidFillColor(self.brush.0.cast(), color)) }
    }
}
