use std::{
    collections::HashSet,
    env,
    io::{self, BufRead, Write},
    thread,
    time::Duration,
};

use serde_json::{Value, json};
use tokio::{
    io::{AsyncBufReadExt, AsyncWriteExt, BufReader, Lines, ReadHalf, WriteHalf},
    runtime::Builder,
    sync::mpsc,
    time,
};

use crate::{
    platform::{ClientStream, EndpointName, Startup},
    tools::Tools,
};

pub struct Proxy<W> {
    name: EndpointName,
    desktop: String,
    agent: Option<String>,
    output: W,
    opening: Option<Opening>,
    session: Option<Session>,
    pending: HashSet<Value>,
}

struct Opening {
    id: Value,
    initialize: String,
    initialized: Option<String>,
}

struct Session {
    lines: Lines<BufReader<ReadHalf<ClientStream>>>,
    writer: WriteHalf<ClientStream>,
    startup: Option<Startup>,
}

impl<W: Write + Send + 'static> Proxy<W> {
    /// Where agent clients name their own session, most specific first. The
    /// Claude desktop app's ID is the one its sessions look each other up by.
    const AGENT_VARIABLES: [&str; 2] = ["CLAUDE_CODE_HOST_SESSION_ID", "CLAUDE_CODE_SESSION_ID"];

    pub fn run(name: EndpointName, input: impl BufRead, output: W) -> io::Result<()> {
        let mut proxy = Self {
            name,
            desktop: EndpointName::current_desktop()?,
            agent: Self::AGENT_VARIABLES.iter().find_map(|variable| {
                let value = env::var(variable).ok()?;
                Tools::agent(&value).map(str::to_owned)
            }),
            output,
            opening: None,
            session: None,
            pending: HashSet::new(),
        };
        let rt = Builder::new_current_thread().enable_all().build()?;
        let (tx, rx) = mpsc::unbounded_channel();
        // Stdin owns the process lifetime, including while the relay is starting WMI or writing stdout.
        thread::spawn(move || rt.block_on(proxy.relay(rx)));
        for line in input.lines() {
            if tx.send(line?).is_err() {
                break;
            }
        }
        Ok(())
    }

    async fn relay(&mut self, mut agent: mpsc::UnboundedReceiver<String>) {
        let mut startup_error = self.connect().await.err().filter(|_| !agent.is_empty());
        loop {
            let line = if let Some(session) = &mut self.session {
                tokio::select! {
                    biased;
                    reply = session.lines.next_line() => {
                        match reply {
                            Ok(Some(line)) => {
                                session.startup.take();
                                if let Ok(msg) = serde_json::from_str::<Value>(&line)
                                    && msg.get("method").is_none() && let Some(id) = msg.get("id")
                                {
                                    self.pending.remove(id);
                                }
                                let _ = writeln!(self.output, "{line}");
                            }
                            _ => { self.lost(); let _ = self.connect().await; }
                        }
                        continue;
                    }
                    line = agent.recv() => line,
                }
            } else {
                agent.recv().await
            };
            let Some(line) = line else { return };
            self.forward(line, startup_error.take()).await;
        }
    }

    async fn forward(&mut self, line: String, startup_error: Option<io::Error>) {
        let message = serde_json::from_str::<Value>(&line).unwrap_or(Value::Null);
        let method = message.get("method").and_then(Value::as_str);
        let id = method.and(message.get("id"));
        let initializing = method == Some("initialize") && id.is_some();
        if let (Some("initialize"), Some(id)) = (method, id) {
            let mut initialize = message.clone();
            if let Some(params) = initialize["params"].as_object_mut()
                && let Some(meta) = params
                    .entry("_meta")
                    .or_insert_with(|| json!({}))
                    .as_object_mut()
            {
                meta.insert(EndpointName::DESKTOP_META.into(), json!(self.desktop));
                if let Some(agent) = &self.agent {
                    meta.insert(Tools::AGENT_META.into(), json!(agent));
                }
            }
            self.opening = Some(Opening {
                id: id.clone(),
                initialize: initialize.to_string(),
                initialized: None,
            });
        }
        let initialized = method == Some("notifications/initialized");
        if initialized && let Some(opening) = &mut self.opening {
            opening.initialized = Some(line.clone());
        }
        if let Some(error) = startup_error {
            if let Some(id) = id {
                self.error(id, &error.to_string());
            }
            return;
        }
        let mut frame = line.into_bytes();
        frame.push(b'\n');
        for _ in 0..2 {
            if self.session.is_none() || initializing {
                match self.connect().await {
                    Ok(Some(reply)) if initializing => {
                        let _ = writeln!(self.output, "{reply}");
                        return;
                    }
                    Ok(Some(_)) if initialized => return,
                    Ok(_) => {}
                    Err(e) => {
                        if let Some(id) = id {
                            self.error(id, &e.to_string());
                        }
                        return;
                    }
                }
            }
            let session = self.session.as_mut().expect("connect installed a session");
            match session.writer.write(&frame).await {
                Ok(0) | Err(_) => {
                    // No byte of this frame crossed the pipe. Only earlier requests are ambiguous.
                    self.lost();
                    continue;
                }
                Ok(n) => {
                    if let Some(id) = id {
                        self.pending.insert(id.clone());
                    }
                    if session.writer.write_all(&frame[n..]).await.is_err() {
                        self.lost();
                        let _ = self.connect().await;
                    }
                    return;
                }
            }
        }
        if let Some(id) = id {
            self.error(
                id,
                "The host closed the pipe before the request could be sent.",
            );
        }
    }

    async fn connect(&mut self) -> io::Result<Option<String>> {
        let mut connected = self.session.take();
        let (session, reply) = time::timeout(Duration::from_secs(8), async {
            loop {
                let mut session = match connected.take() {
                    Some(session) => session,
                    None => {
                        let (stream, startup) = self.name.connect().await?;
                        let (reader, writer) = tokio::io::split(stream);
                        Session {
                            lines: BufReader::new(reader).lines(),
                            writer,
                            startup,
                        }
                    }
                };
                match session
                    .handshake(self.opening.as_ref(), &mut self.output)
                    .await
                {
                    Err(e)
                        if matches!(
                            e.kind(),
                            io::ErrorKind::BrokenPipe
                                | io::ErrorKind::UnexpectedEof
                                | io::ErrorKind::ConnectionReset
                        ) =>
                    {
                        continue;
                    }
                    result => return result.map(|reply| (session, reply)),
                }
            }
        })
        .await
        .map_err(|_| {
            io::Error::new(
                io::ErrorKind::TimedOut,
                format!(
                    "Host did not answer on {} within 8 seconds",
                    self.name.path()
                ),
            )
        })??;
        self.session = Some(session);
        Ok(reply)
    }

    fn lost(&mut self) {
        self.session = None;
        for id in std::mem::take(&mut self.pending) {
            self.error(
                &id,
                "The host restarted. The outcome of the call is unknown.",
            );
        }
    }

    fn error(&mut self, id: &Value, why: &str) {
        let error = json!({"jsonrpc":"2.0","id":id,"error":{"code":-32000,"message":why}});
        let _ = writeln!(self.output, "{error}");
    }
}

impl Session {
    async fn handshake(
        &mut self,
        opening: Option<&Opening>,
        output: &mut impl Write,
    ) -> io::Result<Option<String>> {
        let Some(opening) = opening else {
            return Ok(None);
        };
        self.writer.write_all(opening.initialize.as_bytes()).await?;
        self.writer.write_all(b"\n").await?;
        while let Some(reply) = self.lines.next_line().await? {
            let msg: Value = serde_json::from_str(&reply)?;
            if msg.get("method").is_none() && msg.get("id") == Some(&opening.id) {
                self.startup.take();
                if let Some(initialized) = &opening.initialized {
                    if let Some(error) = msg.get("error") {
                        return Err(io::Error::other(format!(
                            "Host refused replayed initialize: {error}"
                        )));
                    }
                    self.writer.write_all(initialized.as_bytes()).await?;
                    self.writer.write_all(b"\n").await?;
                }
                return Ok(Some(reply));
            }
            let _ = writeln!(output, "{reply}");
        }
        Err(io::Error::new(
            io::ErrorKind::UnexpectedEof,
            "Host closed during initialize",
        ))
    }
}
