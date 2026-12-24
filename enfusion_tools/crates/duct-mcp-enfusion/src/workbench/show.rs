use super::*;
use crate::{Host, platform::EndpointName};
use enfusion_logistics::{Acquire, EngineRole, ModId, ProjectRef, launch::WorkbenchOptions};
use serde::{Deserialize, Serialize};
use std::io::{self, BufRead, BufReader};
use tokio::io::{AsyncReadExt, AsyncWriteExt};

#[derive(Serialize, Deserialize)]
struct ShowRequest {
    project: PathBuf,
    session: String,
    options: WorkbenchStart,
}

#[derive(Serialize, Deserialize)]
struct ShownWorkbench {
    guid: ModId,
    pid: NonZeroU32,
    addon_versions: std::collections::BTreeMap<ModId, enfusion_logistics::AddonVersion>,
}

impl Host {
    pub fn show_worker(name: EndpointName) -> io::Result<()> {
        let pipe = name.worker_pipe()?;
        let mut line = String::new();
        BufReader::new(&pipe).read_line(&mut line)?;
        let request = serde_json::from_str(&line)?;
        let result = ShownWorkbench::launch(request).map_err(WorkbenchErr::report);
        serde_json::to_writer(&pipe, &result)?;
        Ok(())
    }
}

impl ShownWorkbench {
    fn launch(request: ShowRequest) -> Result<Self, WorkbenchErr> {
        WorkbenchLaunch::check_project(&request.project, None)?;
        let plan = AddonStore::discover_for_project(&request.project)
            .map_err(WorkbenchErr::start)?
            .prepare(
                EngineRole::Workbench,
                ProjectRef::Gproj(request.project),
                request.options.addons.clone(),
            )
            .map_err(WorkbenchErr::start)?;
        let _locks = duct_ops_enfusion::state::WorkbenchUse::Editor
            .lock(&plan)
            .map_err(WorkbenchErr::start)?;
        let options = WorkbenchOptions {
            failure: Default::default(),
            scripting: Default::default(),
            ..Default::default()
        };
        let project =
            process::ProjectSession::new(&plan, &request.session, &request.options, options)?;
        let (_, mut run) = project.session.run_held()?;
        let pid = run.pid();
        if let Err(error) = EndpointName::maximize(pid) {
            return Err(match run.stop_force() {
                Ok(_) => WorkbenchErr::start(error),
                Err(cleanup) => WorkbenchErr::cleanup(error, cleanup),
            });
        }
        drop(run);
        Ok(Self {
            guid: plan.target().id,
            pid,
            addon_versions: plan.addon_versions(),
        })
    }
}

impl WorkbenchErr {
    pub fn controlled(
        session: &SessionId,
        client: Option<&str>,
        liveness: ControllerLiveness,
    ) -> Self {
        let holder = Workbenches::holder(session, client);
        let reason = match liveness {
            ControllerLiveness::Live => format!("Only {holder} may change this Workbench"),
            ControllerLiveness::Orphaned => format!(
                "{holder} has left. Call the workbench open operation to take over this Workbench"
            ),
        };
        Self::refused("workbench-controlled", reason)
    }
}

/// The one handoff in progress. Dropping it, even in a panic, lets waiting calls go on.
struct Showing(Workbenches);

impl Drop for Showing {
    fn drop(&mut self) {
        self.0.showing.send_replace(None);
        self.0.verdict.send_replace(());
    }
}

