//! enfusion-logistics - Engine-facing path spellings
//! =================================================
//!
//! Canonical paths remain identity inside launch plans. Engine argv uses the
//! losslessly equivalent plain Windows spelling because Workbench resource
//! lookup compares paths against their argv text.

use std::path::Path;

/// Projects a host path into the spelling passed to an engine process.
pub struct EnginePath;

impl EnginePath {
    /// Drops a Windows verbatim prefix when the path has a lossless plain
    /// spelling. Every other path passes through unchanged.
    pub fn plain(path: &Path) -> String {
        let raw = path.to_string_lossy();
        if let Some(unc) = raw.strip_prefix(r"\\?\UNC\") {
            return format!(r"\\{unc}");
        }
        if let Some(plain) = raw.strip_prefix(r"\\?\")
            && plain
                .as_bytes()
                .first()
                .is_some_and(u8::is_ascii_alphabetic)
            && plain.as_bytes().get(1) == Some(&b':')
        {
            return plain.to_string();
        }
        raw.into_owned()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Every argv path form a session can meet: verbatim drive and UNC
    /// prefixes drop losslessly, while every other form passes through.
    #[test]
    fn plain_drops_only_lossless_verbatim_prefixes() {
        assert_eq!(
            EnginePath::plain(Path::new(r"\\?\C:\Users\dev\Fixture.gproj")),
            r"C:\Users\dev\Fixture.gproj"
        );
        assert_eq!(
            EnginePath::plain(Path::new(r"\\?\UNC\server\share\addons")),
            r"\\server\share\addons"
        );
        assert_eq!(
            EnginePath::plain(Path::new(r"C:\already\plain")),
            r"C:\already\plain"
        );
        // A non-drive verbatim path has no plain twin; it passes through.
        assert_eq!(
            EnginePath::plain(Path::new(r"\\?\Volume{guid}\x")),
            r"\\?\Volume{guid}\x"
        );
    }
}
