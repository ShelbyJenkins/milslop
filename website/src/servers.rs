//! The server browser measures HTTPS latency to each host independently.

use std::{net::SocketAddrV4, num::NonZeroU8};

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::Icon;
use crate::{REFORGER_STEAM_APP_ID, SERVER_LIST_ID, STEAM_STORE_URL};

const HOSTS: &[(&str, &str, Option<&str>)] = match option_env!("MILSLOP_STATUS_URL") {
    Some(url) if cfg!(debug_assertions) && !url.is_empty() => &[(url, "", None)],
    _ => include!(concat!(env!("OUT_DIR"), "/hosts.rs")),
};
const STALE_AFTER_SECONDS: u64 = 120;
const COPIED_FEEDBACK_MS: u32 = 2_000;

const FETCH_STATUS_SCRIPT: &str = r#"
const [url, id] = await dioxus.recv();
const signal = AbortSignal.timeout(5000);
const start = performance.now();
const response = await fetch(url, {
    signal, cache: "no-store", credentials: "omit", redirect: "error"
});
const latency = Math.round(performance.now() - start);
if (!response.ok) return null;
const {updatedAt, servers} = await response.json();
if (!Array.isArray(servers) || servers.length !== 1 || !servers[0]) return null;
const server = servers[0];
const invite = id ? btoa(JSON.stringify({id, inviteToken: ""})).replace(/=+$/, "") : null;
return [Math.floor(Date.now() / 1000), updatedAt, latency, [
    server.name, server.scenario, server.addons, server.players,
    server.maxPlayers, server.online, server.password, server.address
], invite];
"#;

const COPY_TO_CLIPBOARD_SCRIPT: &str = r#"
const text = await dioxus.recv();
await navigator.clipboard.writeText(text);
return true;
"#;

const FIELD_LABEL: &str = "text-xs font-bold uppercase tracking-[.16em] text-muted";
const FIELD: &str =
    "min-h-12 w-full rounded-xs border border-edge bg-ground px-3.5 font-sans text-base text-ink";
const CHECKBOX_LABEL: &str =
    "inline-flex min-h-11 cursor-pointer items-center gap-2.5 text-base text-ink";
const NOTICE: &str = "flex flex-col gap-2 rounded-xs border border-line bg-surface p-6";

type WireServer = (String, String, u32, u8, u8, bool, bool, String);

#[derive(Clone, Debug, PartialEq)]
struct Game {
    name: String,
    scenario: String,
    players: u8,
    max_players: NonZeroU8,
    needs_password: bool,
    updated_at: u64,
    invite: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Availability {
    Checking,
    Unavailable,
    Offline,
    Online { latency_ms: u32 },
}

#[derive(Clone, Debug, PartialEq)]
struct ServerStatus {
    address: String,
    game: Option<Game>,
    state: Availability,
}

impl ServerStatus {
    fn pending(address: &str) -> Self {
        Self {
            address: address.to_owned(),
            game: None,
            state: Availability::Checking,
        }
    }

    fn from_wire(
        wire: WireServer,
        updated_at: u64,
        latency_ms: u32,
        invite: Option<String>,
    ) -> Option<Self> {
        let (name, scenario, _addon_count, players, max_players, online, needs_password, address) =
            wire;
        let max_players = NonZeroU8::new(max_players)?;
        if name.trim().is_empty() || scenario.trim().is_empty() || players > max_players.get() {
            return None;
        }
        let game = Game {
            name,
            scenario,
            players,
            max_players,
            needs_password,
            updated_at,
            invite,
        };
        let state = if online {
            Availability::Online { latency_ms }
        } else {
            Availability::Offline
        };
        Some(Self {
            address,
            game: Some(game),
            state,
        })
    }

    async fn fetch(url: &str, expected: &str, lobby_id: Option<&str>) -> Option<Self> {
        let script = document::eval(FETCH_STATUS_SCRIPT);
        script.send((url, lobby_id)).ok()?;
        let (now, updated_at, latency_ms, wire, invite) = script
            .join::<Option<(u64, u64, u32, WireServer, Option<String>)>>()
            .await
            .ok()??;
        if now.abs_diff(updated_at) > STALE_AFTER_SECONDS {
            return None;
        }
        let server = Self::from_wire(wire, updated_at, latency_ms, invite)?;
        if expected.is_empty() {
            // Only a debug URL override lacks a build-validated address.
            let address = server.address.parse::<SocketAddrV4>().ok()?;
            if address.port() == 0 {
                return None;
            }
        } else if server.address != expected {
            warn!("Rejected status from {url} with an unexpected game address");
            return None;
        }
        Some(server)
    }

