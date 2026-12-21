//! duct-ops-enfusion - Engine log redaction
//! ======================================

use enfusion_logistics::{CliParamsReport, launch::LaunchId};

const FLAG: &str = "-ductLaunchId";
const HIDDEN: &str = "[REDACTED]";

/// Remove engine credentials and private launch identifiers from a log line or diagnostic.
#[must_use]
pub fn redact(line: &str) -> String {
    let report = CliParamsReport::parse(line);
    let Some(invocation) = report.invocations.first() else {
        return redact_ids(line);
    };
    let mut arguments = invocation.redacted_arguments();
    let mut args = arguments.iter_mut();
    while let Some(arg) = args.next() {
        if arg.eq_ignore_ascii_case(FLAG) {
            if let Some(value) = args.next() {
                HIDDEN.clone_into(value);
            }
        } else if let Some((flag, _)) = arg.split_once('=')
            && flag.eq_ignore_ascii_case(FLAG)
        {
            *arg = format!("{flag}={HIDDEN}");
        }
    }
    let encoded = serde_json::to_string(&arguments)
        .unwrap_or_else(|_| r#"["<redaction failed>"]"#.to_owned());
    let prefix = line
        .split_once("CLI Params:")
        .map_or("", |(prefix, _)| prefix);
    let mut output = redact_ids(&format!("{prefix}CLI Params: {encoded}"));
    for id in invocation.launch_ids.iter().filter(|id| !id.is_empty()) {
        output = output.replace(id, HIDDEN);
    }
    output
}

fn redact_ids(mut text: &str) -> String {
    let mut output = String::with_capacity(text.len());
    while let Some(start) = text
        .as_bytes()
        .windows(FLAG.len())
        .position(|window| window.eq_ignore_ascii_case(FLAG.as_bytes()))
    {
        let (before, flag_and_value) = text.split_at(start);
        let (flag, tail) = flag_and_value.split_at(FLAG.len());
        output.push_str(before);
        let previous = output.as_bytes().last().copied();
        output.push_str(flag);
        text = tail;
        if previous.is_some_and(|b| !b.is_ascii_whitespace() && !matches!(b, b'\'' | b'"')) {
            continue;
        }
        let tail = tail.strip_prefix(['\'', '"']).unwrap_or(tail);
        let trimmed = tail.trim_ascii_start();
        let value = if let Some(after_equals) = trimmed.strip_prefix('=') {
            after_equals.trim_ascii_start()
        } else if trimmed.len() < tail.len() {
            trimmed
        } else {
            continue;
        };
        let (value, end) = match value.chars().next() {
            Some(quote @ ('\'' | '"')) => {
                let (_, value) = value.split_at(quote.len_utf8());
                (value, value.find(quote).unwrap_or(value.len()))
            }
            _ => (
                value,
                value
                    .find(|c: char| c.is_ascii_whitespace())
                    .unwrap_or(value.len()),
            ),
        };
        let (separators, _) = text.split_at(text.len().saturating_sub(value.len()));
        output.push_str(separators);
        if end != 0 {
            output.push_str(HIDDEN);
        }
        (_, text) = value.split_at(end);
    }
    output.push_str(text);
    redact_bare_ids(&output)
}

fn redact_bare_ids(mut text: &str) -> String {
    let mut output = String::with_capacity(text.len());
    let mut previous_is_alphanumeric = false;
    while let Some(first) = text.chars().next() {
        // A bare launch UUID has 36 ASCII bytes and cannot be part of a longer word.
        if !previous_is_alphanumeric
            && first.is_ascii_hexdigit()
            && let Some((candidate, rest)) = text.split_at_checked(36)
            && candidate.as_bytes().get(8) == Some(&b'-')
            && rest
                .as_bytes()
                .first()
                .is_none_or(|b| !b.is_ascii_alphanumeric())
            && LaunchId::parse(candidate).is_ok()
        {
            output.push_str(HIDDEN);
            text = rest;
            previous_is_alphanumeric = true;
        } else {
            output.push(first);
            (_, text) = text.split_at(first.len_utf8());
            previous_is_alphanumeric = first.is_ascii_alphanumeric();
        }
    }
    output
}
