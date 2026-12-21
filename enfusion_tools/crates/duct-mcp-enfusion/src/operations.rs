//! Project a clap command tree into the operation properties and argv of one MCP tool.

use std::{any::TypeId, num::NonZero};

use clap::{Arg, ArgAction, Command, error::ErrorKind};
use rmcp::{ErrorData, model::JsonObject};
use serde_json::{Value, json};

pub struct Operations;

impl Operations {
    pub fn build(command: Command) -> Command {
        let mut command = command.disable_help_subcommand(true);
        command.build();
        command
    }

    pub fn properties(group: &Command) -> JsonObject {
        group
            .get_subcommands()
            .map(|command| {
                let mut properties = JsonObject::new();
                let mut required = Vec::new();
                for arg in Self::arguments(command) {
                    let key = Self::key(arg);
                    if arg.is_required_set() {
                        required.push(key.clone());
                    }
                    properties.insert(key, Self::schema(arg));
                }
                let mut schema = json!({"type":"object","additionalProperties":false});
                if let Some(help) = command.get_about() {
                    schema["description"] = json!(help.to_string());
                }
                properties.extend(Self::properties(command));
                if command.has_subcommands() {
                    schema["minProperties"] = json!(1);
                    schema["maxProperties"] = json!(1);
                }
                if !properties.is_empty() {
                    schema["properties"] = properties.into();
                }
                if !required.is_empty() {
                    schema["required"] = json!(required);
                }
                (command.get_name().replace('-', "_"), schema)
            })
            .collect()
    }

