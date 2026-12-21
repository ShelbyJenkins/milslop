//! Connect a retained Workbench process to its callable protocol handle.
//!
//! Launch provenance never crosses this boundary. Duct Ops supplies its MCP
//! origin to `enfusion-logistics`; a direct library consumer supplies a custom
//! library role there. This module receives only the retained [`RunningRun`]
//! and the endpoint/readiness contract needed to prove callability.

use std::{
    net::{Ipv4Addr, SocketAddrV4},
    num::{NonZeroI64, NonZeroU16, NonZeroU32},
    path::PathBuf,
    pin::pin,
    time::{Duration, Instant},
};

use enfusion_logistics::{
    EndpointAttribution, ProcessState, StopErr, WorkbenchEndpoints,
    launch::runtime::{RunningRun, host::workbench_endpoint_status},
};
use thiserror::Error;

use super::{inspection::ProjectSelection, *};

/// The highest script tier a connection must prove before it is returned.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum ReadinessTier {
    /// Native status, compiled scripts, and the requested stock project.
    Stock,
    /// The stock tier plus the current managed helper generation.
    ManagedHelper,
}

/// Validated timing for one callability proof.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ReadinessTiming {
    deadline: Duration,
    poll_interval: Duration,
    project_stabilization: Duration,
}

impl ReadinessTiming {
    pub fn new(
        deadline: Duration,
        poll_interval: Duration,
        project_stabilization: Duration,
    ) -> Result<Self, ReadinessTimingErr> {
        if deadline.is_zero() {
            return Err(ReadinessTimingErr::DeadlineZero);
        }
        if poll_interval.is_zero() {
            return Err(ReadinessTimingErr::PollIntervalZero);
        }
        if project_stabilization > deadline {
            return Err(ReadinessTimingErr::ProjectStabilizationExceedsDeadline);
        }
        Ok(Self {
            deadline,
            poll_interval,
            project_stabilization,
        })
    }

    #[must_use]
    pub const fn deadline(self) -> Duration {
        self.deadline
    }

    #[must_use]
    pub const fn poll_interval(self) -> Duration {
        self.poll_interval
    }

    #[must_use]
    pub const fn project_stabilization(self) -> Duration {
        self.project_stabilization
    }
}

#[derive(Clone, Copy, Debug, Error, Eq, PartialEq)]
pub enum ReadinessTimingErr {
    #[error("the Workbench callability deadline must be greater than zero")]
    DeadlineZero,
    #[error("the Workbench callability poll interval must be greater than zero")]
    PollIntervalZero,
    #[error("project stabilization cannot exceed the Workbench callability deadline")]
    ProjectStabilizationExceedsDeadline,
}

#[derive(Clone, Copy, Debug, Error, Eq, PartialEq)]
pub enum ConnectConfigErr {
    #[error("Workbench callability requires an enabled NET API endpoint")]
    NetApiDisabled,
    #[error("Workbench callability requires a non-empty project id")]
    ProjectEmpty,
    #[error("the Workbench project id cannot have surrounding whitespace or control characters")]
    InvalidProject,
    #[error("the Workbench NET API client id cannot be empty")]
    ClientIdEmpty,
    #[error(
        "the Workbench NET API client id cannot have surrounding whitespace or control characters"
    )]
    InvalidClientId,
}

/// Callability configuration for a Workbench whose child handle is retained.
#[derive(Clone, Debug)]
pub struct WorkbenchConnect {
    endpoints: WorkbenchEndpoints,
    net_api: NonZeroU16,
    project: String,
    project_file: PathBuf,
    tier: ReadinessTier,
    timing: ReadinessTiming,
    client_id: Option<String>,
}

impl WorkbenchConnect {
    pub fn new(
        endpoints: WorkbenchEndpoints,
        project: impl Into<String>,
        project_file: impl Into<PathBuf>,
        tier: ReadinessTier,
        timing: ReadinessTiming,
    ) -> Result<Self, ConnectConfigErr> {
        let net_api = endpoints
            .net_api_port()
            .ok_or(ConnectConfigErr::NetApiDisabled)?;
        let project = project.into();
        if project.is_empty() {
            return Err(ConnectConfigErr::ProjectEmpty);
        }
        if project.trim() != project || project.chars().any(char::is_control) {
            return Err(ConnectConfigErr::InvalidProject);
        }
        Ok(Self {
            endpoints,
            net_api,
            project,
            project_file: project_file.into(),
            tier,
            timing,
            client_id: None,
        })
    }

