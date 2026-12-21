use std::time::{Duration, Instant};

use duct_ops_enfusion::addons::WorkshopRevision;
use enfusion_logistics::{Acquire, Freshness, MetadataLookup, WorkshopClient};
use rmcp::model::{CallToolResult, JsonObject};
use serde::Deserialize;
use serde_json::{Value, json};
use tokio::task;

pub struct WorkshopAdvice {
    details: String,
    pub options: JsonObject,
    pub manual: bool,
}

impl WorkshopAdvice {
    pub async fn check(
        failures: Vec<(WorkshopRevision, String)>,
        policy: Acquire,
        selection: &'static str,
    ) -> Option<Self> {
        // A slow Workshop must not hide the original error or hold the editor lease.
        let deadline = Instant::now() + Duration::from_secs(10);
        let lookup = task::spawn_blocking(move || {
            let workshop = WorkshopClient::new().ok()?;
            let mut pins = match policy {
                Acquire::Exact(pins) => Some(pins),
                _ => None,
            };
            let mut details = Vec::new();
            let mut manual = false;
            let mut update_via_launcher = false;
            for (addon, diagnostic) in failures {
                if Instant::now() >= deadline {
                    break;
                }
                let Ok(MetadataLookup::Found { metadata }) =
                    workshop.lookup(addon.id, None, Freshness::Refresh)
                else {
                    continue;
                };
                let published = metadata.current_version;
                if published == addon.version {
                    continue;
                }
                let mut detail = format!(
                    "{diagnostic}\n{selection} {} at {}. The Workshop has {published} available.",
                    metadata.name, addon.version
                );
                if let Some(pins) = &mut pins
                    && pins.insert(addon.id, published.clone()).is_some()
                {
                    detail.push_str(&format!(
                        " This launch explicitly requested {}.",
                        addon.version
                    ));
                }
                if let Some(path) = addon.fixed_copy {
                    manual = true;
                    detail.push_str(&format!(" This launch reads {path} directly. Update that copy to {published} while the project is closed."));
                } else {
                    update_via_launcher = true;
                }
                details.push(detail);
            }
            if details.is_empty() {
                return None;
            }
            let mut options = JsonObject::new();
            if let Some(pins) = pins {
                let revisions: Vec<_> = pins
                    .into_iter()
                    .map(|(id, version)| format!("{id}={version}"))
                    .collect();
                options.insert("addon_version".into(), json!(revisions));
            } else if update_via_launcher {
                options.insert("update_addons".into(), Value::Bool(true));
            }
            Some(Self {
                details: details.join("\n\n"),
                options,
                manual,
            })
        });
        tokio::time::timeout_at(deadline.into(), lookup)
            .await
            .ok()?
            .ok()?
    }

    pub fn finish(
        self,
        mut report: CallToolResult,
        instruction: String,
        retry: Value,
    ) -> CallToolResult {
        let Some(mut body) = report.structured_content.take() else {
            return report;
        };
        body["message"] = json!(format!("{}\n\n{instruction}", self.details));
        if !self.manual {
            body["retry"] = retry;
        }
        CallToolResult::structured_error(body)
    }

    pub async fn startup(
        report: CallToolResult,
        tool: &str,
        arguments: JsonObject,
        path: &[String],
    ) -> CallToolResult {
        let body = report.structured_content.as_ref();
        let Some(addon) = body
            .and_then(|b| b.get("workshop_addon"))
            .and_then(|v| WorkshopRevision::deserialize(v).ok())
        else {
            return report;
        };
        let Some(message) = body.and_then(|b| b["message"].as_str()) else {
            return report;
        };
        let mut arguments = Value::Object(arguments);
        let mut options = &mut arguments;
        for op in path {
            let Some(fields) = options.get_mut(op) else {
                return report;
            };
            options = fields;
        }
        let Some(options) = options.as_object_mut() else {
            return report;
        };
        let Ok(pins) = options
            .get("addon_version")
            .map(Vec::<String>::deserialize)
            .transpose()
        else {
            return report;
        };
        let Ok(policy) = Acquire::from_options(
            options
                .get("update_addons")
                .and_then(Value::as_bool)
                .unwrap_or(false),
            pins.as_deref().unwrap_or_default(),
        ) else {
            return report;
        };
        let Some(advice) = Self::check(
            vec![(addon, message.to_owned())],
            policy,
            "This launch selected",
        )
        .await
        else {
            return report;
        };
        options.remove("addon_version");
        options.remove("update_addons");
        options.extend(advice.options.clone());
        let action = if advice.manual {
            "After updating the supplied copy, retry the launch"
        } else {
            "Retry the launch"
        };
        let instruction = if advice.options.is_empty() {
            format!("{action}.")
        } else {
            format!("{action} with {}.", json!(advice.options))
        };
        advice.finish(
            report,
            instruction,
            json!([{"tool":tool,"arguments":arguments}]),
        )
    }
}
