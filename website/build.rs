use std::{collections::HashSet, env, fs, net::SocketAddrV4, path::PathBuf};

use url::Url;

fn valid_host(name: &str) -> bool {
    name.len() <= 253
        && name.split('.').all(|label| {
            (1..=63).contains(&label.len())
                && !label.starts_with('-')
                && !label.ends_with('-')
                && label
                    .bytes()
                    .all(|byte| byte.is_ascii_alphanumeric() || byte == b'-')
        })
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    println!("cargo:rerun-if-changed=hosts.json");
    let roster: Vec<serde_json::Value> = serde_json::from_slice(&fs::read("hosts.json")?)?;
    let mut endpoints = HashSet::new();
    let mut addresses = HashSet::new();
    let mut lobbies = HashSet::new();
    let mut hosts = Vec::new();
    for row in roster {
        let raw = row["statusUrl"].as_str().ok_or("Missing statusUrl")?;
        let url = Url::parse(raw)?;
        if url.scheme() != "https"
            || !url.host_str().is_some_and(valid_host)
            || url.port() == Some(0)
            || !url.username().is_empty()
            || url.password().is_some()
            || url.path() != "/servers.json"
            || url.query().is_some()
            || url.fragment().is_some()
            || !endpoints.insert(url.clone())
        {
            return Err(format!("Invalid or duplicate statusUrl: {raw}").into());
        }
        let address = row["address"].as_str().ok_or("Missing game address")?;
        let game: SocketAddrV4 = address.parse()?;
        if game.port() == 0 || address != game.to_string() || !addresses.insert(game) {
            return Err(format!("Invalid or duplicate game IPv4 and port: {address}").into());
        }
        let lobby_id = match row.get("lobbyId") {
            None => None,
            Some(value) => {
                let id = value
                    .as_str()
                    .ok_or("Expected a lobbyId string")?
                    .to_ascii_lowercase();
                if id.len() != 36
                    || !id.bytes().enumerate().all(|(i, b)| match i {
                        8 | 13 | 18 | 23 => b == b'-',
                        _ => b.is_ascii_hexdigit(),
                    })
                    || id == "00000000-0000-0000-0000-000000000000"
                    || !lobbies.insert(id.clone())
                {
                    return Err(format!("Invalid or duplicate lobbyId for {address}").into());
                }
                Some(id)
            }
        };
        hosts.push((url.to_string(), address.to_owned(), lobby_id));
    }
    let output = PathBuf::from(env::var_os("OUT_DIR").ok_or("Missing Cargo output directory")?);
    fs::write(output.join("hosts.rs"), format!("&{hosts:?}"))?;
    Ok(())
}
