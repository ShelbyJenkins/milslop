//! enfusion-logistics - Local mission enumeration
//! ===================================================
//!
//! Enumerates the mission configurations a project directory holds. Live
//! evidence 2026-08-15 forced this to be a filesystem scan: neither the
//! game client nor the dedicated server records scenario lists in the
//! `ServerData.json` manifests they write (both record `scenarios: []` on
//! current builds, 124 client-written and 3 server-written manifests
//! checked), and `.gproj` files enumerate nothing — locally, missions
//! exist only as `Missions/*.conf` files. Published scenario references
//! come from Workshop metadata instead, which is authoritative there: a
//! published scenario's engine reference carries a resource GUID that is
//! not derivable from the mod's own identity.
//!
//! This is enumeration only. Which mission a launch loads — auto-select
//! rules, ambiguity refusals — is the caller's policy over this list.

use std::path::{Path, PathBuf};

use thiserror::Error;

/// The subdirectory of a project that holds its missions. The engine's
/// own resource references are rooted here — every observed reference in
/// the live captures is `Missions/…conf`.
const MISSIONS_DIR: &str = "Missions";

/// The extension a mission configuration carries. Only `.conf` files are
/// candidates; `.ent` worlds load without a game mode and report a run
/// that looks successful and plays nothing.
const MISSION_EXTENSION: &str = "conf";

/// How deep below the mission directory the scan looks. Missions nest a
/// little; an unbounded walk over a project tree is a denial of service
/// against the caller.
const MAX_DEPTH: usize = 4;

/// How many directory entries the scan will look at in total. Exceeding
/// it is an error rather than a truncation, because a truncated scan
/// could report "exactly one mission" about a project that has several.
const MAX_ENTRIES: usize = 20_000;

/// How large a `.conf` may be and still be considered a mission — a
/// sanity bound, nothing here parses the file.
pub const MAX_MISSION_BYTES: u64 = 4 * 1024 * 1024;

/// Why a project's missions could not be enumerated.
#[derive(Debug, Error)]
pub enum MissionScanErr {
    /// A directory below the mission area could not be read.
    #[error("'{}' could not be read: {source}", path.display())]
    Io {
        /// Path the failure occurred at.
        path: PathBuf,
        /// Filesystem failure.
        source: std::io::Error,
    },
    /// The mission area holds more entries than the scan budget; a
    /// partial enumeration would misreport the project.
    #[error("the mission area holds more than {MAX_ENTRIES} entries; refusing a partial scan")]
    TooManyEntries,
}

/// Every mission configuration below `<project_dir>/Missions`, as paths
/// relative to the project directory, sorted.
///
/// A project without a `Missions` directory has no missions — an empty
/// list, not an error. Symlinked entries are skipped rather than
/// followed; a link could point anywhere, including outside the project.
pub fn enumerate_missions(project_dir: &Path) -> Result<Vec<PathBuf>, MissionScanErr> {
    let missions_root = project_dir.join(MISSIONS_DIR);
    let metadata = match std::fs::symlink_metadata(&missions_root) {
        Ok(metadata) => metadata,
        Err(source) if source.kind() == std::io::ErrorKind::NotFound => return Ok(Vec::new()),
        Err(source) => {
            return Err(MissionScanErr::Io {
                path: missions_root,
                source,
            });
        }
    };
    if metadata.file_type().is_symlink() || !metadata.is_dir() {
        return Ok(Vec::new());
    }

    let mut budget = MAX_ENTRIES;
    let mut queue: Vec<(PathBuf, usize)> = vec![(missions_root, 0)];
    let mut missions = Vec::new();
    while let Some((dir, depth)) = queue.pop() {
        let entries = std::fs::read_dir(&dir).map_err(|source| MissionScanErr::Io {
            path: dir.clone(),
            source,
        })?;
        for entry in entries {
            let entry = entry.map_err(|source| MissionScanErr::Io {
                path: dir.clone(),
                source,
            })?;
            budget = budget
                .checked_sub(1)
                .ok_or(MissionScanErr::TooManyEntries)?;
            let path = entry.path();
            let Ok(metadata) = std::fs::symlink_metadata(&path) else {
                continue;
            };
            if metadata.file_type().is_symlink() {
                continue;
            }
            if metadata.is_dir() {
                if depth < MAX_DEPTH {
                    #[expect(
                        clippy::arithmetic_side_effects,
                        reason = "the strict depth bound proves incrementing cannot overflow"
                    )]
                    let next_depth = depth + 1;
                    queue.push((path, next_depth));
                }
                continue;
            }
            let is_mission = path
                .extension()
                .and_then(|extension| extension.to_str())
                .is_some_and(|extension| extension.eq_ignore_ascii_case(MISSION_EXTENSION))
                && metadata.len() <= MAX_MISSION_BYTES;
            if is_mission && let Ok(relative) = path.strip_prefix(project_dir) {
                missions.push(relative.to_path_buf());
            }
        }
    }
    missions.sort();
    Ok(missions)
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "filesystem fixture setup and cardinality assertions stop immediately with mission-specific context"
)]
mod tests {
    use super::*;

