//! Mil Slop Website - Servers
//! ===========================
//!
//! The live server browser on the home page, and the status data behind it.
//!
//! The site reads server status from one JSON document that the status service
//! publishes. Its URL is fixed at build time through `MILSLOP_STATUS_URL`. The
//! page reads it when it opens, every 30 seconds after that, and when the
//! player presses Refresh. The README describes the document.
//!
//! A read that fails after a good one keeps the last list on screen under a
//! banner. A failure before any good read shows the unreachable state rather
//! than an empty list. A debug build with no status URL shows sample servers,
//! so the page can be worked on before the service exists.
//!
//! Join now is a `steam://run` link that starts Arma Reforger with the server's
//! address as a launch argument. The page can't tell whether Steam opened, so
//! it also opens a panel under the row with the fallbacks.

use std::num::{NonZeroU16, NonZeroU32};

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::Icon;
use crate::{REFORGER_STEAM_APP_ID, Route, SERVER_LIST_ID, STEAM_STORE_URL};

const STATUS_URL: Option<&str> = option_env!("MILSLOP_STATUS_URL");
const POLL_INTERVAL_SECONDS: u32 = 30;
/// Status older than this is flagged even when the read worked, since it means
/// the service has stopped hearing from the servers.
const STALE_AFTER_SECONDS: u64 = 120;
const COPIED_FEEDBACK_MS: u32 = 2_000;

/// Fetches the status document and flattens each server into a `WireServer`.
/// Returns null for an error status. A network failure or a malformed
/// document rejects, which the Rust side also reads as a failed read.
const FETCH_STATUS_SCRIPT: &str = r#"
const url = await dioxus.recv();
const response = await fetch(url, { cache: "no-store" });
if (!response.ok) return null;
const status = await response.json();
const ageSeconds = Math.max(0, Math.round(Date.now() / 1000 - status.updatedAt));
return [ageSeconds, status.servers.map((server) => [
    server.name,
    server.scenario,
    server.addons,
    server.players,
    server.maxPlayers,
    server.online,
    server.password,
    server.address,
])];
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

/// One server as the status script hands it over: name, scenario, add-on
/// count, players, player limit, online, password, address.
type WireServer = (String, String, u32, u32, u32, bool, bool, String);

/// One game server's state as the browser shows it.
#[derive(Clone, Debug, PartialEq)]
struct ServerStatus {
    name: String,
    scenario: String,
    addon_count: u32,
    players: u32,
    /// Never zero, so the fill bar can divide by it.
    max_players: NonZeroU32,
    online: bool,
    needs_password: bool,
    /// `host:port` of the game port. Checked to hold only host characters and
    /// a port, since it is written into the Steam launch link.
    address: String,
}

impl ServerStatus {
    /// Checks one wire row. Returns `None`, after a console warning, for a row
    /// with a zero player limit or an address that isn't `host:port`.
    fn from_wire(wire: WireServer) -> Option<Self> {
        let (name, scenario, addon_count, players, max_players, online, needs_password, address) =
            wire;

        let Some(max_players) = NonZeroU32::new(max_players) else {
            warn!("skipping server {name:?}: its player limit is zero");
            return None;
        };

        let Some((host, port)) = address.rsplit_once(':') else {
            warn!("skipping server {name:?}: address {address:?} has no port");
            return None;
        };
        let host_is_plain = !host.is_empty()
            && host.chars().all(|character| {
                character.is_ascii_alphanumeric() || matches!(character, '.' | '-')
            });
        if !host_is_plain || port.parse::<NonZeroU16>().is_err() {
            warn!("skipping server {name:?}: address {address:?} is not host:port");
            return None;
        }

        Some(Self {
            name,
            scenario,
            addon_count,
            players,
            max_players,
            online,
            needs_password,
            address,
        })
    }

    fn is_full(&self) -> bool {
        self.online && self.players >= self.max_players.get()
    }

    fn can_join(&self) -> bool {
        self.online && !self.is_full()
    }

