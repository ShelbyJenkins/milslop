use std::fmt::{self, Display, Formatter};

use non_empty_string::NonEmptyString;

use crate::ParamErr;

#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ListName(NonEmptyString);

impl ListName {
    pub fn parse(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let raw = raw.into();
        if raw.contains(',') {
            return Err(ParamErr::new(
                parameter,
                raw,
                "the name contains a comma, which separates entries in this parameter",
            ));
        }
        if raw.chars().any(char::is_control) {
            return Err(ParamErr::new(
                parameter,
                raw,
                "the name contains a control character",
            ));
        }
        if raw.trim() != raw {
            return Err(ParamErr::new(
                parameter,
                raw,
                "the name has surrounding whitespace",
            ));
        }
        NonEmptyString::new(raw)
            .map(Self)
            .map_err(|raw| ParamErr::new(parameter, raw, "the name is empty"))
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        self.0.as_str()
    }

    #[must_use]
    pub fn into_inner(self) -> NonEmptyString {
        self.0
    }
}

impl Display for ListName {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.as_str())
    }
}

impl AsRef<str> for ListName {
    fn as_ref(&self) -> &str {
        self.as_str()
    }
}

/// A nonempty engine credential whose normal presentation and parse errors
/// never retain or reveal the supplied secret.
#[derive(Clone, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct Password(NonEmptyString);

impl Password {
    /// Parse a nonempty credential that can be emitted to the engine.
    ///
    /// Errors retain only `<redacted>`, never the supplied secret.
    pub fn parse(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let raw = raw.into();
        if raw.contains('\0') {
            return Err(ParamErr::new(
                parameter,
                "<redacted>".to_string(),
                "the password contains a NUL and cannot be emitted",
            ));
        }
        NonEmptyString::new(raw).map(Self).map_err(|_| {
            ParamErr::new(parameter, "<redacted>".to_string(), "the password is empty")
        })
    }

    /// Borrow the plaintext credential for engine argument or configuration
    /// emission. Do not use this value in diagnostics.
    #[must_use]
    pub fn expose(&self) -> &str {
        self.0.as_str()
    }

    /// Consume the wrapper and return its plaintext value. Do not use the
    /// result in diagnostics.
    #[must_use]
    pub fn into_inner(self) -> NonEmptyString {
        self.0
    }
}

impl fmt::Debug for Password {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str("Password(<redacted>)")
    }
}

impl Display for Password {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str("<redacted>")
    }
}
