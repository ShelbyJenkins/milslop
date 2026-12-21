//! All 6 native built-ins — implemented in engine code, available with no
//! add-on and no scripts of your own. See `docs/NET_API.md` §2. The
//! documented `EvaluateScript` name is not dispatched.

use std::time::Duration;

use serde::{Deserialize, Serialize};

// Public response structs derive both `Deserialize` (to parse the Workbench's
// reply) and `Serialize` (so callers can re-emit them as JSON output).

use super::Native;
use crate::CallErr;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize, Serialize)]
pub struct RunningStatus {
    #[serde(rename = "IsRunning")]
    pub is_running: bool,
    /// The meaningful half of the two fields: the process answers before
    /// compilation finishes, so `is_running` alone is not a readiness probe.
    #[serde(rename = "ScriptsCompiled")]
    pub scripts_compiled: bool,
}

#[derive(Debug, Clone, Serialize)]
struct OpenResourceRequest<'a> {
    #[serde(rename = "ResourceName")]
    resource_name: &'a str,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize, Serialize)]
pub struct OpenResourceResponse {
    #[serde(rename = "Opened")]
    pub opened: bool,
}

#[derive(Debug, Clone, Serialize)]
struct BringModuleWindowToFrontRequest<'a> {
    #[serde(rename = "ModuleName")]
    module_name: &'a str,
}

#[derive(Debug, Clone, Serialize)]
struct ValidateScriptsRequest<'a> {
    #[serde(rename = "Configuration")]
    configuration: &'a str,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct EmptyObjectResponse {}

/// One entry of `ValidateScripts`'s `Errors`/`Warnings` arrays.
#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct ScriptDiagnostic {
    pub error: String,
    pub file: String,
    pub line: u32,
    #[serde(rename = "fileAbs")]
    pub file_abs: Option<String>,
    pub addon: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct ValidateScriptsResponse {
    #[serde(rename = "Success")]
    pub success: bool,
    #[serde(rename = "Errors")]
    pub errors: Vec<ScriptDiagnostic>,
    #[serde(rename = "Warnings")]
    pub warnings: Vec<ScriptDiagnostic>,
}

