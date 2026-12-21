//! enfusion-logistics - Host path policy
//! =====================================
//!
//! Centralizes host-filesystem facts shared by launch paths and structural
//! PAK paths without merging their distinct domain types.

use std::fs;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WindowsComponentErr {
    IllegalCharacter,
    ReservedDeviceBasename,
    TooLong { len: usize },
    TrailingSpaceOrDot,
}

pub struct HostPath;

impl HostPath {
    pub const MAX_COMPONENT_BYTES: usize = 255;

    pub fn validate_windows_component(component: &str) -> Result<(), WindowsComponentErr> {
        if component
            .chars()
            .any(|character| character.is_control() || "<>:\"/\\|?*".contains(character))
        {
            return Err(WindowsComponentErr::IllegalCharacter);
        }
        if component.ends_with([' ', '.']) {
            return Err(WindowsComponentErr::TrailingSpaceOrDot);
        }
        if Self::has_reserved_windows_basename(component) {
            return Err(WindowsComponentErr::ReservedDeviceBasename);
        }
        if component.len() > Self::MAX_COMPONENT_BYTES {
            return Err(WindowsComponentErr::TooLong {
                len: component.len(),
            });
        }
        Ok(())
    }

    #[cfg(not(windows))]
    pub fn is_reparse(metadata: &fs::Metadata) -> bool {
        metadata.file_type().is_symlink()
    }

    #[cfg(windows)]
    pub fn is_reparse(metadata: &fs::Metadata) -> bool {
        use std::os::windows::fs::MetadataExt as _;

        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x400;

        metadata.file_type().is_symlink()
            || metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0
    }

    fn has_reserved_windows_basename(component: &str) -> bool {
        let basename = component
            .split_once('.')
            .map_or(component, |(basename, _)| basename)
            .to_ascii_uppercase();
        if matches!(basename.as_str(), "CON" | "PRN" | "AUX" | "NUL" | "CLOCK$") {
            return true;
        }
        matches!(
            basename.as_bytes(),
            [b'C', b'O', b'M', b'0'..=b'9'] | [b'L', b'P', b'T', b'0'..=b'9']
        )
    }
}
