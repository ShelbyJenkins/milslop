//! enfusion-logistics - `.gproj` dependency identity
//! =======================================================
//!
//! Read the project ID, GUID and dependencies for add-on resolution.

use std::{
    fs::File,
    io::{self, Read},
    path::Path,
    string::FromUtf8Error,
};

use thiserror::Error;

use crate::ModId;

/// Defensive maximum for a `.gproj` identity read.
pub const MAX_GPROJ_BYTES: u64 = 1024 * 1024;

/// Failure to read a `.gproj` through the crate's bounded text boundary.
#[derive(Debug, Error)]
pub enum GprojReadErr {
    /// The file could not be opened or read.
    #[error(transparent)]
    Io(#[from] io::Error),
    /// The file exceeded the maximum accepted project size.
    #[error("project file is at least {found} bytes; maximum is {MAX_GPROJ_BYTES}")]
    TooLarge {
        /// Bytes observed before the bounded read stopped.
        found: u64,
    },
    /// The project file was not UTF-8 text.
    #[error("project file is not valid UTF-8: {0}")]
    InvalidUtf8(#[from] FromUtf8Error),
}

/// Read one `.gproj` without allowing a local file to force an unbounded allocation.
pub fn read_gproj_text(path: &Path) -> Result<String, GprojReadErr> {
    let file = File::open(path)?;
    let mut bytes = Vec::new();
    file.take(MAX_GPROJ_BYTES + 1).read_to_end(&mut bytes)?;
    let found =
        u64::try_from(bytes.len()).map_err(|_| GprojReadErr::TooLarge { found: u64::MAX })?;
    if found > MAX_GPROJ_BYTES {
        return Err(GprojReadErr::TooLarge { found });
    }
    Ok(String::from_utf8(bytes)?)
}

/// `GUID` and declared `Dependencies` read from a `.gproj` file.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct GprojIdentity {
    /// `ID "…"` — the project's short name, if present.
    pub id: Option<String>,
    /// `GUID "…"` — the Workshop mod ID this project publishes as, if
    /// present and well-formed. A malformed value here (wrong length, not
    /// hexadecimal) is silently `None`; callers that need to distinguish
    /// "absent" from "malformed" read the raw text themselves.
    pub guid: Option<ModId>,
    /// Every well-formed GUID inside the `Dependencies { … }` block, in
    /// declaration order. Duplicates are preserved; callers that need a
    /// deduplicated set can collect into one.
    pub dependencies: Vec<ModId>,
    /// Nonempty `Dependencies` entries that were not sixteen hexadecimal
    /// digits, in declaration order.
    pub malformed_dependencies: Vec<String>,
}

impl GprojIdentity {
    /// Read the identity fields from raw `.gproj` text.
    #[must_use]
    pub fn parse(content: &str) -> Self {
        // Workbench accepts inline blocks and both quoted and bare GUIDs.
        fn tokens(mut line: &str) -> impl Iterator<Item = &str> {
            std::iter::from_fn(move || {
                line = line.trim_start();
                if line.starts_with("//") {
                    return None;
                }
                let end = match line.chars().next()? {
                    '{' | '}' => 1,
                    '"' => line
                        .match_indices('"')
                        .nth(1)
                        .map_or(line.len(), |(i, _)| i.saturating_add(1)),
                    _ => line
                        .find(|c: char| c.is_whitespace() || matches!(c, '{' | '}' | '"'))
                        .unwrap_or(line.len()),
                };
                let (token, rest) = line.split_at(end);
                line = rest;
                Some(token)
            })
        }

        let mut identity = Self::default();
        let mut fields = content.lines().flat_map(tokens).peekable();
        let mut depth = 0_u32;
        while let Some(field) = fields.next() {
            match field {
                "{" => depth = depth.saturating_add(1),
                "}" => depth = depth.saturating_sub(1),
                _ if depth > 1 => {}
                "ID" if identity.id.is_none() => {
                    identity.id = fields.next().map(|s| s.trim_matches('"').to_owned());
                }
                "GUID" if identity.guid.is_none() => {
                    identity.guid = fields.next().and_then(|s| s.trim_matches('"').parse().ok());
                }
                "Dependencies" if fields.next_if_eq(&"{").is_some() => {
                    for value in fields.by_ref().take_while(|s| *s != "}") {
                        let raw = value.trim_matches('"');
                        if raw.is_empty() {
                            continue;
                        }
                        match raw.parse::<ModId>() {
                            Ok(guid) => identity.dependencies.push(guid),
                            Err(_) => identity.malformed_dependencies.push(raw.to_string()),
                        }
                    }
                }
                _ => {}
            }
        }
        identity
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "fixture setup and exact-cardinality assertions stop with project-file context"
)]
mod tests {
    use super::*;
    use std::fs;

