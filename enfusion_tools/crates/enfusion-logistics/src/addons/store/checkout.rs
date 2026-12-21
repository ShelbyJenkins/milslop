use super::*;
use crate::{host_path::HostPath, launch::EnginePath};
use std::{collections::BTreeSet, process::Command};

impl AddonStore {
    /// Include sibling projects in the canonical project's Git checkout and its submodules.
    pub fn discover_for_project(project: &Path) -> Result<Self, StoreErr> {
        let mut store = Self::discover()?;
        let Some(checkout) = project.parent().and_then(Self::checkout_root) else {
            return Ok(store);
        };
        let mut sources = BTreeSet::new();
        let mut pending = vec![checkout.to_path_buf()];
        while let Some(dir) = pending.pop() {
            if dir != checkout
                && dir.join(".git").exists()
                && Self::checkout_root(&dir) != Some(checkout)
            {
                continue;
            }
            let Ok(entries) = fs::read_dir(&dir) else {
                continue;
            };
            for entry in entries.flatten() {
                let Ok(metadata) = entry.metadata() else {
                    continue;
                };
                if HostPath::is_reparse(&metadata) {
                    continue;
                }
                let path = entry.path();
                if metadata.is_dir() {
                    // Match the launcher's Get-EnfusionProjects exclusions for tooling and scratch copies.
                    let name = entry.file_name().to_ascii_lowercase();
                    match name.to_str() {
                        Some(
                            ".git" | ".claude" | ".codex-build" | "vendor" | "docs" | "tools"
                            | "enfusion_tools",
                        ) => {}
                        Some("artifacts" | "tmp") if dir == checkout => {}
                        _ => pending.push(path),
                    }
                } else if metadata.is_file()
                    && path
                        .extension()
                        .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj"))
                    && dir != checkout
                    && let Some(root) = dir.parent()
                {
                    sources.insert(root.to_path_buf());
                }
            }
        }
        for source in sources {
            store = store.with_source(source);
        }
        Ok(store)
    }

    fn checkout_root(path: &Path) -> Option<&Path> {
        let mut repositories = path.ancestors().filter(|dir| dir.join(".git").exists());
        let mut checkout = repositories.next()?;
        for parent in repositories {
            let mut git = Command::new("git");
            #[cfg(windows)]
            {
                use std::os::windows::process::CommandExt;
                git.creation_flags(windows_sys::Win32::System::Threading::CREATE_NO_WINDOW);
            }
            if !parent.join(".gitmodules").is_file()
                || !git
                    .arg("-C")
                    .arg(EnginePath::plain(checkout))
                    .args(["rev-parse", "--show-superproject-working-tree"])
                    .output()
                    .is_ok_and(|output| output.status.success() && !output.stdout.is_empty())
            {
                break;
            }
            checkout = parent;
        }
        Some(checkout)
    }
}
