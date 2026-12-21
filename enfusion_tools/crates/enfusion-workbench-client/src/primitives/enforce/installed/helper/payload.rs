//! The embedded add-on payload, compiled in at build time.
//!
//! Shared non-handler sources and the add-on project live in `helper-addon/`.
//! Primitives owned by this module live under `scripts/`, editor-owned
//! handlers live in each editor's `primitives/` module, and an operation's
//! handler lives in `operations/scripts/`. The embedded sources
//! supply the installed scripts and the source tag reported by `EWC_Ping`.

use std::{borrow::Cow, fmt::Write as _, sync::OnceLock};

use sha2::{Digest, Sha256};

const SOURCE_TAG_TOKEN: &str = "@HELPER_SOURCE_TAG@";
const BUILD_FILE: &str = "Scripts/WorkbenchGame/EWC/EWC_HelperBuild.c";

struct EmbeddedPayload {
    files: Vec<(&'static str, Cow<'static, str>)>,
    source_tag: String,
}

pub fn source_tag() -> &'static str {
    &embedded_payload().source_tag
}

/// Relative path of every managed file (forward slashes, exactly as
/// recorded in the manifest) paired with its exact contents.
///
/// The list contains every wire handler plus two non-handler scripts:
/// `EWC_Protocol.c` (shared handler-response fields) and
/// `EWC_HelperBuild.c` (constants `EWC_Ping` references at compile time).
/// `EWC_AcceptanceFixture.c` is both — a handler and the `EWC_AcceptanceState`
/// store `EWC_Quit` consumes. The payload also includes the project and its license.
pub fn payload() -> impl ExactSizeIterator<Item = (&'static str, &'static str)> {
    embedded_payload()
        .files
        .iter()
        .map(|(name, contents)| (*name, contents.as_ref()))
}

/// The handlers of `crate::operations`.
const fn operation_scripts() -> [(&'static str, &'static str); 38] {
    macro_rules! script {
        ($name:literal) => {
            (
                concat!("Scripts/WorkbenchGame/EWC/", $name),
                include_str!(concat!("../../../../operations/scripts/", $name)),
            )
        };
    }
    [
        script!("EWC_ComponentAdd.c"),
        script!("EWC_ComponentList.c"),
        script!("EWC_ComponentRemove.c"),
        script!("EWC_EntityArrayAdd.c"),
        script!("EWC_EntityArrayItems.c"),
        script!("EWC_EntityArrayRemove.c"),
        script!("EWC_EntityCreate.c"),
        script!("EWC_EntityDelete.c"),
        script!("EWC_EntityDuplicate.c"),
        script!("EWC_EntityGet.c"),
        script!("EWC_EntityList.c"),
        script!("EWC_EntityMove.c"),
        script!("EWC_EntityObjectClassSet.c"),
        script!("EWC_EntityProperties.c"),
        script!("EWC_EntityProperty.c"),
        script!("EWC_EntityPropertyClear.c"),
        script!("EWC_EntityPropertyGet.c"),
        script!("EWC_EntityPropertySet.c"),
        script!("EWC_EntityRename.c"),
        script!("EWC_EntityReparent.c"),
        script!("EWC_EntityRotate.c"),
        script!("EWC_EntityValueRequest.c"),
        script!("EWC_EntityWorldTransform.c"),
        script!("EWC_LayerActivate.c"),
        script!("EWC_LayerActive.c"),
        script!("EWC_LayerInfo.c"),
        script!("EWC_LayerList.c"),
        script!("EWC_LayerRead.c"),
        script!("EWC_LayerSetLocked.c"),
        script!("EWC_ResourceSearch.c"),
        script!("EWC_SelectionGet.c"),
        script!("EWC_SelectionSet.c"),
        script!("EWC_TerrainBounds.c"),
        script!("EWC_TerrainHeight.c"),
        script!("EWC_TerrainSample.c"),
        script!("EWC_WorldQueryRadius.c"),
        script!("EWC_WorldQueryTrace.c"),
        script!("EWC_WorldRead.c"),
    ]
}

