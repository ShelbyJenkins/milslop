use super::*;
use std::collections::BTreeMap;

use crate::diagnostics::WorkshopAdvice;
use duct_ops_enfusion::addons::WorkshopRevision;
use enfusion_workbench_client::ValidateScriptsResponse;

pub struct ScriptFailure {
    configuration: String,
    errors: Vec<(WorkshopRevision, String)>,
}

impl ScriptFailure {
    pub async fn capture(
        report: &Value,
        configuration: String,
        connection: &Connection,
    ) -> Option<Self> {
        let result = report.get("result")?;
        let validation =
            ValidateScriptsResponse::deserialize(result.get("validation").unwrap_or(result))
                .ok()?;
        if validation.success || validation.errors.is_empty() {
            return None;
        }
        let mut installed: BTreeMap<_, _> = connection
            .plan
            .resolved()
            .iter()
            .filter_map(WorkshopRevision::from_addon)
            .map(|revision| (revision.id, revision))
            .collect();
        if installed.is_empty() {
            return None;
        }
        let owners = connection
            .workbench
            .script_error_owners(&validation.errors)
            .await
            .ok()?;
        let mut errors = Vec::new();
        for (owner, error) in owners.into_iter().zip(validation.errors) {
            if let Some(id) = owner
                && let Some(revision) = installed.remove(&id)
            {
                errors.push((
                    revision,
                    format!(
                        "{configuration} script validation failed at {}:{}.\n{}",
                        error.file, error.line, error.error
                    ),
                ));
            }
        }
        (!errors.is_empty()).then_some(Self {
            configuration,
            errors,
        })
    }

    pub async fn annotate(
        self,
        report: CallToolResult,
        project: PathBuf,
        command: String,
        start: Arc<WorkbenchStart>,
    ) -> CallToolResult {
        let Some(advice) =
            WorkshopAdvice::check(self.errors, start.addons.clone(), "This run loaded").await
        else {
            return report;
        };
        let mut open = advice.options.clone();
        if let Some(world) = &start.world {
            open.insert("world".into(), json!(world));
        }
        if start.no_sound != WorkbenchStart::DEFAULT_NO_SOUND {
            open.insert("no_sound".into(), json!(start.no_sound));
        }
        let action = if advice.manual {
            "After updating the supplied copy, reopen the project"
        } else if matches!(start.addons, Acquire::Exact(_)) {
            "To try the published revision for one run, close and reopen the project"
        } else {
            "To update this project's Workshop add-ons, close and reopen the project"
        };
        let settings = if open.is_empty() {
            String::new()
        } else {
            format!(" with {}", json!(open))
        };
        let retry_action = if command == "reload-scripts" {
            "script reload"
        } else {
            "script validation"
        };
        let instruction = format!(
            "{action}{settings}, then rerun {} {retry_action}.",
            self.configuration
        );
        let operation = command.replace('-', "_");
        let gproj = EnginePath::plain(&project);
        let retry = json!([
            {"tool":"workbench","arguments":{"gproj":gproj,"close":{}}},
            {"tool":"workbench","arguments":{"gproj":gproj,"open":open}},
            {"tool":"workbench","arguments":{"gproj":gproj,operation:{"configuration":self.configuration}}},
        ]);
        advice.finish(report, instruction, retry)
    }
}
