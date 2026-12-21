use std::{fs, io, time::Duration};

use duct_fleet::SessionId;
use tokio::{sync::watch, task::JoinSet, time::Instant};
use tracing::info;
use tracing_appender::{
    non_blocking::{NonBlockingBuilder, WorkerGuard},
    rolling::{RollingFileAppender, Rotation},
};
use tracing_subscriber::{filter::Targets, layer::SubscriberExt};

use crate::{
    games::Games,
    platform::{EndpointName, Listener, Startup},
    tools::Tools,
    workbench::Workbenches,
};

pub struct Host;

impl Host {
    pub async fn run(name: EndpointName) -> io::Result<()> {
        if !name.on_serving_desktop()? {
            return Ok(());
        }
        let Some(listener) = Listener::bind(&name)? else {
            return Ok(());
        };
        let _writer = Self::start_log(&name)?;
        info!("host started");
        let result = Self::serve(listener, &name).await;
        info!("host exited");
        result
    }

    fn start_log(name: &EndpointName) -> io::Result<WorkerGuard> {
        let directory = duct_ops_enfusion::state::directory()
            .map_err(io::Error::other)?
            .join("logs");
        fs::create_dir_all(&directory)?;
        let prefix = match name.custom_name() {
            Some(name) => format!("pipe-{name}"),
            None => "host".to_owned(),
        };
        let appender = RollingFileAppender::builder()
            .rotation(Rotation::DAILY)
            .filename_prefix(prefix)
            .filename_suffix("log")
            .max_log_files(7)
            .build(directory)
            .map_err(io::Error::other)?;
        let (writer, guard) = NonBlockingBuilder::default().lossy(false).finish(appender);
        let subscriber = tracing_subscriber::fmt()
            .json()
            .with_target(false)
            .with_writer(writer)
            .finish()
            .with(Targets::new().with_target(env!("CARGO_CRATE_NAME"), tracing::Level::INFO));
        tracing::subscriber::set_global_default(subscriber).map_err(io::Error::other)?;
        Ok(guard)
    }

    async fn serve(mut listener: Listener, name: &EndpointName) -> io::Result<()> {
        // Another proxy can connect and leave while the starter is still returning from WMI.
        let mut startup = Startup::ended(name)?;
        let mut starting = true;
        let mut sessions = JoinSet::new();
        let workbenches = Workbenches::default();
        let games = Games::default();
        let mut next_session = 0u64;
        let mut exits = tokio::time::interval(Duration::from_millis(500));
        while starting
            || !sessions.is_empty()
            || workbenches.occupied()
            || !games.activity.is_closed()
        {
            tokio::select! {
                biased;
                connection = listener.accept() => {
                    let connection = connection?;
                    next_session = next_session.checked_add(1).expect("session ID space exhausted");
                    let id = SessionId::new(format!("{}-{next_session}", std::process::id())).expect("numeric session ID");
                    let workbenches = workbenches.clone();
                    let games = games.clone();
                    sessions.spawn(async move {
                        let (closed, departed) = watch::channel(None);
                        let tools = Tools::new(id.clone(), workbenches.clone(), games, departed);
                        if let Ok(session) = rmcp::serve_server(tools, connection).await {
                            let peer = session.peer().peer_info();
                            let client = peer.as_ref().map(|p| p.client_info.name.as_str());
                            let version = peer.as_ref().map(|p| p.client_info.version.as_str());
                            let agent = session.service().reported_agent().map(str::to_owned);
                            info!(session = %id, client, version, agent, "session opened");
                            let _ = session.waiting().await;
                            info!(session = %id, client, version, "session closed");
                        }
                        closed.send_replace(Some(Instant::now()));
                        workbenches.session_closed(&id);
                    });
                }
                _ = &mut startup, if starting => starting = false,
                _ = sessions.join_next(), if !sessions.is_empty() => {}
                () = games.activity.closed(), if !games.activity.is_closed() => {}
                // Ungated: select! reads a precondition only on entry, before a session starts anything.
                _ = exits.tick() => {
                    workbenches.reap().await;
                    games.reap();
                }
            }
        }
        Ok(())
    }
}