fn embedded_payload() -> &'static EmbeddedPayload {
    macro_rules! script {
        ($name:literal) => {
            (
                concat!("Scripts/WorkbenchGame/EWC/", $name),
                include_str!(concat!(
                    "../../../../../helper-addon/Scripts/WorkbenchGame/EWC/",
                    $name
                )),
            )
        };
    }
    macro_rules! editor_script {
        ($editor:literal, $name:literal) => {
            (
                concat!("Scripts/WorkbenchGame/EWC/", $name),
                include_str!(concat!(
                    "../../../../editors/",
                    $editor,
                    "/primitives/",
                    $name
                )),
            )
        };
    }
    macro_rules! primitive_script {
        ($name:literal) => {
            (
                concat!("Scripts/WorkbenchGame/EWC/", $name),
                include_str!(concat!("../scripts/", $name)),
            )
        };
    }
    static PAYLOAD: OnceLock<EmbeddedPayload> = OnceLock::new();

    PAYLOAD.get_or_init(|| {
        // A project may already load DTC_Transfer in its game script module.
        static UPLOADER: std::sync::LazyLock<String> = std::sync::LazyLock::new(|| {
            enfusion_connector::TRANSFER_SCRIPT.replace("DTC_Transfer", "EWC_ScreenshotTransfer")
        });
        let mut files = vec![
            (
                "addon.gproj",
                include_str!("../../../../../helper-addon/addon.gproj"),
            ),
            (
                "license.txt",
                include_str!("../../../../../helper-addon/license.txt"),
            ),
            script!("EWC_Protocol.c"),
            script!("EWC_WorldEdit.c"),
            script!("EWC_AcceptanceFixture.c"),
            primitive_script!("EWC_Screenshot.c"),
            primitive_script!("EWC_WorldGrid.c"),
            primitive_script!("EWC_Camera.c"),
            (
                "Scripts/WorkbenchGame/EWC/EWC_ScreenshotTransfer.c",
                UPLOADER.as_str(),
            ),
            primitive_script!("EWC_ModType.c"),
        ];

        files.extend([
            editor_script!("anim", "EWC_AnimSave.c"),
            editor_script!("audio", "EWC_AudioSave.c"),
            editor_script!("behavior", "EWC_BehaviorSave.c"),
            editor_script!("string", "EWC_Localization.c"),
            primitive_script!("EWC_ModBind.c"),
            primitive_script!("EWC_ModClose.c"),
            primitive_script!("EWC_ModExecuteAction.c"),
            primitive_script!("EWC_ModGetCmdLine.c"),
            primitive_script!("EWC_ModGetNumContainers.c"),
            primitive_script!("EWC_ModSave.c"),
            editor_script!("particle", "EWC_ParticleSave.c"),
            primitive_script!("EWC_Ping.c"),
            editor_script!("proc_anim", "EWC_ProcAnimSave.c"),
            primitive_script!("EWC_Quit.c"),
            primitive_script!("EWC_ResourcePath.c"),
            primitive_script!("EWC_ResourceRegister.c"),
            primitive_script!("EWC_ResourceRebuild.c"),
            primitive_script!("EWC_RmContainerInventory.c"),
            primitive_script!("EWC_RmDocuments.c"),
            primitive_script!("EWC_RmRegisterResourceFile.c"),
            primitive_script!("EWC_SaveAll.c"),
            editor_script!("script", "EWC_ScriptOwners.c"),
            editor_script!("script", "EWC_ScriptReload.c"),
            editor_script!("script", "EWC_ScriptEditor.c"),
            primitive_script!("EWC_WbModClose.c"),
            primitive_script!("EWC_WbModOpen.c"),
            primitive_script!("EWC_WbModPresence.c"),
            editor_script!("world", "EWC_PlayMode.c"),
            editor_script!("world", "EWC_WorldBinding.c"),
            editor_script!("world", "EWC_WorldFileLayers.c"),
            editor_script!("world", "EWC_WorldLayers.c"),
            editor_script!("world", "EWC_WorldSave.c"),
            script!("EWC_HelperBuild.c"),
        ]);
        files.extend(operation_scripts());
        files.sort_unstable_by_key(|(name, _)| *name);
        let mut digest = Sha256::new();
        for (name, contents) in &files {
            digest.update(Sha256::digest(name.as_bytes()));
            digest.update(Sha256::digest(contents.as_bytes()));
        }
        let source_tag = lower_hex(&digest.finalize());
        let files = files
            .into_iter()
            .map(|(name, contents)| {
                // Hash the template above so the inserted value does not hash itself.
                let contents = if name == BUILD_FILE {
                    Cow::Owned(contents.replace(SOURCE_TAG_TOKEN, &source_tag))
                } else {
                    Cow::Borrowed(contents)
                };
                (name, contents)
            })
            .collect();
        EmbeddedPayload { files, source_tag }
    })
}

pub fn lower_hex(bytes: &[u8]) -> String {
    let mut hex = String::new();
    for byte in bytes {
        let _ = write!(hex, "{byte:02x}");
    }
    hex
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "the payload contract test fails fast when its required helper source is absent"
)]
mod tests {
    use super::{
        super::super::HELPER_PROTOCOL_VERSION, BUILD_FILE, SOURCE_TAG_TOKEN, payload, source_tag,
    };

    #[test]
    fn helper_build_source_reports_embedded_identity() {
        let (_, content) = payload()
            .find(|(name, _)| *name == BUILD_FILE)
            .expect("EWC_HelperBuild.c is part of the payload");

        assert!(
            content.contains(&format!("PROTOCOL_VERSION = \"{HELPER_PROTOCOL_VERSION}\"")),
            "EWC_HelperBuild.c must report HELPER_PROTOCOL_VERSION ({HELPER_PROTOCOL_VERSION})"
        );
        assert!(content.contains(&format!("SOURCE_TAG = \"{}\"", source_tag())));
        assert!(!content.contains(SOURCE_TAG_TOKEN));
    }
}
