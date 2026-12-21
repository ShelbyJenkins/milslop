//! enfusion-logistics - Dedicated-server admins
//! ==============================================
//!
//! The `game.admins` list of a server configuration: players the server
//! treats as admins without the admin password, named by Bohemia identity
//! ID or by 64-bit Steam ID, unique, and at most twenty of them — the
//! engine's limit.

use std::ops::RangeInclusive;

use crate::ParamErr;

/// One server admin, held in the canonical spelling the configuration
/// carries.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd, serde::Serialize)]
#[serde(transparent)]
pub struct AdminId(String);

impl AdminId {
    /// 64-bit Steam IDs of individual accounts: universe 1, account type 1,
    /// instance 1, and a nonzero account number.
    const STEAM_INDIVIDUAL: RangeInclusive<u64> = 76_561_197_960_265_729..=76_561_202_255_233_023;

    /// Parse a Bohemia identity ID, which is a UUID and is written back
    /// hyphenated in lowercase, or the 64-bit Steam ID of an individual
    /// account.
    pub fn parse(raw: impl Into<String>) -> Result<Self, ParamErr<String>> {
        let raw = raw.into();
        if let Ok(identity) = uuid::Uuid::try_parse(&raw) {
            return Ok(Self(identity.hyphenated().to_string()));
        }
        if raw.bytes().all(|byte| byte.is_ascii_digit())
            && let Ok(steam) = raw.parse::<u64>()
            && Self::STEAM_INDIVIDUAL.contains(&steam)
        {
            return Ok(Self(steam.to_string()));
        }
        Err(ParamErr::new(
            "admins",
            raw,
            "expected a Bohemia identity ID (a UUID) or the 64-bit Steam ID of an individual account",
        ))
    }

    /// The canonical spelling.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

/// A configuration's admin list: unique entries, at most [`Self::MAX`].
#[derive(Clone, Debug, Default, Eq, PartialEq, serde::Serialize)]
#[serde(transparent)]
pub struct Admins(Vec<AdminId>);

impl Admins {
    /// The most admins the engine accepts.
    pub const MAX: usize = 20;

    /// Collect a list, refusing a repeated admin and more than
    /// [`Self::MAX`] of them.
    pub fn new(admins: impl IntoIterator<Item = AdminId>) -> Result<Self, ParamErr<String>> {
        let mut list: Vec<AdminId> = Vec::new();
        for admin in admins {
            if list.contains(&admin) {
                return Err(ParamErr::new(
                    "admins",
                    admin.0,
                    "the admin is listed twice",
                ));
            }
            list.push(admin);
        }
        if list.len() > Self::MAX {
            return Err(ParamErr::new(
                "admins",
                list.len().to_string(),
                "the engine accepts at most 20 admins",
            ));
        }
        Ok(Self(list))
    }

    /// Whether no admin is listed; the configuration then omits the key.
    #[must_use]
    pub const fn is_empty(&self) -> bool {
        self.0.is_empty()
    }

    /// The admins, in the order given.
    #[must_use]
    pub fn as_slice(&self) -> &[AdminId] {
        &self.0
    }
}