    fn status_label(&self) -> &'static str {
        if !self.online {
            "Offline"
        } else if self.is_full() {
            "Full"
        } else {
            "Online"
        }
    }

    fn fill_percent(&self) -> u64 {
        if !self.online {
            return 0;
        }
        let limit = u64::from(self.max_players.get());
        let percent = u64::from(self.players).min(limit) * 100 / limit;
        debug_assert!(percent <= 100);
        percent
    }

    /// Starts Arma Reforger through Steam with `-client <host:port>`, the
    /// argument the repo's listen-session launcher uses to connect a client.
    fn steam_join_url(&self) -> String {
        format!(
            "steam://run/{REFORGER_STEAM_APP_ID}//-client%20{}/",
            self.address
        )
    }
}

/// One read of the status document.
#[derive(Clone, Debug, PartialEq)]
struct StatusSnapshot {
    servers: Vec<ServerStatus>,
    /// Seconds between the service's last update and this read.
    age_seconds: u64,
}

impl StatusSnapshot {
    /// Reads the status document. `None` means the service couldn't be reached
    /// or sent something that isn't a status document.
    async fn fetch() -> Option<Self> {
        let Some(url) = STATUS_URL.filter(|url| !url.is_empty()) else {
            return Self::without_service();
        };

        let script = document::eval(FETCH_STATUS_SCRIPT);
        if let Err(error) = script.send(url) {
            warn!("couldn't start the status read: {error:?}");
            return None;
        }
        let (age_seconds, wire_servers) =
            match script.join::<Option<(u64, Vec<WireServer>)>>().await {
                Ok(Some(read)) => read,
                Ok(None) => return None,
                Err(error) => {
                    warn!("status read failed: {error:?}");
                    return None;
                }
            };

        Some(Self {
            servers: wire_servers
                .into_iter()
                .filter_map(ServerStatus::from_wire)
                .collect(),
            age_seconds,
        })
    }

    /// Debug builds with no status URL show sample servers. Release builds with
    /// no status URL have nothing to show.
    fn without_service() -> Option<Self> {
        if cfg!(debug_assertions) {
            Some(Self::sample())
        } else {
            None
        }
    }

    /// Six made-up servers covering every row state. Addresses use the
    /// 203.0.113.0/24 documentation range.
    #[rustfmt::skip]
    fn sample() -> Self {
        let wire: [WireServer; 6] = [
            ("MIL SLOP | Adelaide at Sea".into(), "HMAS Adelaide: the ship at sea".into(), 7, 41, 64, true, false, "203.0.113.24:2001".into()),
            ("MIL SLOP | Lift, Boost, Race".into(), "Game Master, Everon".into(), 4, 18, 32, true, false, "203.0.113.24:2002".into()),
            ("MIL SLOP | Rainbow Veil Arena".into(), "Game Master, Arland".into(), 5, 32, 32, true, false, "203.0.113.31:2001".into()),
            ("MIL SLOP | Nobody's Sea".into(), "Game Master, Everon".into(), 6, 7, 48, true, true, "203.0.113.31:2002".into()),
            ("MIL SLOP | Low Gravity Sandbox".into(), "Game Master, Arland".into(), 2, 0, 24, true, false, "203.0.113.40:2001".into()),
            ("MIL SLOP | Test".into(), "Game Master, Everon".into(), 9, 0, 16, false, false, "203.0.113.40:2002".into()),
        ];
        let servers: Vec<ServerStatus> = wire.into_iter().filter_map(ServerStatus::from_wire).collect();
        debug_assert_eq!(servers.len(), 6, "every sample server should pass validation");

        Self { servers, age_seconds: 14 }
    }

    fn online_count(&self) -> usize {
        self.servers.iter().filter(|server| server.online).count()
    }

    fn player_count(&self) -> u32 {
        self.servers
            .iter()
            .filter(|server| server.online)
            .map(|server| server.players)
            .sum()
    }