    fn name(&self) -> &str {
        match &self.game {
            Some(game) => &game.name,
            None if self.address.is_empty() => "Server status",
            None => &self.address,
        }
    }

    fn online(&self) -> bool {
        matches!(self.state, Availability::Online { .. })
    }

    fn players(&self) -> u32 {
        if self.online() {
            self.game.as_ref().map_or(0, |game| u32::from(game.players))
        } else {
            0
        }
    }

    fn is_full(&self) -> bool {
        self.online()
            && self
                .game
                .as_ref()
                .is_some_and(|game| game.players >= game.max_players.get())
    }

    fn can_join(&self) -> bool {
        self.online() && !self.is_full()
    }

    fn status_label(&self) -> &'static str {
        match self.state {
            Availability::Checking => "Checking",
            Availability::Unavailable => "Unavailable",
            Availability::Offline => "Offline",
            Availability::Online { .. } if self.is_full() => "Full",
            Availability::Online { .. } => "Online",
        }
    }

    fn fill_percent(&self) -> u32 {
        self.game.as_ref().map_or(0, |game| {
            self.players() * 100 / u32::from(game.max_players.get())
        })
    }

    #[rustfmt::skip]
    fn sample() -> Vec<Self> {
        let wire: [WireServer; 6] = [
            ("MIL SLOP | Adelaide at Sea".into(), "HMAS Adelaide: the ship at sea".into(), 7, 41, 64, true, false, "203.0.113.24:2001".into()),
            ("MIL SLOP | Lift, Boost, Race".into(), "Game Master, Everon".into(), 4, 18, 32, true, false, "203.0.113.24:2002".into()),
            ("MIL SLOP | Rainbow Veil Arena".into(), "Game Master, Arland".into(), 5, 32, 32, true, false, "203.0.113.31:2001".into()),
            ("MIL SLOP | Nobody's Sea".into(), "Game Master, Everon".into(), 6, 7, 48, true, true, "203.0.113.31:2002".into()),
            ("MIL SLOP | Low Gravity Sandbox".into(), "Game Master, Arland".into(), 2, 0, 24, true, false, "203.0.113.40:2001".into()),
            ("MIL SLOP | Test".into(), "Game Master, Everon".into(), 9, 0, 16, false, false, "203.0.113.40:2002".into()),
        ];
        wire.into_iter().zip([23, 34, 45, 56, 67, 78])
            .filter_map(|(row, latency)| Self::from_wire(row, 0, latency, None)).collect()
    }
}

/// Browser timers and the clipboard, reached through `document::eval`.
struct Browser;

