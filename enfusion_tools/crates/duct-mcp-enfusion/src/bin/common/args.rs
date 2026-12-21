use std::{env, io};

use duct_mcp_enfusion::EndpointName;

pub fn endpoint() -> io::Result<EndpointName> {
    let mut args = env::args_os().skip(1);
    match (args.next(), args.next(), args.next()) {
        (None, None, None) => EndpointName::for_user(),
        (Some(flag), Some(name), None) if flag == "--pipe" => EndpointName::custom(name),
        _ => Err(io::Error::new(
            io::ErrorKind::InvalidInput,
            "expected [--pipe NAME]",
        )),
    }
}
