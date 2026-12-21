use super::*;
use duct_fleet::{ControllerTakeover, ControllerTransitionAdmission};
use std::{collections::HashMap, sync::Mutex as StdMutex};

use crate::ORPHAN_GRACE;

enum OrphanClose {
    Starting,
    Waiting(Instant),
    Attempted,
}

#[derive(Default)]
struct Departed {
    takeover: Arc<Mutex<()>>,
    deadlines: HashMap<ReservationId, OrphanClose>,
}

#[derive(Default)]
pub struct OrphanCloses(StdMutex<HashMap<SessionId, Departed>>);

impl OrphanCloses {
    fn lock(&self) -> std::sync::MutexGuard<'_, HashMap<SessionId, Departed>> {
        self.0.lock().expect("orphan close registry poisoned")
    }

    pub fn forget(&self, id: ReservationId) {
        self.lock().retain(|_, group| {
            group.deadlines.remove(&id);
            !group.deadlines.is_empty()
        });
    }
}

impl Workbenches {
    pub fn session_closed(&self, session: &SessionId) {
        let mut orphans = self.orphans.lock();
        if self.fleet.close_session(session).is_err() {
            return;
        }
        let due = Instant::now() + ORPHAN_GRACE;
        for pending in self
            .fleet
            .reservations()
            .into_iter()
            .filter(|r| r.owner == *session)
        {
            orphans
                .entry(session.clone())
                .or_default()
                .deadlines
                .insert(pending.id, OrphanClose::Starting);
        }
        for target in self.fleet.targets() {
            if target
                .controller
                .as_ref()
                .is_some_and(|c| c.session == *session)
            {
                orphans
                    .entry(session.clone())
                    .or_default()
                    .deadlines
                    .insert(target.process.reservation, OrphanClose::Waiting(due));
            }
        }
        drop(orphans);
        self.verdict.send_replace(());
    }

    pub fn ready(
        &self,
        path: &PathBuf,
    ) -> Result<TargetSnapshot<PathBuf, Connection>, WorkbenchErr> {
        let mut orphans = self.orphans.lock();
        let target = self
            .fleet
            .target(path)
            .ok_or_else(|| WorkbenchErr::absent(path))?;
        let holder = target
            .controller
            .as_ref()
            .expect("a managed launch has a controller");
        if holder.liveness == ControllerLiveness::Orphaned {
            let state = orphans
                .entry(holder.session.clone())
                .or_default()
                .deadlines
                .entry(target.process.reservation)
                .or_insert(OrphanClose::Starting);
            if matches!(state, OrphanClose::Starting) {
                *state = OrphanClose::Waiting(Instant::now() + ORPHAN_GRACE);
            }
        }
        Ok(target)
    }

    pub async fn take_over(
        &self,
        path: &PathBuf,
        id: ReservationId,
        departed: &SessionId,
        session: &SessionId,
        start: Instant,
    ) -> Result<Option<Value>, WorkbenchErr> {
        let mut verdict = self.verdict.subscribe();
        let gate = self
            .orphans
            .lock()
            .get(departed)
            .map(|group| group.takeover.clone());
        let Some(gate) = gate else { return Ok(None) };
        let _claimant = gate.lock().await;
        loop {
            self.observe(path).await?;
            let Some(current) = self.fleet.target(path) else {
                if self
                    .fleet
                    .reservations()
                    .iter()
                    .any(|r| r.id == id && r.owner == *departed && r.quarantine.is_none())
                {
                    verdict
                        .changed()
                        .await
                        .expect("the host owns the verdict sender");
                    continue;
                }
                return Ok(None);
            };
            if current.process.reservation != id
                || !current.controller.as_ref().is_some_and(|c| {
                    c.liveness == ControllerLiveness::Orphaned && c.session == *departed
                })
            {
                return Ok(None);
            }
            let prepared = self
                .fleet
                .prepare_controller_transition(
                    session,
                    path,
                    ControllerTakeover::Refuse,
                    Instant::now() + Duration::from_secs(120),
                )
                .await;
            let transition = match prepared {
                Ok(ControllerTransitionAdmission::Ready(transition)) => transition,
                Ok(ControllerTransitionAdmission::Collision(_))
                | Err(FleetErr::ProcessUnavailable) => return Ok(None),
                Err(FleetErr::Deadline) => continue,
                Err(error) => return Err(error.into()),
            };
            // The call that held the gate may have closed this Workbench.
            self.observe(path).await?;
            let adopted = {
                let mut orphans = self.orphans.lock();
                if !orphans.contains_key(departed) {
                    return Ok(None);
                }
                match transition.commit_orphaned_session(departed) {
                    Ok(others) => {
                        orphans.remove(departed);
                        Some(others)
                    }
                    Err(FleetErr::Busy { .. }) => None,
                    Err(FleetErr::ControllerRequired | FleetErr::ProcessUnavailable) => {
                        return Ok(None);
                    }
                    Err(error) => return Err(error.into()),
                }
            };
            if let Some(mut others) = adopted {
                self.verdict.send_replace(());
                let current = self
                    .fleet
                    .target(path)
                    .ok_or_else(|| WorkbenchErr::absent(path))?;
                info!(gproj = %EnginePath::plain(path), pid = current.process.pid.get(), from_session = %departed, to_session = %session, "workbench takeover");
                others.sort();
                let mut report = Self::opened(&current, session, "taken_over", start);
                report["other_projects"] = json!(
                    others
                        .iter()
                        .map(|key| EnginePath::plain(key))
                        .collect::<Vec<_>>()
                );
                return Ok(Some(report));
            }
            verdict
                .changed()
                .await
                .expect("the host owns the verdict sender");
        }
    }

    pub fn close_if_due(&self, path: &PathBuf) {
        let mut orphans = self.orphans.lock();
        let Some(target) = self.fleet.target(path) else {
            return;
        };
        let holder = &target
            .controller
            .as_ref()
            .expect("a managed launch has a controller")
            .session;
        let Some(group) = orphans.get_mut(holder) else {
            return;
        };
        let id = target.process.reservation;
        let Some(state) = group.deadlines.get_mut(&id) else {
            return;
        };
        if !matches!(state, OrphanClose::Waiting(due) if *due <= Instant::now())
            || group.takeover.try_lock().is_err()
        {
            return;
        }
        *state = OrphanClose::Attempted;
        let holder = holder.clone();
        drop(orphans);
        let manager = self.clone();
        tokio::spawn(async move {
            let path = target.key.clone();
            let pid = target.process.pid;
            let close = target
                .process
                .identity
                .parse(pid, &path, vec!["close".into()])
                .expect("the host closes through the CLI close command");
            let result = manager
                .run_admitted(
                    &holder,
                    ControllerLiveness::Orphaned,
                    &target,
                    "close",
                    close,
                )
                .await;
            // A close that admission refused never reached Workbench, so it is still due.
            if let Err(WorkbenchErr::Refused {
                code: "workbench-admission-failed",
                ..
            }) = &result
                && let Some(state) = manager
                    .orphans
                    .lock()
                    .get_mut(&holder)
                    .and_then(|group| group.deadlines.get_mut(&id))
            {
                *state = OrphanClose::Waiting(Instant::now());
            }
            let report = result.unwrap_or_else(WorkbenchErr::report);
            info!(gproj = %EnginePath::plain(&path), pid = pid.get(), result = %report.structured_content.expect("a Workbench command returns a JSON object"), "workbench host close");
        });
    }
}
