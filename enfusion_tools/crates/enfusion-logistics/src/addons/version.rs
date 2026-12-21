//! enfusion-logistics - Workshop add-on versions
//! =================================================
//!
//! Workshop versions are opaque printable strings. They usually resemble
//! semantic versions, but the Workshop contract does not promise revision
//! precedence. Ordering is lexical only, for deterministic collections; it
//! never answers which revision is newer.

use std::{
    fmt::{self, Display, Formatter},
    str::FromStr,
};

use thiserror::Error;

/// Maximum accepted UTF-8 byte length of a Workshop version.
const VERSION_MAX_BYTES: usize = 128;

/// Version identifier assigned to one published add-on revision.
///
/// [`Ord`] and [`PartialOrd`] compare the original text lexically so callers
/// can build deterministic collections. They do not express revision
/// precedence; only exact equality is meaningful to acquisition.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, serde::Serialize)]
#[serde(transparent)]
pub struct AddonVersion(String);

impl AddonVersion {
    /// Return the version text exactly as supplied by the Workshop.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Display for AddonVersion {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(&self.0)
    }
}

impl FromStr for AddonVersion {
    type Err = AddonVersionErr;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        if value.is_empty() {
            return Err(AddonVersionErr::Empty);
        }
        if value.len() > VERSION_MAX_BYTES {
            return Err(AddonVersionErr::TooLong { found: value.len() });
        }
        if let Some(found) = value.chars().find(|character| character.is_control()) {
            return Err(AddonVersionErr::Control { found });
        }
        if value.trim() != value {
            return Err(AddonVersionErr::SurroundingWhitespace);
        }
        Ok(Self(value.to_owned()))
    }
}

impl TryFrom<String> for AddonVersion {
    type Error = AddonVersionErr;

    fn try_from(value: String) -> Result<Self, Self::Error> {
        value.parse()
    }
}

impl<'de> serde::Deserialize<'de> for AddonVersion {
    fn deserialize<D: serde::Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        let value = <String as serde::Deserialize>::deserialize(deserializer)?;
        value.parse().map_err(serde::de::Error::custom)
    }
}

/// Rejected Workshop version text.
#[derive(Clone, Copy, Debug, Eq, Error, PartialEq)]
pub enum AddonVersionErr {
    /// The version was empty.
    #[error("Workshop version is empty")]
    Empty,
    /// The version exceeded the defensive input limit.
    #[error("Workshop version is {found} bytes; maximum is {VERSION_MAX_BYTES}")]
    TooLong {
        /// UTF-8 bytes in the rejected version.
        found: usize,
    },
    /// The version contained a control character.
    #[error("Workshop version contains control character {found:?}")]
    Control {
        /// First rejected control character.
        found: char,
    },
    /// The version began or ended with whitespace.
    #[error("Workshop version has surrounding whitespace")]
    SurroundingWhitespace,
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "parser fixtures stop immediately with the exact version-text expectation"
)]
mod tests {
    use super::*;

    #[test]
    fn accepts_workshop_shaped_text_verbatim() {
        let version: AddonVersion = "0.16.5150".parse().expect("a plain version parses");
        assert_eq!(version.as_str(), "0.16.5150");
        assert_eq!(version.to_string(), "0.16.5150");

        // Exactly the defensive limit is still accepted; the bound rejects
        // strictly larger values.
        assert!(
            "x".repeat(VERSION_MAX_BYTES)
                .parse::<AddonVersion>()
                .is_ok()
        );
    }

    #[test]
    fn rejects_empty_oversized_control_and_padded_text() {
        assert_eq!("".parse::<AddonVersion>(), Err(AddonVersionErr::Empty));
        assert_eq!(
            "x".repeat(VERSION_MAX_BYTES + 1).parse::<AddonVersion>(),
            Err(AddonVersionErr::TooLong {
                found: VERSION_MAX_BYTES + 1
            })
        );
        assert_eq!(
            "1.0\n".parse::<AddonVersion>(),
            Err(AddonVersionErr::Control { found: '\n' })
        );
        assert_eq!(
            " 1.0".parse::<AddonVersion>(),
            Err(AddonVersionErr::SurroundingWhitespace)
        );

        assert!(
            serde_json::from_str::<AddonVersion>("\" 1.0\"").is_err(),
            "deserialization funnels through the same validation"
        );
    }
}