    fn project_with(files: &[&str]) -> tempfile::TempDir {
        let temp = tempfile::tempdir().expect("temp dir");
        for file in files {
            let path = temp.path().join(file);
            std::fs::create_dir_all(path.parent().expect("parent")).expect("create dirs");
            std::fs::write(&path, "{}").expect("write file");
        }
        temp
    }

    #[test]
    fn enumerates_nested_conf_files_relative_and_sorted() {
        let temp = project_with(&[
            "Missions/B_Campaign.conf",
            "Missions/group/A_Skirmish.conf",
            "Missions/notes.txt",
            "Worlds/ignored.conf",
        ]);
        let missions = enumerate_missions(temp.path()).expect("scan succeeds");
        assert_eq!(
            missions,
            vec![
                PathBuf::from("Missions").join("B_Campaign.conf"),
                PathBuf::from("Missions")
                    .join("group")
                    .join("A_Skirmish.conf"),
            ],
            "only .conf files under Missions, project-relative, sorted"
        );
    }

    #[test]
    fn an_absent_or_non_directory_missions_path_has_no_missions() {
        let temp = project_with(&["addon.gproj"]);
        assert_eq!(
            enumerate_missions(temp.path()).expect("no missions dir is not an error"),
            Vec::<PathBuf>::new()
        );

        std::fs::write(temp.path().join(MISSIONS_DIR), b"not a directory")
            .expect("write a non-directory Missions path");
        assert_eq!(
            enumerate_missions(temp.path()).expect("a non-directory missions path is empty"),
            Vec::<PathBuf>::new()
        );
    }

    #[test]
    fn mission_size_boundary_accepts_the_limit_and_skips_larger_files() {
        let temp = project_with(&[]);
        let missions = temp.path().join(MISSIONS_DIR);
        std::fs::create_dir(&missions).expect("create missions directory");
        let maximum = usize::try_from(MAX_MISSION_BYTES).expect("fixture bound fits usize");
        std::fs::write(missions.join("Exact.conf"), vec![0_u8; maximum])
            .expect("write exact-size mission");
        std::fs::write(missions.join("Oversized.conf"), vec![0_u8; maximum + 1])
            .expect("write oversized mission");

        assert_eq!(
            enumerate_missions(temp.path()).expect("scan succeeds"),
            vec![PathBuf::from(MISSIONS_DIR).join("Exact.conf")]
        );
    }

    #[test]
    fn depth_beyond_the_bound_is_not_scanned() {
        let deep = "Missions/a/b/c/d/e/TooDeep.conf";
        let temp = project_with(&[deep, "Missions/a/b/c/InReach.conf"]);
        let missions = enumerate_missions(temp.path()).expect("scan succeeds");
        assert_eq!(missions.len(), 1, "{missions:?}");
        assert!(missions[0].ends_with("InReach.conf"));
    }
}
