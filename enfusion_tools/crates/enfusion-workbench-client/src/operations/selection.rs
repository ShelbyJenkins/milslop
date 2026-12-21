//! World Editor selection in the order reported by the editor.

use std::num::NonZeroI64;

use serde::Serialize;

use super::EntityPage;
use crate::{
    CallErr, ChangeErr, NotDone, Outcome, WorkbenchInspection,
    workbench::{Change, Evidence, Facts, NoPrompt, Planned, Read, Requires},
};

#[derive(Debug, Serialize)]
#[serde(tag = "state", content = "selection", rename_all = "snake_case")]
pub enum SelectionChanged {
    Already(EntityPage),
    Selected(EntityPage),
}

#[derive(Clone, Copy, Serialize)]
struct SelectionGet {
    offset: u32,
    limit: usize,
}

impl SelectionGet {
    // A replacement fits in one independent read of the complete selection.
    const FULL_PAGE: Self = Self {
        offset: 0,
        limit: 200,
    };
}

impl Read for SelectionGet {
    const HANDLER: &'static str = "EWC_SelectionGet";
    type Request = Self;
    type Reply = EntityPage;

    fn request(&self) -> Self {
        *self
    }
}

struct SelectionSet<'a>(&'a [String]);

impl SelectionSet<'_> {
    fn matches(&self, page: &EntityPage) -> bool {
        !page.has_more && page.entities.iter().map(|entity| &entity.id).eq(self.0)
    }
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct SelectionRequest<'a> {
    expected_runtime_generation: NonZeroI64,
    expected_world_path: String,
    ids: &'a [String],
}

impl<'a> Change for SelectionSet<'a> {
    const HANDLER: &'static str = "EWC_SelectionSet";
    const REQUIRES: Requires = Requires::WorldEdit;
    type Prompts = NoPrompt;
    type Request = SelectionRequest<'a>;
    type Reply = serde::de::IgnoredAny;
    type Plan = ();
    type Done = SelectionChanged;
    type Err = ChangeErr;

    async fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> Result<Planned<(), SelectionChanged>, ChangeErr> {
        let maximum = SelectionGet::FULL_PAGE.limit;
        if self.0.len() > maximum {
            return Ok(Planned::NotDone(NotDone::Refused {
                code: "invalid-request".into(),
                message: format!("A selection-set call accepts 0 to {maximum} entity ids"),
            }));
        }
        Ok(match evidence.read(&SelectionGet::FULL_PAGE).await? {
            Outcome::NotDone(ended) => Planned::NotDone(ended),
            Outcome::Done(before) if self.matches(&before) => {
                Planned::Already(SelectionChanged::Already(before))
            }
            Outcome::Done(_) => Planned::Send(()),
        })
    }

    fn request(&self, (): &(), facts: &Facts) -> Self::Request {
        SelectionRequest {
            expected_runtime_generation: facts.generation(),
            expected_world_path: facts.world_path().to_owned(),
            ids: self.0,
        }
    }

    async fn verify(
        &self,
        (): &(),
        evidence: &Evidence<'_>,
        _: Option<&Self::Reply>,
    ) -> Result<SelectionChanged, String> {
        match evidence
            .read(&SelectionGet::FULL_PAGE)
            .await
            .map_err(|error| error.to_string())?
        {
            Outcome::Done(after) if self.matches(&after) => Ok(SelectionChanged::Selected(after)),
            Outcome::Done(_) => {
                Err("World Editor did not select the requested ids in order".into())
            }
            Outcome::NotDone(
                NotDone::Refused { message, .. } | NotDone::Unresolved { reason: message },
            ) => Err(message),
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn selection_get(
        &self,
        offset: u32,
        limit: usize,
    ) -> Result<Outcome<EntityPage>, CallErr> {
        let maximum = SelectionGet::FULL_PAGE.limit;
        if i32::try_from(offset).is_err() || !(1..=maximum).contains(&limit) {
            return Ok(Outcome::NotDone(NotDone::Refused {
                code: "invalid-request".into(),
                message: format!(
                    "Selection offset must be in [0, {}] and limit in [1, {maximum}]",
                    i32::MAX
                ),
            }));
        }
        self.read(&SelectionGet { offset, limit }).await
    }

    pub async fn selection_set(
        &self,
        ids: &[String],
    ) -> Result<Outcome<SelectionChanged>, ChangeErr> {
        self.change(&SelectionSet(ids)).await
    }
}
