//! Native object framing and loose resource identities.

#[must_use]
pub fn native_object<'text>(text: &'text str, class: &str) -> Option<&'text str> {
    let body = text
        .trim_start_matches('\u{feff}')
        .trim()
        .strip_prefix(class)?
        .trim_start()
        .strip_prefix('{')?
        .strip_suffix('}')?
        .trim();
    let (mut nested, mut quoted, mut escaped) = (0usize, false, false);
    for character in body.chars() {
        match character {
            _ if escaped => escaped = false,
            '\\' if quoted => escaped = true,
            '"' => quoted = !quoted,
            '{' if !quoted => nested = nested.checked_add(1)?,
            '}' if !quoted => nested = nested.checked_sub(1)?,
            _ => {}
        }
    }
    (nested == 0 && !quoted && !body.is_empty()).then_some(body)
}

pub fn metadata_resource_name(text: &str) -> Option<&str> {
    let body = native_object(text, "MetaFileClass")?;
    let (field, value) = body.split_once(char::is_whitespace)?;
    if field != "Name" {
        return None;
    }
    let (name, _) = value.trim_start().strip_prefix('"')?.split_once('"')?;
    Some(name)
}

#[must_use]
pub fn resource_name_parts(name: &str) -> Option<(&str, &str)> {
    let (guid, path) = name.strip_prefix('{')?.split_once('}')?;
    (guid.len() == 16
        && guid != "0000000000000000"
        && guid.bytes().all(|digit| digit.is_ascii_hexdigit()))
    .then_some((guid, path))
}