    #[test]
    fn bounded_reader_accepts_the_limit_and_refuses_larger_or_non_utf8_files() {
        let temp = tempfile::tempdir().expect("create project-file fixture root");
        let path = temp.path().join("Boundary.gproj");
        let maximum =
            usize::try_from(MAX_GPROJ_BYTES).expect("project-file bound fits fixture usize");

        fs::write(&path, vec![b' '; maximum]).expect("write exact-boundary project file");
        assert_eq!(
            read_gproj_text(&path)
                .expect("the exact boundary is accepted")
                .len(),
            maximum
        );

        fs::write(&path, vec![b' '; maximum + 1]).expect("write oversized project file");
        let oversized = read_gproj_text(&path);
        assert!(
            matches!(oversized, Err(GprojReadErr::TooLarge { found }) if found == MAX_GPROJ_BYTES + 1),
            "unexpected oversized-file result: {oversized:?}"
        );

        fs::write(&path, [0xff]).expect("write non-UTF-8 project file");
        let invalid_utf8 = read_gproj_text(&path);
        assert!(
            matches!(invalid_utf8, Err(GprojReadErr::InvalidUtf8(_))),
            "unexpected non-UTF-8 result: {invalid_utf8:?}"
        );
    }

    #[test]
    fn identity_with_no_dependencies_block_is_empty() {
        let content = "GameProject {\n ID \"ArmaReforger\"\n GUID \"58D0FB3206B6F859\"\n}\n";
        let identity = GprojIdentity::parse(content);
        assert_eq!(identity.id.as_deref(), Some("ArmaReforger"));
        assert_eq!(identity.guid, Some(ModId::new(0x58D0_FB32_06B6_F859)));
        assert_eq!(identity.dependencies, Vec::<ModId>::new());
        assert_eq!(identity.malformed_dependencies, Vec::<String>::new());
    }

    #[test]
    fn identity_reads_a_populated_dependencies_block() {
        // Packaged Workshop projects can put multiple dependencies on one line.
        let content = "GameProject {\n\
             \tID \"MilSlopEveron\"\n\
             \tGUID \"2B1C8E0B26D77770\"\n\
             \tDependencies {\n\
             \t\t\"58D0FB3206B6F859\"\n\
             \t\t\"8B5098845F376FFD\"\n\
             \t\t\"1122334455667788\"\n\
             \t\t\"99AABBCCDDEEFF00\"\n\
             \t\t\"0123456789ABCDEF\"\n\
             \t\t\"FEDCBA9876543210\"\n\
             \t\t\"AAAAAAAAAAAAAAAA\" \"BBBBBBBBBBBBBBBB\"\n\
             \t}\n\
             \tWorldFile \"{077CF7C916637442}worlds/MainMenuWorld/MainMenuWorld.ent\"\n\
             }\n";
        let identity = GprojIdentity::parse(content);
        assert_eq!(identity.id.as_deref(), Some("MilSlopEveron"));
        assert_eq!(identity.guid, Some(ModId::new(0x2B1C_8E0B_26D7_7770)));
        assert_eq!(identity.dependencies.len(), 8);
        assert_eq!(identity.dependencies[0], ModId::new(0x58D0_FB32_06B6_F859));
        assert_eq!(identity.malformed_dependencies, Vec::<String>::new());
    }

    #[test]
    fn identity_reports_malformed_dependency_entries_separately() {
        let content = "GameProject {\n\
             \tID \"BrokenDeps\"\n\
             \tGUID \"58D0FB3206B6F859\"\n\
             \tDependencies {\n\
             \t\t\"\" \"8B5098845F376FFD\" \"not-a-guid\"\n\
             \t\t\"TOOLONG0123456789\"\n\
             \t}\n\
             }\n";
        let identity = GprojIdentity::parse(content);
        assert_eq!(
            identity.dependencies,
            vec![ModId::new(0x8B50_9884_5F37_6FFD)]
        );
        assert_eq!(
            identity.malformed_dependencies,
            vec!["not-a-guid".to_string(), "TOOLONG0123456789".to_string()]
        );
    }

    #[test]
    fn a_malformed_top_level_guid_is_none_not_an_error() {
        let content = "GameProject {\n ID \"Bad\"\n GUID \"tooshort\"\n}\n";
        let identity = GprojIdentity::parse(content);
        assert_eq!(identity.guid, None);
    }

    #[test]
    fn fields_around_the_dependencies_block_are_still_read() {
        let content = "GameProject {\n\
             \tGUID \"58D0FB3206B6F859\"\n\
             \tDependencies {\n\
             \t\t\"8B5098845F376FFD\"\n\
             \t}\n\
             \tID \"AfterBlock\"\n\
             }\n";
        let identity = GprojIdentity::parse(content);
        assert_eq!(identity.id.as_deref(), Some("AfterBlock"));
        assert_eq!(identity.guid, Some(ModId::new(0x58D0_FB32_06B6_F859)));
        assert_eq!(
            identity.dependencies,
            vec![ModId::new(0x8B50_9884_5F37_6FFD)]
        );
    }
}
