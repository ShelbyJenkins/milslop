use std::{
    io::{self, Write as _},
    process::ExitCode,
};

use clap::Parser;
use duct_ops_enfusion::cli::Cli;
use enfusion_logistics::LaunchOrigin;

#[cfg(windows)]
#[path = "platform/windows.rs"]
mod platform;

fn main() -> ExitCode {
    let cli = Cli::parse();
    let run = || {
        #[cfg(windows)]
        if matches!(
            cli.game_action(),
            Some(
                duct_ops_enfusion::cli::GameAction::Start(..)
                    | duct_ops_enfusion::cli::GameAction::Retail(..)
            )
        ) {
            platform::keep_cli_streams_private()?;
        }
        cli.run(LaunchOrigin::Cli, |report| {
            writeln!(io::stdout().lock(), "{report}")?;
            Ok(if Cli::failed(&report) {
                ExitCode::FAILURE
            } else {
                ExitCode::SUCCESS
            })
        })
    };
    run().unwrap_or_else(|cause: io::Error| {
        let _ = writeln!(io::stderr().lock(), "{cause}");
        ExitCode::FAILURE
    })
}
