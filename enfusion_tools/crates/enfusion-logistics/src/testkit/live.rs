//! enfusion-logistics - Live-suite harness
//! =======================================
//!
//! The machinery every gated live suite needs before its first spawn:
//! the gate, the one-boot-at-a-time lock, and scratch profile naming.
//! Hosted here because each piece restates a guarantee this crate owns
//! — how a real engine process is put on this machine and cleaned up
//! after — and because the lessons these helpers encode did not survive
//! being copied between suites: the fixture tree was duplicated with
//! its files intact but lost the scratch-copy rule on the way (see
//! [`crate::testkit::fixtures`]).
//!
//! Behind the `testkit` feature together with [`crate::testkit::fixtures`], so
//! ordinary builds never carry it. Consumers enable the feature from
//! `[dev-dependencies]`.
//!
//! These are primitives, not policy: whether a suite skips or fails
//! when the gate is off, and what it asserts once running, stays the
//! suite's own decision.

use std::{
    path::PathBuf,
    sync::{Mutex, MutexGuard},
};

/// Environment variable gating every engine-launching live suite in the
/// repository.
///
/// Test infrastructure read by the suites themselves, not user
/// configuration: nothing in the library proper reads it.
pub const LIVE_GATE_VAR: &str = "DUCT_TALE_RUN_LIVE_WORKBENCH";

/// Whether the operator armed the live gate ([`LIVE_GATE_VAR`] set to
/// `1`).
#[must_use]
pub fn live_enabled() -> bool {
    std::env::var(LIVE_GATE_VAR).is_ok_and(|value| value == "1")
}

/// One live boot at a time within this test binary, whatever the
/// harness's thread count.
///
/// A poisoned lock is taken over rather than propagated: the previous
/// holder's test already failed loudly, and refusing to run the rest of
/// the suite would only hide its remaining verdicts.
///
/// This is an in-process lock. Each test binary links its own copy of
/// the static, so two suites running concurrently serialize nothing
/// between them. That protection is deliberately left to running one
/// suite at a time with `--test-threads=1` and to the launcher's
/// `ProfileOccupied`/`PortOccupied` preflights, which refuse a second
/// boot loudly instead of letting it corrupt the first — a cross-process
/// lock would add machinery to prevent a misuse the preflights already
/// turn into a clear failure.
pub fn live_serial() -> MutexGuard<'static, ()> {
    static LIVE_LOCK: Mutex<()> = Mutex::new(());
    LIVE_LOCK
        .lock()
        .unwrap_or_else(std::sync::PoisonError::into_inner)
}

/// A short-lived scratch profile directory under the temp root, named
/// `dt-{tag}-{pid}`.
///
/// Deliberately short: the engine dies instantly at init with
/// `0xc0000005` when its profile path is too deep, so the name spends
/// its length budget on nothing but a tag and the process id. The tag
/// is asserted short and filesystem-plain for the same reason — a long
/// tag rebuilds the crash this function exists to prevent, far from its
/// cause.
///
/// The caller owns the directory's lifecycle; nothing is created here.
#[must_use]
pub fn scratch_profile(tag: &str) -> PathBuf {
    assert!(
        !tag.is_empty()
            && tag.len() <= 12
            && tag.chars().all(|c| c.is_ascii_alphanumeric() || c == '-'),
        "scratch profile tags stay short and filesystem-plain (got {tag:?}): \
         deep or strange profile paths crash the engine at init"
    );
    std::env::temp_dir().join(format!("dt-{tag}-{}", std::process::id()))
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "testkit path-shape tests use fail-fast file-name extraction as an assertion oracle"
)]
mod tests {
    use super::scratch_profile;

    /// The path shape is what live suites lean on (short, under the
    /// temp root, pid-disambiguated); the tag assertion is the oracle
    /// for everything else, so one consolidated rejection table suffices.
    #[test]
    fn scratch_profiles_are_short_named_and_reject_every_invalid_tag_shape() {
        let profile = scratch_profile("menu");
        assert!(profile.starts_with(std::env::temp_dir()));
        let name = profile
            .file_name()
            .expect("a scratch profile has a file name")
            .to_string_lossy()
            .into_owned();
        assert_eq!(name, format!("dt-menu-{}", std::process::id()));

        let longest = scratch_profile("abcdefghijkl");
        let longest_name = format!("dt-abcdefghijkl-{}", std::process::id());
        assert_eq!(
            longest.file_name().and_then(|name| name.to_str()),
            Some(longest_name.as_str())
        );

        for invalid in [
            "",
            "far-too-long-a-tag",
            "has space",
            "has/slash",
            "nonascii-\u{e9}",
        ] {
            let rejected = std::panic::catch_unwind(|| scratch_profile(invalid));
            assert!(
                rejected.is_err(),
                "an invalid tag is refused, not normalized: {invalid:?}"
            );
        }
    }
}