    pub fn command<'a>(group: &'a Command, key: &str) -> Option<&'a Command> {
        if key.contains('-') {
            return None;
        }
        let name = key.replace('_', "-");
        group
            .find_subcommand(&name)
            .filter(|command| command.get_name() == name)
    }

    pub fn one(group: &str, fields: JsonObject) -> Result<(String, Value), ErrorData> {
        if fields.len() > 1 {
            return Err(ErrorData::invalid_params(
                format!(
                    "Multiple {group} operations: {}",
                    fields.keys().cloned().collect::<Vec<_>>().join(", ")
                ),
                None,
            ));
        }
        fields.into_iter().next().ok_or_else(|| {
            ErrorData::invalid_params(format!("No {group} operation supplied"), None)
        })
    }

    pub fn select(
        group: &Command,
        mut fields: JsonObject,
        path: &mut Vec<String>,
    ) -> Result<Vec<String>, ErrorData> {
        let mut command = group;
        let mut argv = Vec::new();
        while command.has_subcommands() {
            argv.push(command.get_name().to_owned());
            let (key, args) = Self::one(command.get_name(), fields)?;
            path.push(key.clone());
            command = Self::command(command, &key).ok_or_else(|| {
                ErrorData::invalid_params(
                    format!("Unknown {} operation '{key}'", command.get_name()),
                    None,
                )
            })?;
            let Value::Object(args) = args else {
                return Err(ErrorData::invalid_params(
                    format!("{key} arguments must be an object"),
                    None,
                ));
            };
            fields = args;
        }
        argv.extend(Self::argv(command, fields)?);
        Ok(argv)
    }

    fn arguments(command: &Command) -> impl Iterator<Item = &Arg> {
        command.get_arguments().filter(|arg| {
            !matches!(
                arg.get_action(),
                ArgAction::Help | ArgAction::HelpShort | ArgAction::HelpLong | ArgAction::Version
            )
        })
    }

    fn key(arg: &Arg) -> String {
        arg.get_long()
            .unwrap_or_else(|| arg.get_id().as_str())
            .replace('-', "_")
    }

    fn kind(arg: &Arg) -> &'static str {
        let id = arg.get_value_parser().type_id();
        macro_rules! integer {
            ($($ty:ty),+) => { $(id == TypeId::of::<$ty>() || id == TypeId::of::<NonZero<$ty>>())||+ };
        }
        if !arg.get_action().takes_values() {
            "boolean"
        } else if id == TypeId::of::<f32>() || id == TypeId::of::<f64>() {
            "number"
        } else if arg.get::<duct_ops_enfusion::cli::Integer>().is_some()
            || integer!(
                i8, i16, i32, i64, i128, isize, u8, u16, u32, u64, u128, usize
            )
        {
            "integer"
        } else {
            "string"
        }
    }

    fn repeated(arg: &Arg) -> bool {
        matches!(arg.get_action(), ArgAction::Append)
            || arg.get_num_args().is_some_and(|n| n.max_values() > 1)
    }

    fn schema(arg: &Arg) -> Value {
        let kind = Self::kind(arg);
        let mut scalar = json!({"type":kind});
        let choices: Vec<_> = arg
            .get_possible_values()
            .into_iter()
            .filter(|v| !v.is_hide_set())
            .map(|v| v.get_name().to_owned())
            .collect();
        if kind != "boolean" && !choices.is_empty() {
            scalar["enum"] = json!(choices);
        }
        let repeated = Self::repeated(arg);
        let mut schema = if repeated {
            json!({"type":"array","items":scalar})
        } else {
            scalar
        };
        let mut defaults = Vec::new();
        for raw in arg.get_default_values() {
            let value = raw.to_str().expect("clap schema defaults are UTF-8");
            let typed = |text: &str| match kind {
                "number" | "integer" | "boolean" => {
                    serde_json::from_str(text).expect("typed clap default")
                }
                _ => Value::String(text.to_owned()),
            };
            if let Some(delimiter) = arg.get_value_delimiter() {
                defaults.extend(value.split(delimiter).map(typed));
            } else {
                defaults.push(typed(value));
            }
        }
        if !defaults.is_empty() {
            schema["default"] = if repeated {
                Value::Array(defaults)
            } else {
                defaults.remove(0)
            };
        }
        if let Some(help) = arg.get_help() {
            schema["description"] = json!(help.to_string());
        }
        schema
    }

    pub fn argv(command: &Command, mut fields: JsonObject) -> Result<Vec<String>, ErrorData> {
        let mut argv = vec![command.get_name().to_owned()];
        let mut positionals = Vec::new();
        for arg in Self::arguments(command) {
            let key = Self::key(arg);
            let Some(value) = fields.remove(&key).or_else(|| {
                (matches!(arg.get_action(), ArgAction::SetTrue)
                    && arg
                        .get_default_values()
                        .first()
                        .is_some_and(|v| v == "true"))
                .then_some(Value::Bool(true))
            }) else {
                continue;
            };
            let option = arg
                .get_long()
                .map(|s| format!("--{s}"))
                .or_else(|| arg.get_short().map(|s| format!("-{s}")));
            if !arg.get_action().takes_values() {
                let enabled = value.as_bool().ok_or_else(|| {
                    ErrorData::invalid_params(format!("{key} must be a boolean"), None)
                })?;
                if enabled == matches!(arg.get_action(), ArgAction::SetTrue) {
                    argv.push(option.expect("a clap flag has an option name"));
                }
                continue;
            }
            let values = if Self::repeated(arg) {
                value.as_array().map(Vec::as_slice).ok_or_else(|| {
                    ErrorData::invalid_params(format!("{key} must be an array"), None)
                })?
            } else {
                std::slice::from_ref(&value)
            };
            for value in values {
                let text = match value {
                    Value::String(s) => s.to_owned(),
                    Value::Number(n) if matches!(Self::kind(arg), "number" | "integer") => {
                        n.to_string()
                    }
                    _ => {
                        return Err(ErrorData::invalid_params(
                            format!("{key} expects a {} value", Self::kind(arg)),
                            None,
                        ));
                    }
                };
                if let Some(option) = &option {
                    argv.push(format!("{option}={text}"));
                } else {
                    positionals.push((
                        arg.get_index().expect("built clap positional has an index"),
                        text,
                    ));
                }
            }
        }
        if let Some(key) = fields.keys().next() {
            let flag = format!("--{}", key.replace('_', "-"));
            let mut parser = command.clone();
            let error = match parser.try_get_matches_from_mut([command.get_name(), &flag]) {
                Err(error) if error.kind() == ErrorKind::UnknownArgument => error,
                _ => parser.error(
                    ErrorKind::UnknownArgument,
                    format!("unexpected argument '{flag}' found"),
                ),
            };
            return Err(ErrorData::invalid_params(error.to_string(), None));
        }
        if !positionals.is_empty() {
            positionals.sort_by_key(|(index, _)| *index);
            argv.push("--".into());
            argv.extend(positionals.into_iter().map(|(_, text)| text));
        }
        Ok(argv)
    }
}