    pub fn with_client_id(
        mut self,
        client_id: impl Into<String>,
    ) -> Result<Self, ConnectConfigErr> {
        let client_id = client_id.into();
        if client_id.is_empty() {
            return Err(ConnectConfigErr::ClientIdEmpty);
        }
        if client_id.trim() != client_id || client_id.chars().any(char::is_control) {
            return Err(ConnectConfigErr::InvalidClientId);
        }
        self.client_id = Some(client_id);
        Ok(self)
    }

    /// Prove endpoint attribution, the exact loaded project and script callability.
    pub async fn connect(
        self,
        running: &mut RunningRun,
    ) -> Result<(Workbench, Readiness), ConnectErr> {
        let clock = ReadinessClock::start(self.timing);
        let identity = WorkbenchIdentity::new(running.pid(), running.launch_id().to_string());
        let client = WbClient::for_retained_run(running, self.net_api, self.client_id);
        let requirement = ReadinessRequirement {
            endpoints: self.endpoints,
            project: ProjectSelection::resolve(&self.project, &self.project_file)
                .map_err(ReadinessErr::ProjectEvidence)?,
            tier: self.tier,
        };
        let readiness = Readiness::wait(running, &client, &requirement, &clock).await?;
        clock.check_process(running)?;
        clock.remaining("final endpoint attribution")?;
        let endpoint = observe_endpoint_identity(&client, &identity);
        clock.check_process(running)?;
        clock.remaining("final endpoint attribution")?;
        endpoint?;
        Ok((
            Workbench {
                inner: ProvenWorkbench::assemble(identity, client),
                camera_restore: Default::default(),
            },
            readiness,
        ))
    }
}

#[derive(Debug, Error)]
pub enum ConnectErr {
    #[error(transparent)]
    EndpointIdentity(#[from] EndpointIdentityErr),
    #[error(transparent)]
    Readiness(#[from] ReadinessErr),
}

#[derive(Debug, Error)]
pub enum ReadinessErr {
    #[error(
        "Workbench process {pid} exited during callability readiness after {waited_secs}s (exit code {code:?})"
    )]
    ExitedEarly {
        pid: NonZeroU32,
        code: Option<i32>,
        waited_secs: u64,
    },
    #[error(
        "Workbench process {pid} could not be inspected during callability readiness after {waited_secs}s: {source}"
    )]
    Uninspectable {
        pid: NonZeroU32,
        #[source]
        source: StopErr,
        waited_secs: u64,
    },
    #[error(
        "requested project '{requested}' was not loaded after {waited_secs}s; loaded projects: {loaded:?}"
    )]
    ProjectNotLoaded {
        requested: String,
        loaded: Vec<String>,
        waited_secs: u64,
    },
    #[error("cannot prove the selected Workbench project: {0}")]
    ProjectEvidence(#[source] InspectErr),
    #[error("Workbench was not callable after {waited_secs}s: {detail}")]
    TimedOut { waited_secs: u64, detail: String },
}

#[derive(Debug, Clone, PartialEq, Eq, serde::Serialize)]
pub enum Readiness {
    Stock {
        waited_secs: u64,
        loaded_projects: Vec<String>,
    },
    ManagedHelper {
        waited_secs: u64,
        loaded_projects: Vec<String>,
        helper_generation: NonZeroI64,
    },
}

