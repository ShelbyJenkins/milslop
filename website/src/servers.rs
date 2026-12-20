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

const JOIN_DIALOG_ID: &str = "join-dialog";

const COPIED_FEEDBACK_MS: u32 = 2_000;
const COPY_TO_CLIPBOARD_SCRIPT: &str = r#"
const text = await dioxus.recv();
await navigator.clipboard.writeText(text);
return true;
"#;

#[derive(Clone, PartialEq)]
struct Server {
    name: String,
    /// The fragment of the server's own address, `/#<slug>`.
    slug: String,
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
            let slug = Server::slug(&name);
            if slug.is_empty()
                || slug == SERVER_LIST_ID
                || address.port() == 0
                || servers
                    .iter()
                    .any(|s: &Server| s.address == address || s.slug == slug)
            {
                return None;
            }
            servers.push(Server {
                name,
                slug,
                address,
                invite,
                needs_password,
            });
        }
        Some(servers)
    });
    use_context_provider(|| servers);
}

impl Server {
    /// The name in lowercase, with a dash for each run of other characters.
    fn slug(name: &str) -> String {
        name.split(|c: char| !c.is_ascii_alphanumeric())
            .filter(|word| !word.is_empty())
            .collect::<Vec<_>>()
            .join("-")
            .to_ascii_lowercase()
    }
}

/// `open` is the address's fragment. The server it names shows its join steps.
#[component]
pub fn ServerBrowser(open: String) -> Element {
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
                        for server in rows.iter().cloned() {
                            ServerRow { key: "{server.address}", server }
                        }
                    }
                    if let Some(server) = rows.into_iter().find(|server| server.slug == open) {
                        JoinDialog { server }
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
    let name = server.name.clone();
    let slug = server.slug.clone();

    rsx! {
        article {
            aria_label: "{name}",
            class: "rounded-xs border border-line bg-surface px-3 py-4 sm:px-5",
            ServerSummary { server,
                a {
                    href: "/#{slug}",
                    aria_label: "Join {name}",
                    class: "button-primary min-h-12 px-4",
                    "Join"
                    {Icon::ArrowRight.render(18)}
                }
            }
        }
    }
}

/// What the server list and the join steps both show for a server, with the
/// list's action as `children`. It lays itself out for the width it is given.
#[component]
fn ServerSummary(server: Server, children: Element) -> Element {
    let Server {
        name,
        address,
        needs_password,
        ..
    } = server;
    let ip = address.ip();
    let port = address.port();

    rsx! {
        div { class: "@container text-base leading-normal",
            div { class: "grid items-center gap-x-5 gap-y-3.5 @xl:grid-cols-[minmax(0,1fr)_224px] @4xl:grid-cols-[minmax(0,1fr)_224px_224px]",
                div { class: "flex min-w-0 flex-wrap items-center gap-x-2.5 gap-y-1.5 @xl:col-span-2 @4xl:col-span-1",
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
                {children}
            }
        }
    }
}

/// The steps for joining one server, shown over the page at the server's own
/// address. Closing it returns to the server list's address.
#[component]
fn JoinDialog(server: Server) -> Element {
    // The browser changes the address: the router would scroll the page to its top.
    let close = move || {
        document::eval(&format!(r#"location.replace("/#{SERVER_LIST_ID}");"#));
    };
    let name = server.name.clone();
    let invite = server.invite.clone();
    let needs_password = server.needs_password;
    let address = server.address;

    rsx! {
        // The dialog fills the window and scrolls, so the panel's tooltips
        // can pass its edges.
        dialog {
            id: JOIN_DIALOG_ID,
            aria_label: "Join {name}",
            class: "size-full max-h-none max-w-none overflow-y-auto bg-transparent p-4 text-ink backdrop:bg-ground/80 open:flex",
            // A `dialog` is modal only when opened by this call.
            onmounted: move |_| {
                document::eval(&format!(r#"document.getElementById("{JOIN_DIALOG_ID}").showModal();"#));
            },
            // Escape, and a click outside the panel.
            oncancel: move |_| close(),
            onclick: move |_| close(),
            div {
                class: "m-auto flex w-full max-w-[720px] flex-col gap-6 rounded-xs border border-edge bg-surface p-5 sm:p-7",
                onclick: move |event| event.stop_propagation(),
                div { class: "flex flex-col gap-3",
                    div { class: "flex items-center justify-between gap-4",
                        p { class: "eyebrow", "Join server" }
                        button {
                            r#type: "button",
                            onclick: move |_| close(),
                            aria_label: "Close",
                            class: "-my-2 inline-flex size-11 flex-none cursor-pointer items-center justify-center rounded-xs border border-line text-muted hover:text-ink",
                            {Icon::Close.render(16)}
                        }
                    }
                    ServerSummary { server }
                }
                ol { class: "flex list-decimal flex-col gap-5 border-t border-line pt-6 pl-6 marker:font-mono marker:font-semibold marker:text-signal",
                    li {
                        div { class: "flex flex-col items-start gap-2.5",
                            p { class: "font-semibold", "Start Arma Reforger." }
                            a {
                                href: "steam://run/{REFORGER_STEAM_APP_ID}",
                                class: "button-primary min-h-12 px-5",
                                "Launch game"
                                {Icon::ArrowRight.render(18)}
                            }
                        }
                    }
                    li {
                        p { class: "font-semibold",
                            "Press Enter on the title screen to reach the main menu."
                        }
                    }
                    li {
                        div { class: "flex flex-col items-start gap-2.5",
                            if let Some(payload) = invite {
                                p { class: "font-semibold", "Switch back to this page and join." }
                                a {
                                    href: "steam://run/{REFORGER_STEAM_APP_ID}//{payload}/",
                                    class: "button-primary min-h-12 px-5",
                                    "Join server"
                                    {Icon::ArrowRight.render(18)}
                                }
                                p { class: "text-[15px] text-muted",
                                    "The game downloads the server's mods, then connects. If it warns of a high ping server, choose Confirm."
                                }
                            } else {
                                p { class: "font-semibold",
                                    "Open Multiplayer → Direct Join. Enter {address.ip()} as the IP address and {address.port()} as the port."
                                }
                            }
                            if needs_password {
                                p { class: "text-[15px] text-muted",
                                    "Enter the server password when the game asks."
                                }
                            }
                        }
                    }
                }
                footer { class: "border-t border-line pt-5 text-[15px]",
                    a {
                        href: STEAM_STORE_URL,
                        class: "text-ink underline underline-offset-4",
                        "Get the game"
                    }
                }
            }
        }
    }
}
