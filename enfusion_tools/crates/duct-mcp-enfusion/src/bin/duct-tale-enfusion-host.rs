#![cfg_attr(windows, windows_subsystem = "windows")]

#[cfg(windows)]
#[path = "common/args.rs"]
mod args;

#[cfg(windows)]
fn main() -> std::io::Result<()> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if args.as_slice() == ["--workbench-command"] {
        use clap::Parser;
        use enfusion_workbench_client::cli::Cli;
        use std::io::{self, Write};

        let argv: Vec<String> = serde_json::from_reader(io::stdin().lock())?;
        let output = Cli::try_parse_from(argv).map_err(io::Error::other)?.run();
        let mut stdout = io::stdout().lock();
        match output.stdout {
            Some(report) => stdout.write_all(report.as_bytes())?,
            None => serde_json::to_writer(
                &mut stdout,
                &serde_json::json!({
                    "state":"refused", "code":"workbench-command-failed", "message":output.stderr
                }),
            )?,
        }
        stdout.flush()?;
        std::process::exit(i32::from(!output.success));
    }
    if let [flag, name] = args.as_slice() {
        let endpoint = || duct_mcp_enfusion::EndpointName::custom(name.clone());
        match flag.to_str() {
            Some("--show-worker") => return duct_mcp_enfusion::Host::show_worker(endpoint()?),
            Some("--game-station") => return endpoint()?.game_station(),
            Some("--game-worker") => return duct_mcp_enfusion::Host::game_worker(endpoint()?),
            _ => {}
        }
    }
    tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()?
        .block_on(duct_mcp_enfusion::Host::run(args::endpoint()?))
}

#[cfg(not(windows))]
fn main() -> std::io::Result<()> {
    Err(std::io::ErrorKind::Unsupported.into())
}
