#[cfg(windows)]
#[path = "common/args.rs"]
mod args;

#[cfg(windows)]
fn main() -> std::io::Result<()> {
    duct_mcp_enfusion::Proxy::run(
        args::endpoint()?,
        std::io::stdin().lock(),
        std::io::stdout(),
    )
}

#[cfg(not(windows))]
fn main() -> std::io::Result<()> {
    Err(std::io::ErrorKind::Unsupported.into())
}
