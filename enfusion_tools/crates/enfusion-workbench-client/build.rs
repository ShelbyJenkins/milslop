fn main() -> Result<(), String> {
    if std::env::var_os("CARGO_CFG_WINDOWS").is_none() {
        return Err(format!(
            "{} only supports Windows targets",
            env!("CARGO_PKG_NAME")
        ));
    }

    Ok(())
}
