//! enfusion-logistics - Workshop mod identity
//! ==========================================
//!
//! [`ModId`] is the sixteen-digit hexadecimal identifier the Reforger
//! Workshop assigns to every published add-on. It is the join key across
//! the whole crate: metadata lookups, on-disk directory names, server
//! configuration entries, and removal targets all use it.

use std::{
    fmt::{self, Display, Formatter},
    str::FromStr,
};

use thiserror::Error;

/// Digits in the canonical text form of a Workshop mod ID.
const MOD_ID_DIGITS: usize = 16;

/// Identifier of a published Workshop add-on.
///
/// Sixteen hexadecimal digits, so the value always fits `u64`. The
/// canonical text form is uppercase with no prefix, matching the Workshop
/// website and the dedicated-server configuration format; parsing accepts
/// either case. Serializes as the canonical string.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ModId(u64);

impl Display for ModId {
    fn fmt(&self, f: &mut Formatter<'_>) -> fmt::Result {
        write!(f, "{:016X}", self.0)
    }
}

impl ModId {
    /// Construct an ID from its numeric representation.
    #[must_use]
    pub const fn new(value: u64) -> Self {
        Self(value)
    }

    /// Return the numeric representation of this ID.
    #[must_use]
    pub const fn get(self) -> u64 {
        self.0
    }
}

impl FromStr for ModId {
    type Err = ModIdErr;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        let character_count = value.chars().count();
        if character_count != MOD_ID_DIGITS {
            return Err(ModIdErr::Length {
                found: character_count,
            });
        }
        if let Some(found) = value.chars().find(|c| !c.is_ascii_hexdigit()) {
            return Err(ModIdErr::Digit { found });
        }
        #[expect(
            clippy::expect_used,
            reason = "exactly sixteen validated hexadecimal digits always fit in u64"
        )]
        let id = u64::from_str_radix(value, 16).expect("sixteen validated hex digits fit u64");
        Ok(Self(id))
    }
}

impl serde::Serialize for ModId {
    fn serialize<S: serde::Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        serializer.collect_str(self)
    }
}

impl<'de> serde::Deserialize<'de> for ModId {
    fn deserialize<D: serde::Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        struct HexVisitor;

        impl serde::de::Visitor<'_> for HexVisitor {
            type Value = ModId;

            fn expecting(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
                formatter.write_str("a sixteen-digit hexadecimal Workshop mod ID")
            }

            fn visit_str<E: serde::de::Error>(self, value: &str) -> Result<ModId, E> {
                value.parse().map_err(E::custom)
            }
        }

        deserializer.deserialize_str(HexVisitor)
    }
}

/// Rejected Workshop mod ID text.
#[derive(Clone, Copy, Debug, Eq, Error, PartialEq)]
pub enum ModIdErr {
    /// The text is not exactly sixteen characters long.
    #[error("expected {MOD_ID_DIGITS} hexadecimal digits, found {found} characters")]
    Length {
        /// Character count of the rejected text.
        found: usize,
    },
    /// The text contains a character outside `0-9`, `a-f`, `A-F`.
    #[error("expected hexadecimal digits, found {found:?}")]
    Digit {
        /// First offending character.
        found: char,
    },
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "parser fixtures stop immediately with the exact canonical-form expectation"
)]
mod tests {
    use super::*;

    #[test]
    fn parses_either_case_and_displays_canonical_uppercase() {
        let id: ModId = "5ab301290317994a".parse().expect("lowercase parses");
        assert_eq!(id, "5AB301290317994A".parse().expect("uppercase parses"));
        assert_eq!(id.to_string(), "5AB301290317994A");

        // Leading zeros survive the numeric round trip.
        let small = ModId::new(0xF);
        assert_eq!(small.to_string(), "000000000000000F");
        assert_eq!(
            small
                .to_string()
                .parse::<ModId>()
                .expect("canonical form parses"),
            small
        );
    }

    #[test]
    fn rejects_wrong_length_and_non_hex_text() {
        assert_eq!(
            "5AB301290317994".parse::<ModId>(),
            Err(ModIdErr::Length { found: 15 })
        );
        assert_eq!(
            "5AB301290317994AB".parse::<ModId>(),
            Err(ModIdErr::Length { found: 17 })
        );
        assert_eq!(
            "5AB301290317994G".parse::<ModId>(),
            Err(ModIdErr::Digit { found: 'G' })
        );
        // Sixteen characters that are not ASCII hex digits are a digit
        // error, not a length error.
        assert_eq!(
            "5AB30129031799ää".parse::<ModId>(),
            Err(ModIdErr::Digit { found: 'ä' })
        );
    }

    #[test]
    fn serde_round_trips_the_canonical_string() {
        let id = ModId::new(0x5AB3_0129_0317_994A);
        let rendered = serde_json::to_string(&id).expect("an ID serializes");
        assert_eq!(rendered, "\"5AB301290317994A\"");
        let decoded: ModId = serde_json::from_str(&rendered).expect("the canonical form decodes");
        assert_eq!(decoded, id);

        assert!(
            serde_json::from_str::<ModId>("\"nope\"").is_err(),
            "deserialization funnels through the same validation"
        );
    }
}
