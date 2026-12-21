//! enfusion-workbench-client - Resource inspection
//! ===============================================
//!
//! The stock reader resolves resource addresses. A local PAK lookup can
//! supply archive provenance when the reader cannot resolve an address.

use std::{collections::BTreeSet, path::Path};

use enfusion_logistics::{
    Installation,
    launch::EnginePath,
    pak::{PakFiles, PakVirtualPath},
};
use serde::Serialize;

use crate::{CallErr, GetResourceInfoResponse};

use super::{InspectErr, WorkbenchInspection};

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ResourceRead {
    Readable {
        info: GetResourceInfoResponse,
    },
    Unavailable {
        message: String,
        /// The engine's resolved name, or the name proved by absolute lookup.
        resource_name: Option<String>,
        /// Physical archives containing the virtual path. `None` means an
        /// archive lookup supplied no verdict. Matches prove path presence only.
        archive_matches: Option<Vec<String>>,
    },
}

enum ResourceReadContext<'a> {
    ProjectRelative(&'a Path),
    ResourceName,
    RegisteredFile,
}

impl WorkbenchInspection<'_> {
    /// Read shallow metadata by absolute in-project path, project-relative
    /// path, or engine resource name. An explicit rejection retains the
    /// engine diagnostic. Transport and identity failures return errors.
    pub async fn resource_info(&self, address: &str) -> Result<ResourceRead, InspectErr> {
        let host_path = Path::new(address);
        if !host_path.is_absolute() {
            let wire = address.replace('\\', "/");
            let relative = if wire.starts_with('{') {
                resource_name_path(&wire)
                    .ok_or_else(|| InspectErr::ResourceAddress(address.into()))?
            } else {
                &wire
            };
            let virtual_path = resource_virtual_path(relative)
                .ok_or_else(|| InspectErr::ResourceAddress(address.into()))?;
            let local_file = self.root.join(relative);
            let context = if wire.starts_with('{') {
                ResourceReadContext::ResourceName
            } else {
                ResourceReadContext::ProjectRelative(&local_file)
            };
            self.loaded_projects().await?;
            return self.read_resource(&wire, virtual_path, context).await;
        }

        let canonical = host_path
            .canonicalize()
            .map_err(InspectErr::ResourcePathIo)?;
        let relative = canonical
            .strip_prefix(&self.root)
            .ok()
            .and_then(Path::to_str)
            .ok_or(InspectErr::ResourcePath)?
            .replace('\\', "/");
        let virtual_path = resource_virtual_path(&relative).ok_or(InspectErr::ResourcePath)?;
        if !canonical.is_file() {
            return Err(InspectErr::ResourcePath);
        }

        self.loaded_projects().await?;
        let absolute = EnginePath::plain(&canonical).replace('\\', "/");
        let guarded = self.guarded_client();
        let lookup = self
            .checked(guarded.stock().get_relative_path(&absolute))
            .await??;
        if lookup.rel_path.is_empty() {
            return Ok(ResourceRead::Unavailable {
                message: lookup.error_string,
                resource_name: None,
                archive_matches: None,
            });
        }
        let resource_name = lookup.rel_path.replace('\\', "/");
        if !resource_name_path(&resource_name)
            .is_some_and(|path| path.eq_ignore_ascii_case(&relative))
        {
            return Err(InspectErr::ResourceIdentity);
        }
        self.read_resource(
            &resource_name,
            virtual_path,
            ResourceReadContext::RegisteredFile,
        )
        .await
    }

    async fn read_resource(
        &self,
        wire: &str,
        virtual_path: PakVirtualPath,
        context: ResourceReadContext<'_>,
    ) -> Result<ResourceRead, InspectErr> {
        let guarded = self.guarded_client();
        let stock = guarded.stock();
        let info = self.checked(stock.get_resource_info_reply(wire)).await??;
        let readable = info
            .is_ok()
            .ok_or_else(|| CallErr::InvalidHandlerResponse {
                api_func: "GetResourceInfo".into(),
                reason: "expected status 0 or 1".into(),
            })?;

        let name = info.resource_name.replace('\\', "/");
        let matches_name = match context {
            ResourceReadContext::ProjectRelative(_) => resource_name_path(&name)
                .is_some_and(|path| path.eq_ignore_ascii_case(virtual_path.relative_slash_path())),
            ResourceReadContext::ResourceName | ResourceReadContext::RegisteredFile => {
                name.eq_ignore_ascii_case(wire)
            }
        };
        if (readable || !name.is_empty()) && !matches_name {
            return Err(InspectErr::ResourceIdentity);
        }
        if !readable {
            let resource_name = if !name.is_empty() {
                Some(name)
            } else if matches!(context, ResourceReadContext::RegisteredFile) {
                Some(wire.to_owned())
            } else {
                None
            };
            let archive_matches = if resource_name.is_none() {
                tokio::task::spawn_blocking(move || installed_archive_matches(&virtual_path))
                    .await
                    .ok()
                    .flatten()
            } else {
                None
            };
            return Ok(ResourceRead::Unavailable {
                message: info.message,
                resource_name,
                archive_matches,
            });
        }

        if let ResourceReadContext::ProjectRelative(path) = context {
            let expected = path.canonicalize().map_err(InspectErr::ResourcePathIo)?;
            if !expected.starts_with(&self.root) {
                return Err(InspectErr::ResourceIdentity);
            }
            let observed = Path::new(&info.absolute_path);
            if !observed.is_absolute() || observed.canonicalize().ok().as_ref() != Some(&expected) {
                // Some stock readers report the import source as absolutePath.
                let absolute = EnginePath::plain(&expected).replace('\\', "/");
                let lookup = self.checked(stock.get_relative_path(&absolute)).await??;
                if !lookup
                    .rel_path
                    .replace('\\', "/")
                    .eq_ignore_ascii_case(&name)
                {
                    return Err(InspectErr::ResourceIdentity);
                }
            }
        }
        Ok(ResourceRead::Readable { info })
    }
}

fn resource_name_path(name: &str) -> Option<&str> {
    let (guid, path) = name.strip_prefix('{')?.split_once('}')?;
    (guid.len() == 16 && guid.bytes().all(|digit| digit.is_ascii_hexdigit())).then_some(path)
}

fn resource_virtual_path(relative: &str) -> Option<PakVirtualPath> {
    let path = PakVirtualPath::new(format!("/{relative}")).ok()?;
    path.extraction_path().ok()?;
    Some(path)
}

fn installed_archive_matches(path: &PakVirtualPath) -> Option<Vec<String>> {
    let install = Installation::resolve().ok()?;
    let game = install.game().ok()?;
    let files = PakFiles::from_addons_dir(game.addons_dir()).ok()?;
    files.verify().ok()?;
    let matches = files
        .files()
        .filter(|entry| entry.path().eq_ignore_ascii_case(path.as_str()))
        .map(|entry| EnginePath::plain(entry.archive_path()))
        .collect::<BTreeSet<_>>();
    files.verify().ok()?;
    Some(matches.into_iter().collect())
}
