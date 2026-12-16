use std::net::SocketAddrV4;

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::Icon;
use crate::{REFORGER_STEAM_APP_ID, SERVER_LIST_ID, STEAM_STORE_URL};

const FETCH_SERVERS: &str = r#"
const response = await fetch("/hosts.json", {cache: "no-cache", mode: "same-origin"});
if (!response.ok) return null;
const hosts = await response.json();
return hosts.map(({name, address, lobbyId, password = false}) => {
    const id = lobbyId?.toLowerCase();
    const invite = id && /^[\da-f]{8}(-[\da-f]{4}){3}-[\da-f]{12}$/.test(id)
        ? btoa(JSON.stringify({id, inviteToken: ""})).replace(/=+$/, "") : null;
    return [name, address, invite, password];
});
"#;

const COPIED_FEEDBACK_MS: u32 = 2_000;
const COPY_TO_CLIPBOARD_SCRIPT: &str = r#"
const text = await dioxus.recv();
await navigator.clipboard.writeText(text);
return true;
"#;

#[derive(Clone, PartialEq)]
struct Server {
    name: String,
    address: SocketAddrV4,
    invite: Option<String>,
    needs_password: bool,
}

pub fn use_server_list() {
    let servers = use_resource(|| async {
        type Row = (String, SocketAddrV4, Option<String>, bool);
        let rows = document::eval(FETCH_SERVERS)
            .join::<Option<Vec<Row>>>()
            .await
            .ok()??;
        let mut servers = Vec::new();
        for (name, address, invite, needs_password) in rows {
            if name.trim().is_empty()
                || address.port() == 0
                || servers.iter().any(|s: &Server| s.address == address)
            {
                return None;
            }
            servers.push(Server {
                name,
                address,
                invite,
                needs_password,
            });
        }
        Some(servers)
    });
    use_context_provider(|| servers);
}

#[component]
pub fn ServerBrowser() -> Element {
    let servers = use_context::<Resource<Option<Vec<Server>>>>();
    rsx! {
        section {
            id: SERVER_LIST_ID,
            aria_labelledby: "servers-title",
            class: "mx-auto flex max-w-[1248px] scroll-mt-4 flex-col gap-7 px-6 pt-[clamp(64px,8vw,112px)] pb-[clamp(80px,9vw,128px)]",
            h2 {
                id: "servers-title",
                class: "text-[length:clamp(30px,3.2vw,44px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                "Servers"
            }
            match servers() {
                None => rsx! { p { role: "status", "Loading servers..." } },
                Some(None) => rsx! { p { role: "status", "Could not load the server list." } },
                Some(Some(rows)) if rows.is_empty() => rsx! { p { "No servers listed." } },
                Some(Some(rows)) => rsx! {
                    div { class: "flex flex-col gap-3",
                        for server in rows {
                            ServerRow { key: "{server.address}", server }
                        }
                    }
                },
            }
        }
    }
}

pub struct Browser;

impl Browser {
    pub async fn sleep(milliseconds: u32) {
        let timer = document::eval(&format!(
            "await new Promise((resolve) => setTimeout(resolve, {milliseconds})); return true;"
        ));
        if let Err(error) = timer.join::<bool>().await {
            warn!("timer failed: {error:?}");
        }
    }

    /// Returns whether the text reached the clipboard. Browsers refuse when
    /// the page isn't focused or isn't served over HTTPS.
    async fn copy_to_clipboard(text: &str) -> bool {
        let script = document::eval(COPY_TO_CLIPBOARD_SCRIPT);
        if script.send(text).is_err() {
            return false;
        }
        script.join::<bool>().await.unwrap_or(false)
    }
}

#[component]
fn CopyButton(label: &'static str, value: String, hint: String) -> Element {
    let mut copied = use_signal(|| false);
    let action = if copied() { "Copied" } else { "Copy" };

    rsx! {
        button {
            r#type: "button",
            aria_label: "{action} {label} {value}",
            "aria-description": hint,
            class: "server-tip -my-1 inline-flex size-8 flex-none cursor-pointer items-center justify-center text-muted hover:text-ink",
            onclick: move |_| {
                let value = value.clone();
                async move {
                    if Browser::copy_to_clipboard(&value).await {
                        copied.set(true);
                        Browser::sleep(COPIED_FEEDBACK_MS).await;
                        copied.set(false);
                    }
                }
            },
            if copied() {
                span { class: "text-live", {Icon::Check.render(16)} }
            } else {
                {Icon::Copy.render(16)}
            }
        }
    }
}

