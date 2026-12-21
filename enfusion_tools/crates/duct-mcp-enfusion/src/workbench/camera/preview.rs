mod grid;

pub use grid::annotate;
use std::{io, os::windows::ffi::OsStrExt, path::Path, ptr};

use tempfile::{NamedTempFile, TempPath};
use windows_sys::{Win32::Graphics::GdiPlus as gdip, core::GUID};

pub(super) fn thumbnail(source: &Path, width: u32, height: u32) -> io::Result<(Vec<u8>, u32, u32)> {
    let longest = width.max(height);
    let scale = |dimension| {
        ((u64::from(dimension) * u64::from(longest.min(1024)) / u64::from(longest)) as u32).max(1)
    };
    let (w, h) = (scale(width), scale(height));
    let (preview, ()) = transform(source, |original| {
        let mut output = ptr::null_mut();
        // SAFETY: The original is live and the successful call transfers a new image.
        unsafe {
            checked(gdip::GdipGetImageThumbnail(
                original.0,
                w,
                h,
                &mut output,
                0,
                ptr::null_mut(),
            ))?;
        }
        Ok((Handle(output, gdip::GdipDisposeImage), ()))
    })?;
    let png = std::fs::read(preview)?;
    if png.len() > super::Screenshot::INLINE_BYTES {
        return Err(io::Error::other("Preview exceeds the inline budget"));
    }
    Ok((png, w, h))
}

fn transform<T>(
    source: &Path,
    edit: impl FnOnce(Image) -> io::Result<(Image, T)>,
) -> io::Result<(TempPath, T)> {
    const PNG_ENCODER: GUID = GUID::from_u128(0x557cf406_1a04_11d3_9a73_0000f81ef32e);
    let path = NamedTempFile::new_in(source.parent().expect("staged screenshot"))?.into_temp_path();
    let wide = |p: &Path| p.as_os_str().encode_wide().chain([0]).collect::<Vec<_>>();
    let input_path = wide(source);
    let preview_path = wide(&path);
    let startup = gdip::GdiplusStartupInput {
        GdiplusVersion: 1,
        ..Default::default()
    };
    let mut token = 0;
    // SAFETY: Both paths remain NUL-terminated and live through the calls. Successful
    // startup and image outputs are owned by local guards in reverse teardown order.
    unsafe {
        checked(gdip::GdiplusStartup(&mut token, &startup, ptr::null_mut()))?;
        let _session = Session(token);
        let mut input = ptr::null_mut();
        checked(gdip::GdipLoadImageFromFile(input_path.as_ptr(), &mut input))?;
        let (image, result) = edit(Handle(input, gdip::GdipDisposeImage))?;
        checked(gdip::GdipSaveImageToFile(
            image.0,
            preview_path.as_ptr(),
            &PNG_ENCODER,
            ptr::null(),
        ))?;
        Ok((path, result))
    }
}

fn checked(status: gdip::Status) -> io::Result<()> {
    if status == gdip::Ok {
        Ok(())
    } else {
        Err(io::Error::other(format!(
            "PNG processing failed with GDI+ status {status}"
        )))
    }
}

struct Session(usize);
impl Drop for Session {
    fn drop(&mut self) {
        // SAFETY: The matching startup succeeded and both image guards have dropped.
        unsafe { gdip::GdiplusShutdown(self.0) }
    }
}

type Image = Handle<gdip::GpImage>;
struct Handle<T>(*mut T, unsafe extern "system" fn(*mut T) -> gdip::Status);

impl<T> Drop for Handle<T> {
    fn drop(&mut self) {
        // SAFETY: Each GDI+ output is paired with its destructor and dropped before shutdown.
        unsafe {
            (self.1)(self.0);
        }
    }
}
