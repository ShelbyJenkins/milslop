use std::{
    io::{self, Write},
    process::ExitCode,
};

use clap::Parser;
use enfusion_workbench_client::cli::Cli;

fn main() -> ExitCode {
    let output = Cli::parse().run();
    let written = output.stdout.map_or(Ok(()), |line| {
        let mut stdout = io::stdout().lock();
        stdout
            .write_all(line.as_bytes())
            .and_then(|()| stdout.flush())
    });
    let mut stderr = io::stderr().lock();
    let _ = stderr.write_all(output.stderr.as_bytes());
    if let Err(error) = written {
        let _ = writeln!(
            stderr,
            "enfusion-workbench: could not write result JSON: {error}"
        );
        return ExitCode::FAILURE;
    }
    if output.success {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}