impl Native<'_> {
    /// `ReloadScripts` recompiles and replaces the active script modules.
    ///
    /// Success is transport status `Ok` with `{}`. A compile error is
    /// transport status `Compilation failed` with `{}`, represented by
    /// [`CallErr::Protocol`] wrapping [`crate::ProtocolErr::EnvelopeStatus`]
    /// with [`crate::NetApiStatus::CompilationFailed`]. The prior helper
    /// generation remains callable after that failure, and a later successful
    /// call can recover.
    ///
    /// The endpoint accepts an active edit action and leaves it active across
    /// module replacement. During Play it reports `Compilation failed` and
    /// leaves the old generation and Play session active. It reports the same
    /// status while the Animation Editor is open. It carries no
    /// expected-state fields, so callers responsible for editor safety must
    /// establish those preconditions before dispatch.
    pub async fn reload_scripts(&self) -> Result<(), CallErr> {
        let _: EmptyObjectResponse = self.client.call("ReloadScripts", (), None).await?;
        Ok(())
    }

    /// `IsWorkbenchRunning` — the correct readiness probe for the Workbench
    /// process itself.
    pub async fn is_workbench_running(&self) -> Result<RunningStatus, CallErr> {
        self.client.call("IsWorkbenchRunning", (), None).await
    }

    /// `IsWorldEditorRunning` — reports the **module**, not whether a world
    /// document is open. Returns `is_running: true` even with an empty
    /// editor.
    pub async fn is_world_editor_running(&self) -> Result<RunningStatus, CallErr> {
        self.client.call("IsWorldEditorRunning", (), None).await
    }

    /// `OpenResource` — opens a resource in whichever module owns its type
    /// (`.ent` → World Editor, `.et` → prefab editor, `.c` → Script
    /// Editor).
    ///
    /// `resource_name` accepts **either** a bare engine-relative path
    /// (`"Scripts/Game/Foo.c"`, `"worlds/…/X.ent"` — both live-verified) or
    /// the canonical `{GUID}RelativePath` form (the resource's own GUID,
    /// from its sibling `.meta`'s `Name` field).
    ///
    /// `.gproj` files are refused (`opened: false`) — there is no runtime
    /// project switch; the target project is fixed at launch.
    ///
    /// `opened: false` also comes back for *every* input when the owning
    /// project isn't loaded, so it is a weak "bad name" signal —
    /// cross-check with [`super::Stock::get_loaded_projects`].
    pub async fn open_resource(
        &self,
        resource_name: &str,
    ) -> Result<OpenResourceResponse, CallErr> {
        self.client
            .call("OpenResource", OpenResourceRequest { resource_name }, None)
            .await
    }

    /// `BringModuleWindowToFront` — e.g. `module_name = "WorldEditor"`.
    ///
    /// Fire-and-forget, live-verified: `ResourceManager`, `ScriptEditor`,
    /// `ParticleEditor` **and a bogus module name** all return `Ok {}` —
    /// the reply confirms nothing about the module existing or gaining
    /// focus.
    ///
    /// Replies with `{}` (an empty JSON *object*, not `null`), which is
    /// validated before the wrapper discards it.
    pub async fn bring_module_window_to_front(&self, module_name: &str) -> Result<(), CallErr> {
        let _: EmptyObjectResponse = self
            .client
            .call(
                "BringModuleWindowToFront",
                BringModuleWindowToFrontRequest { module_name },
                None,
            )
            .await?;
        Ok(())
    }

    /// `ValidateScripts` — runs inside the already-open Workbench; needs no
    /// build profile and spawns no second process.
    ///
    /// **Compiles from disk at call time** \[LIVE 2026-08-11, two boots\]:
    /// a `.c` created after launch and an edit to a launch-present `.c`
    /// were both reported with file/line/addon evidence. (An earlier
    /// `[LIVE]` note recorded the opposite — new files invisible until a
    /// reload — and drove a since-deleted staleness guard in
    /// `duct-ops-enfusion`; it did not reproduce. See `docs/NET_API.md`
    /// §2.)
    ///
    /// `configuration` resolves against the engine's own script-config
    /// set, not the `.gproj` `Configurations` block \[LIVE\]: `"PC"` and
    /// `"XBOX"` were accepted on a project declaring neither beyond PC,
    /// while `"HEADLESS"` — declared by the project — was refused with
    /// `unknown configuration` (as was a garbage name). `HEADLESS` is a
    /// data-build platform, not a script configuration.
    ///
    /// A full-project validation can outlive the default budget.
    pub async fn validate_scripts(
        &self,
        configuration: &str,
    ) -> Result<ValidateScriptsResponse, CallErr> {
        self.validate_scripts_with_timeout(configuration, None)
            .await
    }

    pub(crate) async fn validate_scripts_with_timeout(
        &self,
        configuration: &str,
        timeout: Option<Duration>,
    ) -> Result<ValidateScriptsResponse, CallErr> {
        self.client
            .call(
                "ValidateScripts",
                ValidateScriptsRequest { configuration },
                timeout,
            )
            .await
    }
}

#[cfg(test)]
#[expect(
    clippy::indexing_slicing,
    clippy::unwrap_used,
    reason = "built-in endpoint tests use fixed JSON fixtures and exact-cardinality assertions as their oracles"
)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn request_shapes_match_the_wire() {
        assert_eq!(
            serde_json::to_value(OpenResourceRequest {
                resource_name: "Scripts/Game/Foo.c",
            })
            .unwrap(),
            json!({ "ResourceName": "Scripts/Game/Foo.c" })
        );
        assert_eq!(
            serde_json::to_value(BringModuleWindowToFrontRequest {
                module_name: "WorldEditor",
            })
            .unwrap(),
            json!({ "ModuleName": "WorldEditor" })
        );
        assert_eq!(
            serde_json::to_value(ValidateScriptsRequest {
                configuration: "PC"
            })
            .unwrap(),
            json!({ "Configuration": "PC" })
        );
    }

    #[test]
    fn responses_parse_from_live_shapes() {
        let status: RunningStatus =
            serde_json::from_value(json!({ "IsRunning": true, "ScriptsCompiled": false })).unwrap();
        assert!(status.is_running);
        assert!(!status.scripts_compiled);

        let validate: ValidateScriptsResponse = serde_json::from_value(json!({
            "Success": false,
            "Errors": [{
                "error": "Unknown type 'Nope'",
                "file": "Scripts/Game/Bad.c",
                "line": 3,
                "fileAbs": "C:/mod/Scripts/Game/Bad.c",
                "addon": "MyMod"
            }],
            "Warnings": []
        }))
        .unwrap();
        assert!(!validate.success);
        assert_eq!(validate.errors[0].line, 3);
        assert_eq!(validate.errors[0].addon.as_deref(), Some("MyMod"));
    }
}
