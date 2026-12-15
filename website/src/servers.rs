//! The server browser fetches each listed host independently. Steam and Direct
//! Join always use the game's address, while latency measures HTTPS to the VDS.

use std::{net::SocketAddrV4, num::NonZeroU8};

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::Icon;
use crate::{REFORGER_STEAM_APP_ID, Route, SERVER_LIST_ID, STEAM_STORE_URL};

const HOSTS: &[(&str, &str)] = match option_env!("MILSLOP_STATUS_URL") {
    Some(url) if cfg!(debug_assertions) && !url.is_empty() => &[(url, "")],
    _ => include!(concat!(env!("OUT_DIR"), "/hosts.rs")),
};
const STALE_AFTER_SECONDS: u64 = 120;
const COPIED_FEEDBACK_MS: u32 = 2_000;

const FETCH_STATUS_SCRIPT: &str = r#"
const url = await dioxus.recv();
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
return [Math.floor(Date.now() / 1000), updatedAt, latency, [
    server.name, server.scenario, server.addons, server.players,
    server.maxPlayers, server.online, server.password, server.address
]];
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
    addon_count: u32,
    players: u8,
    max_players: NonZeroU8,
    needs_password: bool,
    updated_at: u64,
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

    fn from_wire(wire: WireServer, updated_at: u64, latency_ms: u32) -> Option<Self> {
        let (name, scenario, addon_count, players, max_players, online, needs_password, address) =
            wire;
        let max_players = NonZeroU8::new(max_players)?;
        if name.trim().is_empty() || scenario.trim().is_empty() || players > max_players.get() {
            return None;
        }
        let game = Game {
            name,
            scenario,
            addon_count,
            players,
            max_players,
            needs_password,
            updated_at,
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

    async fn fetch(url: &str, expected: &str) -> Option<Self> {
        let script = document::eval(FETCH_STATUS_SCRIPT);
        script.send(url).ok()?;
        let (now, updated_at, latency_ms, wire) = script
            .join::<Option<(u64, u64, u32, WireServer)>>()
            .await
            .ok()??;
        if now.abs_diff(updated_at) > STALE_AFTER_SECONDS {
            return None;
        }
        let server = Self::from_wire(wire, updated_at, latency_ms)?;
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

    fn steam_join_url(&self) -> String {
        format!(
            "steam://run/{REFORGER_STEAM_APP_ID}//-client%20{}/",
            self.address
        )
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
            .filter_map(|(row, latency)| Self::from_wire(row, 0, latency)).collect()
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

/// The server list with its search, filters and refresh, as the home page's
/// `#servers` section.
#[component]
pub fn ServerBrowser() -> Element {
    let mut servers = use_signal(|| {
        if cfg!(debug_assertions) && HOSTS.is_empty() {
            return ServerStatus::sample();
        }
        HOSTS
            .iter()
            .map(|(_, address)| ServerStatus::pending(address))
            .collect()
    });
    let mut generation = use_signal(|| 0u64);
    use_effect(move || {
        let cycle = generation();
        for (index, &(url, address)) in HOSTS.iter().enumerate() {
            spawn(async move {
                let fresh = ServerStatus::fetch(url, address).await;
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

    let mut query = use_signal(String::new);
    let mut hide_full = use_signal(|| false);
    let mut hide_offline = use_signal(|| false);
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

    let needle = query().trim().to_lowercase();
    rows.retain(|server| {
        !(hide_full() && server.is_full() || hide_offline() && !server.online())
            && (needle.is_empty()
                || server.name().to_lowercase().contains(&needle)
                || server
                    .game
                    .as_ref()
                    .is_some_and(|game| game.scenario.to_lowercase().contains(&needle)))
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
            class: "mx-auto flex max-w-[1248px] scroll-mt-4 flex-col gap-7 px-6 pt-[clamp(64px,8vw,112px)]",
            div { class: "flex flex-wrap items-end justify-between gap-x-8 gap-y-5",
                div { class: "flex flex-[1_1_520px] flex-col gap-2.5",
                    p { class: "eyebrow", "Server browser" }
                    h2 {
                        id: "servers-title",
                        class: "text-[length:clamp(30px,3.2vw,44px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                        "Servers"
                    }
                    p { class: "max-w-[60ch] text-muted",
                        "Join now sends the server address to Arma Reforger through Steam."
                    }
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
                div { class: "flex flex-[999_1_280px] flex-col gap-1.5",
                    label { r#for: "server-search", class: FIELD_LABEL, "Search" }
                    input {
                        id: "server-search",
                        r#type: "search",
                        placeholder: "Server or map",
                        value: "{query}",
                        oninput: move |event| query.set(event.value()),
                        class: FIELD,
                    }
                }
                div { class: "flex min-h-12 flex-[1_1_auto] flex-wrap items-center gap-x-5 gap-y-1",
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
            if !loading && total_servers > 0 && rows.is_empty() {
                div { class: "flex flex-col items-center gap-3.5 rounded-xs border border-dashed border-edge px-6 py-10 text-center",
                    p { class: "text-lg font-semibold", "No servers match these filters." }
                    button {
                        r#type: "button",
                        onclick: move |_| {
                            query.set(String::new());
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

            aside {
                aria_labelledby: "before-title",
                class: "flex flex-wrap items-center gap-x-8 gap-y-4 rounded-xs border border-line p-6",
                div { class: "flex min-w-0 flex-[999_1_420px] flex-col gap-1.5",
                    h3 {
                        id: "before-title",
                        class: "text-[15px] font-bold uppercase tracking-[.16em]",
                        "Before you join"
                    }
                    p { class: "text-muted",
                        "You need Arma Reforger on Steam, on PC. Join now hands the server's address to Steam, which may ask you to allow the launch options. If nothing opens, copy the address and use Direct Join in the game's server browser."
                    }
                }
                div { class: "flex flex-none flex-wrap gap-2",
                    Link {
                        to: Route::About {},
                        class: "button-secondary min-h-11 px-4",
                        "How joining works"
                    }
                    a {
                        href: STEAM_STORE_URL,
                        class: "button-secondary min-h-11 px-4",
                        "Get the game"
                    }
                }
            }
        }
    }
}

#[component]
fn ServerRow(server: ServerStatus) -> Element {
    let mut launching = use_signal(|| false);
    let mut copied = use_signal(|| false);

    let address = server.address.clone();
    let copy_address = use_callback(move |_: MouseEvent| {
        let address = address.clone();
        spawn(async move {
            if Browser::copy_to_clipboard(&address).await {
                copied.set(true);
                Browser::sleep(COPIED_FEEDBACK_MS).await;
                copied.set(false);
            }
        });
    });

    let status_tone = if !server.online() {
        "text-faint"
    } else if server.is_full() {
        "text-ink"
    } else {
        "text-live"
    };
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
    let needs_password = server.game.as_ref().is_some_and(|game| game.needs_password);
    let copy_label = if copied() {
        "Address copied".to_string()
    } else {
        format!("Copy address {}", server.address)
    };
    let copy_tone = if copied() {
        "text-live"
    } else {
        "text-muted hover:text-ink"
    };

    rsx! {
        article {
            aria_label: "{name}",
            class: "rounded-xs border border-line bg-surface text-base leading-normal",
            div { class: "flex flex-wrap items-center gap-x-5 gap-y-3.5 px-5 py-4",
                div { class: "flex min-w-0 flex-[999_1_300px] flex-col gap-1",
                    div { class: "flex flex-wrap items-center gap-x-2.5 gap-y-1.5",
                        span {
                            "aria-hidden": "true",
                            class: "size-2.5 flex-none rounded-full border-2 {dot_tone}",
                        }
                        h3 { class: "text-[19px] font-semibold leading-[1.3] tracking-[.02em] wrap-anywhere",
                            "{name}"
                        }
                        if needs_password {
                            span { class: "inline-flex flex-none items-center gap-1.5 rounded-xs border border-edge px-2 py-px text-xs font-bold uppercase tracking-[.14em] text-muted",
                                {Icon::Lock.render(12)}
                                "Password"
                            }
                        }
                    }
                    p { class: "flex flex-wrap items-baseline gap-x-3.5 gap-y-0.5 text-[15px] text-muted",
                        span { class: "text-xs font-bold uppercase tracking-[.16em] {status_tone}",
                            "{server.status_label()}"
                        }
                        if let Some(game) = &server.game {
                            span { "{game.scenario}" }
                            if game.addon_count == 1 {
                                span { "1 add-on" }
                            } else {
                                span { "{game.addon_count} add-ons" }
                            }
                        }
                        if let Availability::Online { latency_ms } = server.state {
                            span { class: "font-mono", title: "Approximate HTTPS latency to the server", "≈ {latency_ms} ms" }
                        }
                    }
                }
                div { class: "flex flex-[1_0_148px] flex-col gap-1.5",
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
                div { class: "flex min-w-0 flex-[1_0_196px] items-center justify-between gap-2",
                    if server.game.is_some() {
                        span { class: "whitespace-nowrap font-mono text-sm text-muted", "{server.address}" }
                    }
                    if !server.address.is_empty() {
                        button {
                            r#type: "button",
                            onclick: copy_address,
                            aria_label: "{copy_label}",
                            title: "Copy address",
                            class: "inline-flex size-11 flex-none cursor-pointer items-center justify-center rounded-xs border border-line {copy_tone}",
                            if copied() {
                                {Icon::Check.render(18)}
                            } else {
                                {Icon::Copy.render(18)}
                            }
                        }
                    }
                }
                div { class: "flex flex-[1_0_160px]",
                    if server.can_join() {
                        a {
                            href: server.steam_join_url(),
                            onclick: move |_| launching.set(true),
                            aria_label: "Join {name}",
                            class: "button-primary min-h-12 flex-auto px-5",
                            "Join now"
                            {Icon::ArrowRight.render(18)}
                        }
                    } else {
                        button {
                            r#type: "button",
                            disabled: true,
                            class: "inline-flex min-h-12 flex-auto cursor-not-allowed items-center justify-center rounded-xs border border-line px-5 text-[15px] font-bold uppercase tracking-[.14em] text-faint",
                            "{server.status_label()}"
                        }
                    }
                }
            }
            if launching() && server.can_join() {
                section {
                    aria_label: "Launching the game",
                    class: "flex flex-wrap items-center gap-x-6 gap-y-4 border-t border-line bg-raised px-5 py-4",
                    div { class: "flex min-w-0 flex-[999_1_320px] flex-col gap-1",
                        p { class: "text-[17px] font-semibold", "Opening Arma Reforger through Steam" }
                        p { class: "text-[15px] text-muted",
                            "If Steam asks, allow the launch options for {name}."
                        }
                        if needs_password {
                            p { class: "text-[15px] text-muted",
                                "This server asks for a password when you connect."
                            }
                        }
                        p { class: "text-[15px] text-muted",
                            "Nothing opened? Copy the address and paste it into Direct Join in the game's server browser."
                        }
                    }
                    div { class: "flex flex-none flex-wrap items-center gap-2",
                        button {
                            r#type: "button",
                            onclick: copy_address,
                            class: "button-secondary min-h-11 px-4",
                            if copied() {
                                "Copied"
                            } else {
                                "Copy address"
                            }
                        }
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
