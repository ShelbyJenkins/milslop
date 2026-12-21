//! Release a pending save record once no client is waiting on it and the
//! editor and the files agree on whether the save happened.

use std::{num::NonZeroU32, time::Duration};

use serde::Serialize;
use tokio::time::sleep;

use super::{WorkbenchMutation, prompt::cancel_reserved_prompts};

/// Gap between the two observations that must agree, so a save Workbench is
/// still finishing shows up as a difference.
const SETTLE_INTERVAL: Duration = Duration::from_secs(2);

/// How a pending save turned out.
#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum SettledSave {
    Saved,
    NotSaved,
}

/// What the editor windows and the files show for one pending record.
pub(super) trait SaveEvidence: PartialEq {
    fn has_prompt(&self) -> bool;

    /// The outcome both sides agree on, or what keeps the record pending.
    fn verdict(&self) -> Result<SettledSave, String>;
}

/// The latest evidence, and the outcome with the reservation to hold while
/// the record is removed.
pub(super) struct Judged<E> {
    pub evidence: E,
    pub verdict: Result<(SettledSave, WorkbenchMutation), String>,
}

/// Judge a pending record. A client still running the save holds the
/// reservation, so its record is never judged. Open prompts are cancelled
/// first, as they are before any other command.
pub(super) async fn judge<E: SaveEvidence, X>(
    pid: NonZeroU32,
    created: u64,
    observe: impl AsyncFn() -> Result<E, X>,
) -> Result<Judged<E>, X> {
    let reserved = WorkbenchMutation::acquire(pid, created);
    let mut evidence = observe().await?;
    let pending = |evidence, reason| {
        Ok(Judged {
            evidence,
            verdict: Err(reason),
        })
    };
    let reserved = match reserved {
        Ok(reserved) => reserved,
        Err(busy) => return pending(evidence, busy.to_string()),
    };
    if evidence.has_prompt() {
        let cancelled = cancel_reserved_prompts(pid, &reserved).await;
        evidence = observe().await?;
        if let Err(error) = cancelled {
            return pending(evidence, error.to_string());
        }
    }
    let outcome = match evidence.verdict() {
        Ok(outcome) => outcome,
        Err(reason) => return pending(evidence, reason),
    };
    sleep(SETTLE_INTERVAL).await;
    let again = observe().await?;
    if again != evidence {
        return pending(
            again,
            "the editor or the files changed while they were being checked".into(),
        );
    }
    Ok(Judged {
        evidence,
        verdict: Ok((outcome, reserved)),
    })
}