impl Workbenches {
    pub async fn show(
        &self,
        session: &SessionId,
        path: PathBuf,
        options: WorkbenchStart,
        desktop: &str,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let start = Instant::now();
        let path = path.canonicalize().map_err(WorkbenchErr::start)?;
        let mut verdict = self.verdict.subscribe();
        let target = loop {
            let preparing = self.preparing.lock().await;
            self.observe(&path).await?;
            let target = self.fleet.target(&path);
            if let Some(holder) = target.as_ref().map(|t| &t.controller)
                && holder.session != *session
            {
                return Err(WorkbenchErr::controlled(
                    &holder.session,
                    holder.client_info.as_deref(),
                    holder.liveness,
                ));
            }
            let pending = self
                .fleet
                .reservations()
                .into_iter()
                .find(|r| r.target == path);
            if let Some(pending) = &pending {
                if let Some(reason) = &pending.quarantine {
                    return Err(WorkbenchErr::refused("launch-cleanup-unverified", reason));
                }
                if pending.owner != *session {
                    let owner = self
                        .fleet
                        .live_sessions()
                        .into_iter()
                        .find(|s| s.id == pending.owner);
                    return Err(WorkbenchErr::controlled(
                        &pending.owner,
                        owner.as_ref().and_then(|s| s.client_info.as_deref()),
                        if owner.is_some() {
                            ControllerLiveness::Live
                        } else {
                            ControllerLiveness::Orphaned
                        },
                    ));
                }
            }
            if pending.is_none() && self.showing.borrow().is_none() {
                // All shows use the same default profile. Only this project excludes a private open.
                self.showing.send_replace(Some(path.clone()));
                break target;
            }
            drop(preparing);
            verdict
                .changed()
                .await
                .expect("the host owns the verdict sender");
        };
        let showing = Showing(self.clone());
        let session = session.clone();
        let desktop = desktop.to_owned();
        tokio::spawn(async move {
            showing
                .0
                .show_on_desktop(&session, path, target, options, &desktop, start)
                .await
        })
        .await
        .map_err(WorkbenchErr::start)?
    }

    async fn show_on_desktop(
        &self,
        session: &SessionId,
        path: PathBuf,
        target: Option<TargetSnapshot<PathBuf, Connection>>,
        mut options: WorkbenchStart,
        desktop: &str,
        start: Instant,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let mut closed = None;
        let owned = target.as_ref().map(|t| t.process.pid);
        let project = path.clone();
        task::spawn_blocking(move || WorkbenchLaunch::check_project(&project, owned))
            .await
            .map_err(WorkbenchErr::start)??;
        if let Some(target) = target {
            if options.addons == Acquire::Refuse {
                let revisions = target.process.identity.plan.addon_versions();
                if !revisions.is_empty() {
                    options.addons = Acquire::Exact(revisions);
                }
            }
            let pid = target.process.pid;
            let close = target
                .process
                .identity
                .parse(pid, &path, vec!["close".into()])
                .expect("show uses the CLI close command");
            let result = self
                .run_admitted(session, ControllerLiveness::Live, &target, "close", close)
                .await?;
            if result.is_error == Some(true) || self.fleet.target(&path).is_some() {
                return Ok(result);
            }
            closed = result.structured_content;
        }
        let project = EnginePath::plain(&path);
        let request = ShowRequest {
            project: path,
            session: session.to_string(),
            options,
        };
        let mut pipe = EndpointName::show_worker(desktop)
            .await
            .map_err(WorkbenchErr::start)?;
        let mut frame = serde_json::to_vec(&request).map_err(WorkbenchErr::start)?;
        frame.push(b'\n');
        pipe.write_all(&frame).await.map_err(WorkbenchErr::start)?;
        frame.clear();
        pipe.read_to_end(&mut frame)
            .await
            .map_err(WorkbenchErr::start)?;
        let result: Result<ShownWorkbench, CallToolResult> =
            serde_json::from_slice(&frame).map_err(WorkbenchErr::start)?;
        let shown = match result {
            Ok(shown) => shown,
            Err(refusal) => return Ok(refusal),
        };
        info!(gproj = %project, pid = shown.pid.get(), %session, "workbench shown");
        let mut result = json!({"state":"shown", "project":{"gproj":project, "guid":shown.guid}, "pid":shown.pid, "addon_versions":shown.addon_versions, "waited_ms":start.elapsed().as_millis()});
        if let Some(closed) = closed {
            result["closed"] = closed;
        }
        Ok(CallToolResult::structured(result))
    }
}