impl Readiness {
    async fn wait(
        run: &mut RunningRun,
        client: &WbClient,
        requirement: &ReadinessRequirement,
        clock: &ReadinessClock,
    ) -> Result<Self, ReadinessErr> {
        let pid = run.pid();
        clock.check_process(run)?;
        clock.remaining("launch project attribution")?;
        let locate_path = requirement.project.prove_launch(pid);
        clock.check_process(run)?;
        clock.remaining("launch project attribution")?;
        let locate_path = locate_path.map_err(ReadinessErr::ProjectEvidence)?;
        let mut last_state = "configured endpoints have not been observed yet".to_string();
        let mut project_missing_since: Option<Instant> = None;

        loop {
            clock.check_process(run)?;
            clock.remaining(&last_state)?;

            match clock
                .probe(
                    run,
                    "endpoint observation",
                    endpoints_callable(pid, requirement.endpoints),
                )
                .await?
            {
                Ok(()) => {}
                Err(detail) => {
                    last_state = detail;
                    clock.sleep_for_poll().await;
                    continue;
                }
            }

            let stock = client.stock();
            match clock
                .probe(
                    run,
                    "native IsWorkbenchRunning",
                    client.native().is_workbench_running(),
                )
                .await?
            {
                Ok(status) if !status.is_running => {
                    last_state = "native IsWorkbenchRunning answered IsRunning=false".to_string();
                }
                Ok(status) if !status.scripts_compiled => {
                    last_state =
                        "native IsWorkbenchRunning reports scripts still compiling".to_string();
                }
                Ok(_) => match clock
                    .probe(run, "stock GetLoadedProjects", stock.get_loaded_projects())
                    .await?
                {
                    Ok(response) => {
                        let projects = response.loaded_projects;
                        if !projects
                            .iter()
                            .any(|project| project == requirement.project.id())
                        {
                            let missing_since =
                                project_missing_since.get_or_insert_with(Instant::now);
                            if missing_since.elapsed() >= clock.timing.project_stabilization {
                                return Err(ReadinessErr::ProjectNotLoaded {
                                    requested: requirement.project.id().into(),
                                    loaded: projects,
                                    waited_secs: clock.elapsed_secs(),
                                });
                            }
                            last_state = format!(
                                "scripts compiled, but project '{}' is not in loaded set {projects:?}",
                                requirement.project.id()
                            );
                        } else {
                            project_missing_since = None;
                            match clock
                                .probe(
                                    run,
                                    "stock LocateProject",
                                    stock.locate_project(&locate_path),
                                )
                                .await?
                            {
                                Ok(located) => requirement
                                    .project
                                    .prove_location(&located)
                                    .map_err(ReadinessErr::ProjectEvidence)?,
                                Err(error) => {
                                    last_state = error.to_string();
                                    clock.sleep_for_poll().await;
                                    continue;
                                }
                            }
                            match requirement.tier {
                                ReadinessTier::Stock => {
                                    return Ok(Self::Stock {
                                        waited_secs: clock.elapsed_secs(),
                                        loaded_projects: projects,
                                    });
                                }
                                ReadinessTier::ManagedHelper
                                    if !projects.iter().any(|project| {
                                        project.eq_ignore_ascii_case(ADDON_DIR_NAME)
                                    }) =>
                                {
                                    last_state = format!(
                                        "project loaded, but helper project '{ADDON_DIR_NAME}' is not in loaded set {projects:?}"
                                    );
                                }
                                ReadinessTier::ManagedHelper => {
                                    match clock
                                        .probe(run, "helper EWC_Ping", WbPing::try_ping(client))
                                        .await?
                                    {
                                        Ok(response) => {
                                            return Ok(Self::ManagedHelper {
                                                waited_secs: clock.elapsed_secs(),
                                                loaded_projects: projects,
                                                helper_generation: response.runtime_generation(),
                                            });
                                        }
                                        Err(error) => {
                                            last_state = format!(
                                                "project loaded, but helper ping failed: {error}"
                                            );
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Err(CallErr::Protocol(ProtocolErr::EnvelopeStatus {
                        api_func,
                        status: NetApiStatus::UndefinedApiFunc,
                        ..
                    })) => {
                        project_missing_since = None;
                        last_state = format!("stock API '{api_func}' is not registered yet");
                    }
                    Err(error) => last_state = error.to_string(),
                },
                Err(error) => last_state = error.to_string(),
            }

            clock.sleep_for_poll().await;
        }
    }
}

#[derive(Clone, Debug)]
struct ReadinessRequirement {
    endpoints: WorkbenchEndpoints,
    project: ProjectSelection,
    tier: ReadinessTier,
}

async fn endpoints_callable(pid: NonZeroU32, expected: WorkbenchEndpoints) -> Result<(), String> {
    let statuses = workbench_endpoint_status()
        .map_err(|error| format!("Workbench endpoint evidence is unreadable: {error}"))?;
    let status = statuses
        .iter()
        .find(|status| status.pid == pid)
        .ok_or_else(|| format!("Workbench pid {pid} is absent from endpoint status"))?;
    require_endpoint("NET API", &status.net_api, expected.net_api_port())?;
    require_endpoint("LSP", &status.lsp, expected.lsp_port())?;

    if let Some(port) = expected.lsp_port() {
        let address = SocketAddrV4::new(Ipv4Addr::LOCALHOST, port.get());
        match tokio::time::timeout(
            Duration::from_secs(1),
            tokio::net::TcpStream::connect(address),
        )
        .await
        {
            Ok(Ok(stream)) => drop(stream),
            Ok(Err(error)) => {
                return Err(format!(
                    "LSP port {port} did not accept a connection: {error}"
                ));
            }
            Err(_) => {
                return Err(format!(
                    "LSP port {port} did not accept before the probe deadline"
                ));
            }
        }
    }
    Ok(())
}

fn require_endpoint(
    feature: &'static str,
    observed: &EndpointAttribution,
    expected: Option<NonZeroU16>,
) -> Result<(), String> {
    match (observed, expected) {
        (EndpointAttribution::Serving { port: observed }, Some(expected))
            if *observed == expected =>
        {
            Ok(())
        }
        (EndpointAttribution::Disabled, None) => Ok(()),
        _ => Err(format!(
            "{feature} endpoint evidence is {observed:?}, expected {}",
            expected.map_or_else(
                || "disabled".to_string(),
                |port| format!("serving on {port}")
            )
        )),
    }
}

struct ReadinessClock {
    started: Instant,
    timing: ReadinessTiming,
}

impl ReadinessClock {
    fn start(timing: ReadinessTiming) -> Self {
        Self {
            started: Instant::now(),
            timing,
        }
    }

    fn elapsed_secs(&self) -> u64 {
        self.started.elapsed().as_secs()
    }

    fn remaining_duration(&self) -> Duration {
        self.timing.deadline.saturating_sub(self.started.elapsed())
    }

    fn remaining(&self, detail: &str) -> Result<Duration, ReadinessErr> {
        let remaining = self.remaining_duration();
        if remaining.is_zero() {
            return Err(ReadinessErr::TimedOut {
                waited_secs: self.elapsed_secs(),
                detail: detail.into(),
            });
        }
        Ok(remaining)
    }

    fn check_process(&self, run: &mut RunningRun) -> Result<(), ReadinessErr> {
        match run.state() {
            Ok(ProcessState::Running) => Ok(()),
            Ok(ProcessState::Exited { code }) => Err(ReadinessErr::ExitedEarly {
                pid: run.pid(),
                code,
                waited_secs: self.elapsed_secs(),
            }),
            Err(source) => Err(ReadinessErr::Uninspectable {
                pid: run.pid(),
                source,
                waited_secs: self.elapsed_secs(),
            }),
        }
    }

    async fn probe<T>(
        &self,
        run: &mut RunningRun,
        operation: &str,
        probe: impl Future<Output = T>,
    ) -> Result<T, ReadinessErr> {
        let mut probe = pin!(probe);
        loop {
            self.check_process(run)?;
            let interval = self.remaining(operation)?.min(self.timing.poll_interval);
            // Poll the retained child while this same read-only request is pending.
            if let Ok(result) = tokio::time::timeout(interval, probe.as_mut()).await {
                self.check_process(run)?;
                self.remaining(operation)?;
                return Ok(result);
            }
        }
    }

    async fn sleep_for_poll(&self) {
        let remaining = self.remaining_duration();
        if !remaining.is_zero() {
            tokio::time::sleep(self.timing.poll_interval.min(remaining)).await;
        }
    }
}

/// Why a guarded observation over the NET API did not complete.
#[derive(Debug, Error)]
pub enum WorkbenchObservationErr {
    #[error("the Workbench observation deadline elapsed")]
    Deadline,
    #[error(transparent)]
    EndpointIdentity(#[from] EndpointIdentityErr),
    #[error(transparent)]
    Workbench(#[from] CallErr),
}

impl Workbench {
    /// Read the current World Editor binding within the supplied deadline.
    /// The retained client verifies endpoint identity around the call.
    pub async fn observe_world_binding(
        &self,
        deadline: Instant,
    ) -> Result<WorldBindingResponse, WorkbenchObservationErr> {
        if deadline.saturating_duration_since(Instant::now()).is_zero() {
            return Err(WorkbenchObservationErr::Deadline);
        }
        let binding = tokio::time::timeout_at(
            tokio::time::Instant::from_std(deadline),
            self.inner.client().helper().world_binding(),
        )
        .await
        .map_err(|_| WorkbenchObservationErr::Deadline)?;
        if deadline <= Instant::now() {
            return Err(WorkbenchObservationErr::Deadline);
        }
        binding.map_err(Into::into)
    }
}