    /// How old the list on screen is once `failed_reads` polls in a row have
    /// failed: the age at the last good read plus one interval per failure.
    fn age_after_failures(&self, failed_reads: u32) -> u64 {
        self.age_seconds + u64::from(failed_reads) * u64::from(POLL_INTERVAL_SECONDS)
    }

    fn is_stale(&self) -> bool {
        self.age_seconds > STALE_AFTER_SECONDS
    }

    fn describe_age(seconds: u64) -> String {
        match seconds {
            0..60 => format!("{seconds} s"),
            60..3600 => format!("{} min", seconds / 60),
            _ => format!("{} h", seconds / 3600),
        }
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
    let mut snapshot = use_signal(|| None::<StatusSnapshot>);
    // Reads that failed since the last good one.
    let mut failed_reads = use_signal(|| 0u32);
    let mut poller = use_future(move || async move {
        loop {
            match StatusSnapshot::fetch().await {
                Some(fresh) => {
                    snapshot.set(Some(fresh));
                    failed_reads.set(0);
                }
                None => failed_reads += 1,
            }
            Browser::sleep(POLL_INTERVAL_SECONDS * 1000).await;
        }
    });

    let mut query = use_signal(String::new);
    let mut hide_full = use_signal(|| false);
    let mut hide_offline = use_signal(|| false);
    let mut sort_order = use_signal(|| SortOrder::MostPlayers);

    let current = snapshot();
    let failed = failed_reads();

    let needle = query().trim().to_lowercase();
    let mut rows: Vec<ServerStatus> = current
        .iter()
        .flat_map(|status| status.servers.iter())
        .filter(|server| !(hide_full() && server.is_full()))
        .filter(|server| !(hide_offline() && !server.online))
        .filter(|server| {
            needle.is_empty()
                || server.name.to_lowercase().contains(&needle)
                || server.scenario.to_lowercase().contains(&needle)
        })
        .cloned()
        .collect();
    let order = sort_order();
    rows.sort_by(|left, right| {
        right.online.cmp(&left.online).then_with(|| match order {
            SortOrder::MostPlayers => right.players.cmp(&left.players),
            SortOrder::Name => left.name.to_lowercase().cmp(&right.name.to_lowercase()),
        })
    });

    let summary = match &current {
        Some(status) => format!(
            "{} of {} up · {} playing",
            status.online_count(),
            status.servers.len(),
            status.player_count()
        ),
        None if failed > 0 => "Status unavailable".to_string(),
        None => "Checking servers".to_string(),
    };
    let updated = match &current {
        Some(status) if failed > 0 => format!(
            "Last update {} ago",
            StatusSnapshot::describe_age(status.age_after_failures(failed))
        ),
        Some(status) if status.age_seconds < 5 => "Updated just now".to_string(),
        Some(status) => format!(
            "Updated {} ago",
            StatusSnapshot::describe_age(status.age_seconds)
        ),
        None => String::new(),
    };
    let banner = match &current {
        Some(status) if failed > 0 => Some(format!(
            "Couldn't refresh. Showing the list from {} ago.",
            StatusSnapshot::describe_age(status.age_after_failures(failed))
        )),
        Some(status) if status.is_stale() => Some(format!(
            "Server status hasn't updated for {}. Player counts may be out of date.",
            StatusSnapshot::describe_age(status.age_seconds)
        )),
        _ => None,
    };
    let summary_dot = if current
        .as_ref()
        .is_some_and(|status| status.online_count() > 0)
    {
        "bg-live"
    } else {
        "bg-faint"
    };
    let total_servers = current.as_ref().map_or(0, |status| status.servers.len());
    let nothing_online = current
        .as_ref()
        .is_some_and(|status| status.online_count() == 0);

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
                        "Press Join now and Steam starts Arma Reforger and connects you. You need the game on Steam."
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
                        span { "{updated}" }
                        button {
                            r#type: "button",
                            onclick: move |_| poller.restart(),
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
                        placeholder: "Server or scenario",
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
                        onclick: move |_| poller.restart(),
                        class: "inline-flex min-h-11 cursor-pointer items-center px-3.5 text-[13px] font-bold uppercase tracking-[.14em] text-ink",
                        "Retry"
                    }
                }
            }

            if current.is_some() {
                p {
                    role: "status",
                    class: "text-[13px] font-semibold uppercase tracking-[.2em] text-faint",
                    "Showing {rows.len()} of {total_servers} servers"
                }
            }

            if current.is_none() && failed == 0 {
                LoadingRows {}
            } else if current.is_none() {
                div { class: "{NOTICE} items-start",
                    p { class: "flex items-center gap-2.5 text-lg font-semibold",
                        span { class: "text-alert", {Icon::Warning.render(20)} }
                        "Can't reach the server list"
                    }
                    p { class: "text-[15px] text-muted",
                        "The status service didn't answer, so the page can't show who's online. The game servers may still be up. Trying again in 30 s."
                    }
                    button {
                        r#type: "button",
                        onclick: move |_| poller.restart(),
                        class: "button-secondary mt-1 min-h-11 px-[18px]",
                        "Retry now"
                    }
                }
            } else if nothing_online {
                div { class: NOTICE,
                    p { class: "text-lg font-semibold", "No servers are up right now." }
                    p { class: "text-[15px] text-muted", "Check back later." }
                }
            } else if rows.is_empty() {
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
            } else {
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

/// Placeholder rows while the first read is in flight.
#[component]
fn LoadingRows() -> Element {
    rsx! {
        div { class: "flex flex-col gap-3 rounded-xs border border-line p-5",
            p { role: "status", class: "text-[15px] text-muted", "Loading servers" }
            for bar_width in ["42%", "34%", "48%"] {
                div {
                    key: "{bar_width}",
                    "aria-hidden": "true",
                    class: "flex h-16 items-center gap-4 rounded-xs border border-line bg-surface px-5",
                    span { class: "size-2.5 flex-none rounded-full bg-line" }
                    span { class: "h-3 bg-raised", style: "width: {bar_width}" }
                    span { class: "ml-auto h-9 w-30 rounded-xs bg-raised" }
                }
            }
        }
    }
}

/// One server: status, players, address with a copy button, and Join now.
/// Joining opens a panel under the row with the fallbacks.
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

    let status_tone = if !server.online {
        "text-faint"
    } else if server.is_full() {
        "text-ink"
    } else {
        "text-live"
    };
    let dot_tone = if !server.online {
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
    let players_text = if server.online {
        format!("{} / {}", server.players, server.max_players)
    } else {
        "No reply".to_string()
    };
    let players_tone = if server.online {
        "text-ink"
    } else {
        "text-faint"
    };
    let addons_text = if server.addon_count == 1 {
        "1 add-on".to_string()
    } else {
        format!("{} add-ons", server.addon_count)
    };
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
            aria_label: "{server.name}",
            class: "rounded-xs border border-line bg-surface text-base leading-normal",
            div { class: "flex flex-wrap items-center gap-x-5 gap-y-3.5 px-5 py-4",
                div { class: "flex min-w-0 flex-[999_1_300px] flex-col gap-1",
                    div { class: "flex flex-wrap items-center gap-x-2.5 gap-y-1.5",
                        span {
                            "aria-hidden": "true",
                            class: "size-2.5 flex-none rounded-full border-2 {dot_tone}",
                        }
                        h3 { class: "text-[19px] font-semibold leading-[1.3] tracking-[.02em] wrap-anywhere",
                            "{server.name}"
                        }
                        if server.needs_password {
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
                        span { "{server.scenario}" }
                        span { "{addons_text}" }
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
                    span { class: "whitespace-nowrap font-mono text-sm text-muted", "{server.address}" }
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
                div { class: "flex flex-[1_0_160px]",
                    if server.can_join() {
                        a {
                            href: server.steam_join_url(),
                            onclick: move |_| launching.set(true),
                            aria_label: "Join {server.name}",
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
                            "If Steam asks, allow the launch options. They carry this server's address, so the game connects you to {server.name}."
                        }
                        if server.needs_password {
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
