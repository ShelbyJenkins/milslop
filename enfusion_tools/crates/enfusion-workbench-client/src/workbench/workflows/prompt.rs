//! Cancel a prompt that no workflow step is waiting on. Cancel leaves every
//! document and file as it was. A prompt that offers no such Cancel stays
//! open and is reported by its title.

use std::{num::NonZeroU32, time::Duration};

use thiserror::Error;
use tokio::time::{sleep, timeout};

use super::{ParticleSaveAsErr, WorkbenchMutation, is_workbench_prompt};
use crate::{
    CaughtModal, EventCursor, WindowObservationErr, WindowSnapshot, WorkbenchUia,
    primitives::uia::modals::PromptAnswer, workbench::observe_windows_once,
};

const OBSERVATION_BUDGET: Duration = Duration::from_secs(4);
const DISMISSAL_BUDGET: Duration = Duration::from_secs(4);
const DISMISSAL_POLL: Duration = Duration::from_millis(80);

#[derive(Debug, Error)]
#[error("could not cancel the Workbench prompt '{title}': {reason}")]
pub struct PromptCancelErr {
    title: String,
    reason: String,
}

/// Cancel the prompts already open on a Workbench. The NET API can stay
/// blocked until they close, so this runs on host evidence alone.
pub async fn cancel_open_prompts(pid: NonZeroU32, created: u64) -> Result<(), ParticleSaveAsErr> {
    let Ok(windows) = observe_windows_once(pid, OBSERVATION_BUDGET).await else {
        return Ok(());
    };
    if !windows.iter().any(is_workbench_prompt) {
        return Ok(());
    }
    let reserved = WorkbenchMutation::acquire(pid, created)?;
    cancel_reserved_prompts(pid, &reserved).await
}

/// Cancel the open prompts for the caller holding the Workbench's reservation.
pub async fn cancel_reserved_prompts(
    pid: NonZeroU32,
    _reserved: &WorkbenchMutation,
) -> Result<(), ParticleSaveAsErr> {
    let uia = WorkbenchUia::start(pid)?;
    for record in uia.recorded_events()? {
        if let Some(caught) = CaughtModal::from_record(&uia, record)
            && is_workbench_prompt(caught.event().window())
        {
            cancel(&uia, caught).await?;
        }
    }
    Ok(())
}

/// Cancel the prompts recorded on `events` after a step failed with `reason`,
/// and name them in the returned reason.
pub async fn cancel_new_prompts(
    uia: &WorkbenchUia,
    events: &mut EventCursor,
    reason: String,
) -> String {
    let notes = new_prompt_notes(uia, events, &mut Vec::new()).await;
    if notes.is_empty() {
        reason
    } else {
        format!("{reason}. {}", notes.join(". "))
    }
}

/// Cancel the prompts recorded on `events` and describe each one that was
/// cancelled or left open. A prompt one of `answers` describes is answered,
/// leaves no note and uses up that answer.
pub async fn new_prompt_notes(
    uia: &WorkbenchUia,
    events: &mut EventCursor,
    answers: &mut Vec<PromptAnswer>,
) -> Vec<String> {
    timeout(
        Duration::from_mins(2),
        inspect_prompts(uia, events, answers),
    )
    .await
    .unwrap_or_else(|_| vec!["Timed out checking Workbench prompts after dispatch".into()])
}

async fn inspect_prompts(
    uia: &WorkbenchUia,
    events: &mut EventCursor,
    answers: &mut Vec<PromptAnswer>,
) -> Vec<String> {
    // Queue behind a refresh so the journal holds the prompts open right now.
    if let Err(error) = uia.request_window_refresh() {
        return vec![error.to_string()];
    }
    if let Err(error) = uia.run(|_| ()).await {
        return vec![error.to_string()];
    }
    let mut notes = Vec::new();
    loop {
        match events.try_next() {
            Ok(None) => return notes,
            Ok(Some(record)) => {
                let Some(caught) = CaughtModal::from_record(uia, record) else {
                    continue;
                };
                let title = caught.event().window().title().to_owned();
                let mut answered = None;
                for (index, expected) in answers.iter().enumerate() {
                    match caught.answer(expected).await {
                        Ok(true) => answered = Some(Ok(index)),
                        Ok(false) => continue,
                        Err(error) => {
                            answered = Some(Err(format!(
                                "could not answer the Workbench prompt '{title}' with '{}': {error}",
                                expected.button
                            )));
                        }
                    }
                    break;
                }
                match answered {
                    Some(Ok(index)) => {
                        answers.remove(index);
                        continue;
                    }
                    Some(Err(note)) => {
                        notes.push(note);
                        continue;
                    }
                    None => {}
                }
                match cancel(uia, caught).await {
                    Ok(true) => notes.push(format!("Cancelled the Workbench prompt '{title}'")),
                    Ok(false) => {}
                    Err(error) => notes.push(error.to_string()),
                }
            }
            // A stopped or lagged journal fails every later read too.
            Err(error) => {
                notes.push(error.to_string());
                return notes;
            }
        }
    }
}

/// Whether Cancel was invoked. A prompt that already closed reports `false`.
async fn cancel(uia: &WorkbenchUia, caught: CaughtModal) -> Result<bool, PromptCancelErr> {
    let prompt = caught.event().window().clone();
    let fail = |reason: String| PromptCancelErr {
        title: prompt.title().to_owned(),
        reason,
    };
    let invoked = match caught.into_save_modal() {
        Ok(modal) => modal.cancel().await,
        Err(other) => match other.into_modal().into_resource_file_dialog() {
            Ok(picker) => picker.cancel().await,
            Err(other) => match other.into_modal().into_save_set_dialog() {
                Some(dialog) => dialog.cancel().await,
                None => {
                    return match uia.observe_windows().await {
                        Ok(windows) if is_closed(&windows, &prompt) => Ok(false),
                        _ => Err(fail(
                            "its buttons are not known to keep unsaved work, so it was left open"
                                .into(),
                        )),
                    };
                }
            },
        },
    };
    let dismissed = timeout(DISMISSAL_BUDGET, async {
        loop {
            match uia.observe_windows().await {
                Ok(windows) if is_closed(&windows, &prompt) => return Ok(()),
                Ok(_) | Err(WindowObservationErr::Capture { .. }) => sleep(DISMISSAL_POLL).await,
                Err(error) => return Err(error.to_string()),
            }
        }
    })
    .await;
    match (invoked, dismissed) {
        (invoked, Ok(Ok(()))) => Ok(invoked.is_ok()),
        (Err(error), _) => Err(fail(error.to_string())),
        (Ok(()), Ok(Err(reason))) => Err(fail(reason)),
        (Ok(()), Err(_)) => Err(fail("it stayed open after Cancel".into())),
    }
}

/// The prompt is gone and the window it blocked accepts input again.
fn is_closed(windows: &[WindowSnapshot], prompt: &WindowSnapshot) -> bool {
    windows.iter().all(|window| {
        window.handle() != prompt.handle()
            && (prompt.owner() != Some(window.handle()) || window.enabled())
    })
}