#[component]
fn ServerRow(server: Server) -> Element {
    let mut launching = use_signal(|| false);
    let Server {
        name,
        address,
        invite,
        needs_password,
    } = server;
    let ip = address.ip();
    let port = address.port();
    let steam_url = match &invite {
        Some(payload) => format!("steam://run/{REFORGER_STEAM_APP_ID}//{payload}/"),
        None => format!("steam://run/{REFORGER_STEAM_APP_ID}"),
    };
    let join_label = match &invite {
        Some(_) if launching() => "Retry join",
        Some(_) => "Join via Steam",
        None => "Open game",
    };
    let steam_hint = if invite.is_some() {
        "Steam opens Arma Reforger with an invitation to this server. The encoded link contains its lobby ID."
    } else {
        "Open Arma Reforger in Steam, then use Direct Join to connect."
    };

    rsx! {
        article {
            aria_label: "{name}",
            class: "rounded-xs border border-line bg-surface text-base leading-normal",
            div { class: "grid items-center gap-x-5 gap-y-3.5 px-3 py-4 sm:grid-cols-[minmax(0,1fr)_224px] sm:px-5 lg:grid-cols-[minmax(0,1fr)_224px_224px]",
                div { class: "flex min-w-0 flex-wrap items-center gap-x-2.5 gap-y-1.5 sm:col-span-2 lg:col-span-1",
                    div { class: "relative flex min-w-0 items-center",
                        h3 { class: "text-[19px] font-semibold leading-[1.3] tracking-[.02em] wrap-anywhere",
                            "{name}"
                        }
                        CopyButton {
                            label: "server name",
                            value: "{name}",
                            hint: "Copy the server name. In Reforger, open Multiplayer and paste it into the server browser's name filter.",
                        }
                    }
                    if needs_password {
                        span { class: "inline-flex flex-none items-center gap-1.5 rounded-xs border border-edge px-2 py-px text-xs font-bold uppercase tracking-[.14em] text-muted",
                            {Icon::Lock.render(12)}
                            "Password"
                        }
                    }
                }
                div { class: "relative flex items-center",
                    span { class: "font-mono text-sm whitespace-nowrap text-muted select-all",
                        "{address}"
                    }
                    CopyButton {
                        label: "IP",
                        value: "{ip}",
                        hint: "Copy the IP. In Reforger, open Multiplayer → Direct Join, paste the IP and set the port to {port}.",
                    }
                }
                a {
                    href: steam_url,
                    onclick: move |_| launching.set(true),
                    aria_label: "{join_label} {name}",
                    "aria-description": steam_hint,
                    class: "server-tip button-primary relative min-h-12 px-4",
                    "{join_label}"
                    {Icon::ArrowRight.render(18)}
                }
            }
            if launching() {
                section {
                    aria_label: "Launching the game",
                    class: "flex flex-wrap items-center gap-x-6 gap-y-4 border-t border-line bg-raised px-5 py-4",
                    div { class: "flex min-w-0 flex-[999_1_320px] flex-col gap-1",
                        p { class: "text-[17px] font-semibold", "Opening Arma Reforger through Steam" }
                        if invite.is_some() {
                            p { class: "text-[15px] text-muted",
                                "If loading stalls before downloads start, return here and click Retry join once."
                            }
                        }
                        p { class: "text-[15px] text-muted",
                            "For manual entry, choose Multiplayer → Direct Join. Enter "
                            strong { class: "select-all", "{ip}" }
                            " as the IP address and "
                            strong { class: "select-all", "{port}" }
                            " as the port."
                        }
                        if needs_password {
                            p { class: "text-[15px] text-muted",
                                "Enter the server password in the game when prompted."
                            }
                        }
                    }
                    div { class: "flex flex-wrap items-center gap-2",
                        a {
                            href: STEAM_STORE_URL,
                            class: "button-secondary min-h-11 px-4",
                            "Get the game"
                        }
                        button {
                            r#type: "button",
                            onclick: move |_| launching.set(false),
                            aria_label: "Close",
                            class: "inline-flex size-11 cursor-pointer items-center justify-center rounded-xs border border-line text-muted hover:text-ink",
                            {Icon::Close.render(16)}
                        }
                    }
                }
            }
        }
    }
}