impl Browser {
    async fn sleep(milliseconds: u32) {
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

#[derive(Clone, Copy, PartialEq)]
enum SortOrder {
    MostPlayers,
    Name,
}

/// The server list with its filters and refresh, as the home page's
/// `#servers` section.
#[component]
pub fn ServerBrowser() -> Element {
    let mut servers = use_signal(|| {
        if cfg!(debug_assertions) && HOSTS.is_empty() {
            return ServerStatus::sample();
        }
        HOSTS
            .iter()
            .map(|(_, address, _)| ServerStatus::pending(address))
            .collect()
    });
    let mut generation = use_signal(|| 0u64);
    use_effect(move || {
        let cycle = generation();
        for (index, &(url, address, lobby_id)) in HOSTS.iter().enumerate() {
            spawn(async move {
                let fresh = ServerStatus::fetch(url, address, lobby_id).await;
                if *generation.peek() != cycle {
                    return;
                }
                let mut rows = servers.write();
                match fresh {
                    Some(server) => rows[index] = server,
                    None => rows[index].state = Availability::Unavailable,
                }
            });
        }
    });
    let latest = use_memo(move || {
        servers
            .read()
            .iter()
            .filter_map(|row| Some(row.game.as_ref()?.updated_at))
            .max()
            .unwrap_or(0)
    });
    let mut now = use_signal(|| 0u64);
    use_resource(move || async move {
        let timestamp = latest();
        if timestamp == 0 {
            return;
        }
        while let Ok(seconds) = document::eval("return Math.floor(Date.now() / 1000);")
            .join::<u64>()
            .await
        {
            now.set(seconds);
            if seconds.abs_diff(timestamp) > STALE_AFTER_SECONDS {
                break;
            }
            Browser::sleep(5_000).await;
        }
    });

    let mut hide_full = use_signal(|| false);
    let mut hide_offline = use_signal(|| true);
    let mut sort_order = use_signal(|| SortOrder::MostPlayers);

    let mut rows = servers();
    let now = now();
    for row in &mut rows {
        if let Some(game) = &row.game
            && game.updated_at != 0
            && now != 0
            && now.abs_diff(game.updated_at) > STALE_AFTER_SECONDS
        {
            row.state = Availability::Unavailable;
        }
    }
    let total_servers = rows.len();
    let online = rows.iter().filter(|server| server.online()).count();
    let players: u32 = rows.iter().map(ServerStatus::players).sum();
    let loading = total_servers > 0
        && rows
            .iter()
            .all(|server| server.state == Availability::Checking);
    let unavailable = rows
        .iter()
        .filter(|server| server.state == Availability::Unavailable)
        .count();
    let nothing_online = total_servers > 0
        && rows
            .iter()
            .all(|server| server.state == Availability::Offline);
    let summary = if loading {
        "Checking servers".to_string()
    } else if total_servers == 0 {
        "No listings".to_string()
    } else if unavailable == total_servers {
        "Status unavailable".to_string()
    } else {
        format!("{online} of {total_servers} up · {players} playing")
    };
    let updated = match now.saturating_sub(latest()) {
        _ if latest() == 0 => None,
        0..5 => Some("Updated just now".to_string()),
        age @ 5..60 => Some(format!("Updated {age} s ago")),
        age @ 60..=STALE_AFTER_SECONDS => Some(format!("Updated {} min ago", age / 60)),
        _ => None,
    };
    let summary_dot = if online > 0 { "bg-live" } else { "bg-faint" };
    let banner = if unavailable == 0 {
        None
    } else if unavailable == total_servers {
        Some("Server status is unavailable or out of date. The games may still be running.")
    } else {
        Some("Status is unavailable for some servers. Player totals include only live reports.")
    };

    // Hide offline drops only hosts that report the game offline. Rows still
    // checking or unreadable stay, since their games may be up.
    rows.retain(|server| {
        !(hide_full() && server.is_full()
            || hide_offline() && server.state == Availability::Offline)
    });
    let order = sort_order();
    rows.sort_by(|left, right| {
        right
            .online()
            .cmp(&left.online())
            .then_with(|| match order {
                SortOrder::MostPlayers => right.players().cmp(&left.players()),
                SortOrder::Name => left.name().to_lowercase().cmp(&right.name().to_lowercase()),
            })
    });

    rsx! {
        section {
            id: SERVER_LIST_ID,
            aria_labelledby: "servers-title",
            class: "mx-auto flex max-w-[1248px] scroll-mt-4 flex-col gap-7 px-6 pt-[clamp(64px,8vw,112px)] pb-[clamp(80px,9vw,128px)]",
            div { class: "flex flex-wrap items-end justify-between gap-x-8 gap-y-5",
                h2 {
                    id: "servers-title",
                    class: "flex-[1_1_520px] text-[length:clamp(30px,3.2vw,44px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                    "Servers"
                }
                div { class: "flex flex-col gap-1",
                    p { class: "flex items-center gap-2.5 font-mono text-[15px]",
                        span {
                            "aria-hidden": "true",
                            class: "size-2 flex-none rounded-full {summary_dot}",
                        }
                        "{summary}"
                    }
                    div { class: "flex items-center gap-1 text-sm text-faint",
                        if let Some(age) = updated {
                            span { "{age}" }
                        }
                        button {
                            r#type: "button",
                            onclick: move |_| generation += 1,
                            class: "inline-flex min-h-11 cursor-pointer items-center gap-1.5 px-2.5 text-[13px] font-bold uppercase tracking-[.14em] text-ink",
                            {Icon::Refresh.render(15)}
                            "Refresh"
                        }
                    }
                }
            }

            section {
                aria_label: "Filter servers",
                class: "flex flex-wrap items-end gap-x-5 gap-y-3 rounded-xs border border-line bg-surface p-4",
                div { class: "flex min-h-12 flex-[999_1_auto] flex-wrap items-center gap-x-5 gap-y-1",
                    label { class: CHECKBOX_LABEL,
                        input {
                            r#type: "checkbox",
                            checked: hide_full(),
                            onchange: move |event| hide_full.set(event.checked()),
                            class: "size-5 accent-signal",
                        }
                        "Hide full"
                    }
                    label { class: CHECKBOX_LABEL,
                        input {
                            r#type: "checkbox",
                            checked: hide_offline(),
                            onchange: move |event| hide_offline.set(event.checked()),
                            class: "size-5 accent-signal",
                        }
                        "Hide offline"
                    }
                }
                div { class: "flex flex-[1_0_180px] flex-col gap-1.5",
                    label { r#for: "server-sort", class: FIELD_LABEL, "Sort" }
                    select {
                        id: "server-sort",
                        class: FIELD,
                        onchange: move |event| {
                            let order = if event.value() == "name" {
                                SortOrder::Name
                            } else {
                                SortOrder::MostPlayers
                            };
                            sort_order.set(order);
                        },
                        option {
                            value: "players",
                            selected: sort_order() == SortOrder::MostPlayers,
                            "Most players"
                        }
                        option {
                            value: "name",
                            selected: sort_order() == SortOrder::Name,
                            "Name"
                        }
                    }
                }
            }

            if let Some(message) = banner {
                div { class: "flex flex-wrap items-center gap-x-4 gap-y-2 rounded-xs border border-alert bg-surface py-2 pr-2 pl-4",
                    span { class: "text-alert", {Icon::Warning.render(20)} }
                    p { class: "flex-[1_1_240px] text-[15px]", "{message}" }
                    button {
                        r#type: "button",
                        onclick: move |_| generation += 1,
                        class: "inline-flex min-h-11 cursor-pointer items-center px-3.5 text-[13px] font-bold uppercase tracking-[.14em] text-ink",
                        "Retry"
                    }
                }
            }

            if !loading && total_servers > 0 {
                p {
                    role: "status",
                    class: "text-[13px] font-semibold uppercase tracking-[.2em] text-faint",
                    "Showing {rows.len()} of {total_servers} servers"
                }
            }

            if nothing_online {
                div { class: NOTICE,
                    p { class: "text-lg font-semibold", "No servers are up right now." }
                    p { class: "text-[15px] text-muted", "Check back later." }
                }
            }
            if !loading && !nothing_online && total_servers > 0 && rows.is_empty() {
                div { class: "flex flex-col items-center gap-3.5 rounded-xs border border-dashed border-edge px-6 py-10 text-center",
                    p { class: "text-lg font-semibold", "No servers match these filters." }
                    button {
                        r#type: "button",
                        onclick: move |_| {
                            hide_full.set(false);
                            hide_offline.set(false);
                        },
                        class: "button-secondary min-h-11 px-[18px]",
                        "Clear filters"
                    }
                }
            } else if !rows.is_empty() {
                div { class: "flex flex-col gap-3",
                    for server in rows {
                        ServerRow { key: "{server.address}", server }
                    }
                }
            }
        }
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
fn ServerRow(server: ServerStatus) -> Element {
    let mut launching = use_signal(|| false);
    let endpoint = server.address.split_once(':');
    let dot_tone = if !server.online() {
        "border-faint bg-faint"
    } else if server.is_full() {
        "border-ink bg-transparent"
    } else {
        "border-live bg-live"
    };
    let bar_tone = if server.is_full() {
        "bg-ink"
    } else {
        "bg-live"
    };
    let fill = server.fill_percent();
    let name = server.name();
    let players_text = match (&server.game, server.state) {
        (Some(game), Availability::Online { .. }) => {
            format!("{} / {}", game.players, game.max_players)
        }
        (_, Availability::Offline) => "No reply".to_owned(),
        _ => "—".to_owned(),
    };
    let players_tone = if server.online() {
        "text-ink"
    } else {
        "text-faint"
    };
    let invite = server.game.as_ref().and_then(|game| game.invite.as_deref());
    let steam_url = match invite {
        Some(payload) => format!("steam://run/{REFORGER_STEAM_APP_ID}//{payload}/"),
        None => format!("steam://run/{REFORGER_STEAM_APP_ID}"),
    };
    let join_label = match invite {
        Some(_) if launching() => "Retry join",
        Some(_) => "Join via Steam",
        None => "Open game",
    };
    let needs_password = server.game.as_ref().is_some_and(|game| game.needs_password);
    let steam_hint = if invite.is_some() {
        "Steam opens Arma Reforger with an invitation to this server. The encoded link contains its lobby ID."
    } else {
        "Open Arma Reforger in Steam, then use Direct Join to connect."
    };

    rsx! {
        article {
            aria_label: "{name}",
            class: "rounded-xs border border-line bg-surface text-base leading-normal",
            div { class: "grid items-center gap-x-5 gap-y-3.5 px-3 py-4 sm:grid-cols-[minmax(0,1fr)_224px] sm:px-5 lg:grid-cols-[minmax(0,1fr)_160px_224px_224px]",
                div { class: "flex min-w-0 flex-col gap-1",
                    div { class: "flex flex-wrap items-center gap-x-2.5 gap-y-1.5",
                        div { class: "relative flex min-w-0 items-center",
                            span {
                                "aria-hidden": "true",
                                class: "mr-2.5 size-2.5 flex-none rounded-full border-2 {dot_tone}",
                            }
                            h3 { class: "text-[19px] font-semibold leading-[1.3] tracking-[.02em] wrap-anywhere",
                                if server.game.is_some() { "{name}" } else { "Server status" }
                            }
                            if server.game.is_some() {
                                CopyButton {
                                    label: "server name",
                                    value: "{name}",
                                    hint: "Copy the server name. In Reforger, open Multiplayer and paste it into the server browser's name filter.",
                                }
                            }
                        }
                        if needs_password {
                            span { class: "inline-flex flex-none items-center gap-1.5 rounded-xs border border-edge px-2 py-px text-xs font-bold uppercase tracking-[.14em] text-muted",
                                {Icon::Lock.render(12)}
                                "Password"
                            }
                        }
                    }
                    if let Some(game) = &server.game {
                        p { class: "flex flex-wrap items-baseline gap-x-3 text-[15px] text-muted",
                            span { class: "wrap-anywhere", "{game.scenario}" }
                            if let Availability::Online { latency_ms } = server.state {
                                span {
                                    class: "font-mono",
                                    title: "Approximate HTTPS latency to the server",
                                    "≈ {latency_ms} ms"
                                }
                            }
                        }
                    }
                }
                div { class: "flex flex-col gap-1.5",
                    div { class: "flex items-baseline justify-between gap-2",
                        span { class: "whitespace-nowrap font-mono text-[15px] {players_tone}",
                            "{players_text}"
                        }
                        span { class: "text-xs font-semibold uppercase tracking-[.14em] text-faint",
                            "Players"
                        }
                    }
                    div {
                        "aria-hidden": "true",
                        class: "h-1 overflow-hidden rounded-xs bg-line",
                        div {
                            class: "h-full {bar_tone}",
                            style: "width: {fill}%",
                        }
                    }
                }
                div { class: "relative flex items-center",
                    if let Some((ip, port)) = endpoint {
                        span { class: "font-mono text-sm whitespace-nowrap text-muted select-all",
                            "{server.address}"
                        }
                        CopyButton {
                            label: "IP",
                            value: "{ip}",
                            hint: "Copy the IP. In Reforger, open Multiplayer → Direct Join, paste the IP and set the port to {port}.",
                        }
                    }
                }
                if server.can_join() {
                    a {
                        href: steam_url,
                        onclick: move |_| launching.set(true),
                        aria_label: "{join_label} {name}",
                        "aria-description": steam_hint,
                        class: "server-tip button-primary relative min-h-12 px-4",
                        "{join_label}"
                        {Icon::ArrowRight.render(18)}
                    }
                } else {
                    button {
                        r#type: "button",
                        disabled: true,
                        class: "inline-flex min-h-12 cursor-not-allowed items-center justify-center rounded-xs border border-line px-5 text-[15px] font-bold uppercase tracking-[.14em] text-faint",
                        "{server.status_label()}"
                    }
                }
            }
            if launching() && server.can_join() && let Some((ip, port)) = endpoint {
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
