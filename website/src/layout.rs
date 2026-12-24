//! Mil Slop Website - Layout
//! ===========================
//!
//! The frame around every page: the header with the main navigation, the
//! routed page, and the footer. Also holds the parts several pages share: the
//! icon set and the page for unknown addresses.

use dioxus::html::input_data::MouseButton;
use dioxus::prelude::*;

use crate::{
    DISCORD_INVITE_URL, Route, SERVER_LIST_ID, SOCIAL_LINKS, STEAM_STORE_URL, WORKSHOP_AUTHOR_URL,
};

const FOOTER_HEADING: &str = "mb-1 text-xs font-bold uppercase tracking-[.18em] text-faint";
const FOOTER_LINK: &str = "inline-flex min-h-11 items-center text-ink no-underline hover:underline";
const BROWSE_SERVERS_BUTTON: &str = "button-primary min-h-11 gap-2 px-[18px] text-sm";
const SOCIAL_PILL: &str = "inline-flex min-h-11 items-center rounded-xs border border-line px-4 text-[13px] font-bold uppercase tracking-[.14em] text-ink no-underline";

#[component]
pub fn SiteLayout() -> Element {
    rsx! {
        div { class: "flex min-h-screen flex-col bg-ground font-sans text-[17px] leading-[1.6] text-ink",
            SiteHeader {}
            main { class: "flex-1", Outlet::<Route> {} }
            SiteFooter {}
        }
    }
}

#[component]
fn SiteHeader() -> Element {
    let route = use_route::<Route>();
    let is_home = matches!(route, Route::Home { .. });
    let navigator = navigator();

    rsx! {
        header { class: "border-b border-line",
            div { class: "mx-auto flex max-w-[1248px] flex-wrap items-center justify-between gap-x-6 gap-y-2 px-6 py-3",
                Link {
                    to: Route::home(),
                    class: "inline-flex min-h-11 items-center text-[19px] font-bold uppercase tracking-[.24em] text-ink no-underline",
                    "Mil Slop"
                }
                nav {
                    aria_label: "Main",
                    class: "ml-auto flex flex-wrap items-center gap-1",
                    NavLink {
                        to: Route::Systems {},
                        label: "Systems",
                        is_current: route == Route::Systems {},
                    }
                    NavLink {
                        to: Route::Arenas {},
                        label: "Arenas",
                        is_current: route == Route::Arenas {},
                    }
                }
                // One element on every page keeps focus across the route change.
                // On Home the browser follows the fragment, which also scrolls
                // when the address already ends in #servers.
                a {
                    href: "/#{SERVER_LIST_ID}",
                    class: BROWSE_SERVERS_BUTTON,
                    onclick: move |event: MouseEvent| {
                        let is_plain_click = event.modifiers().is_empty()
                            && event.trigger_button() == Some(MouseButton::Primary);
                        if is_home || !is_plain_click {
                            return;
                        }
                        event.prevent_default();
                        navigator.push(Route::server_list());
                    },
                    "Browse servers"
                    {Icon::ArrowRight.render(16)}
                }
            }
        }
    }
}

/// A header link. The current page gets full-strength text and an amber rule.
/// `Link` marks it as the current page for screen readers.
#[component]
fn NavLink(to: Route, label: &'static str, is_current: bool) -> Element {
    let tone = if is_current {
        "text-ink after:bg-signal"
    } else {
        "text-muted hover:text-ink after:bg-transparent"
    };

    rsx! {
        Link {
            to,
            class: "relative inline-flex min-h-11 items-center px-3 text-sm font-semibold uppercase tracking-[.16em] no-underline after:absolute after:inset-x-3 after:bottom-1.5 after:h-0.5 {tone}",
            "{label}"
        }
    }
}

#[component]
fn SiteFooter() -> Element {
    // Placeholders aren't links, so it's a landmark only once one is.
    let has_social_link = SOCIAL_LINKS.iter().any(|(_, address)| address.is_some());

    rsx! {
        footer { class: "border-t border-line text-[15px] text-muted",
            div { class: "mx-auto flex max-w-[1248px] flex-col gap-8 px-6 pt-12 pb-10",
                div { class: "flex flex-wrap justify-between gap-x-16 gap-y-8",
                    div {
                        role: has_social_link.then_some("navigation"),
                        aria_label: has_social_link.then_some("Social"),
                        class: "flex flex-[1_1_280px] flex-col",
                        p { class: "mb-2 text-xs font-bold uppercase tracking-[.18em] text-faint",
                            "Social"
                        }
                        div { class: "flex flex-wrap gap-2",
                            for (name, address) in SOCIAL_LINKS {
                                if let Some(address) = address {
                                    a {
                                        key: "{name}",
                                        href: address,
                                        class: "{SOCIAL_PILL} hover:bg-raised",
                                        "{name}"
                                    }
                                } else {
                                    span { key: "{name}", class: SOCIAL_PILL, "{name}" }
                                }
                            }
                        }
                    }
                    div { class: "flex flex-wrap gap-x-10 gap-y-6",
                        nav { aria_label: "Site", class: "flex flex-col",
                            p { class: FOOTER_HEADING, "Site" }
                            Link { to: Route::home(), class: FOOTER_LINK, "Home" }
                            Link { to: Route::Systems {}, class: FOOTER_LINK, "Systems" }
                            Link { to: Route::Arenas {}, class: FOOTER_LINK, "Arenas" }
                        }
                        div { class: "flex flex-col",
                            p { class: FOOTER_HEADING, "Elsewhere" }
                            if let Some(url) = DISCORD_INVITE_URL {
                                a { href: url, class: FOOTER_LINK, "Discord" }
                            }
                            if let Some(url) = WORKSHOP_AUTHOR_URL {
                                a { href: url, class: FOOTER_LINK, "Reforger Workshop" }
                            }
                            a { href: STEAM_STORE_URL, class: FOOTER_LINK, "Arma Reforger on Steam" }
                        }
                    }
                }
                p { class: "border-t border-line pt-5 text-[13px] text-faint",
                    "Mil Slop is a fan project, not affiliated with or endorsed by Bohemia Interactive. Arma Reforger is a trademark of Bohemia Interactive a.s."
                }
            }
        }
    }
}

/// The round buttons on and beside pictures.
pub const ROUND_BUTTON: &str = "inline-flex size-11 cursor-pointer items-center justify-center rounded-full border border-edge bg-ground/80 text-ink hover:bg-raised";

/// A drag this many pixels sideways turns to the next picture.
const SWIPE_PX: f64 = 40.0;

/// The index `by` places on in a list of `count`, wrapping at either end.
pub fn stepped(index: usize, by: isize, count: usize) -> usize {
    (index as isize + by).rem_euclid(count as isize) as usize
}

/// The step a left or right arrow key asks for.
pub fn arrow_step(event: &KeyboardEvent) -> Option<isize> {
    match event.key() {
        Key::ArrowLeft => Some(-1),
        Key::ArrowRight => Some(1),
        _ => None,
    }
}

/// The button that steps back or on, by -1 or 1. `noun` is what it steps
/// through, for screen readers.
#[component]
pub fn StepButton(by: isize, noun: &'static str, onstep: EventHandler<isize>) -> Element {
    let (label, icon) = if by < 0 {
        ("Previous", Icon::ArrowLeft)
    } else {
        ("Next", Icon::ArrowRight)
    };
    rsx! {
        button {
            r#type: "button",
            aria_label: "{label} {noun}",
            class: ROUND_BUTTON,
            onclick: move |_| onstep.call(by),
            {icon.render(18)}
        }
    }
}

/// Holds a picture that a sideways swipe steps on from.
#[component]
pub fn SwipeArea(
    #[props(default)] class: &'static str,
    onstep: EventHandler<isize>,
    children: Element,
) -> Element {
    let mut drag_start = use_signal(|| None::<f64>);
    rsx! {
        div {
            class: "touch-pan-y select-none {class}",
            onpointerdown: move |event: PointerEvent| drag_start.set(Some(event.client_coordinates().x)),
            onpointerup: move |event: PointerEvent| {
                if let Some(start) = drag_start.take() {
                    let moved = event.client_coordinates().x - start;
                    if moved.abs() > SWIPE_PX {
                        onstep.call(if moved < 0.0 { 1 } else { -1 });
                    }
                }
            },
            onpointercancel: move |_| drag_start.set(None),
            {children}
        }
    }
}

/// The picture link previews show for every page.
const SHARE_IMAGE: Asset = asset!(
    "/assets/arenas/mil-slop.jpg",
    AssetOptions::image()
        .with_size(ImageSize::Manual {
            width: 1200,
            height: 675
        })
        .with_jpg()
);

/// A page's title and the text and picture search results and link previews
/// show for it.
#[component]
pub fn PageHead(title: &'static str, description: &'static str) -> Element {
    rsx! {
        document::Title { "{title}" }
        document::Meta { name: "description", content: description }
        document::Meta { property: "og:title", content: title }
        document::Meta { property: "og:description", content: description }
        // Link previews only load a full address.
        document::Meta { property: "og:image", content: "https://milslop.com{SHARE_IMAGE}" }
    }
}

/// Shown for any address the router doesn't know.
#[component]
pub fn NotFound(segments: Vec<String>) -> Element {
    rsx! {
        document::Title { "Not found | Mil Slop" }
        section { class: "mx-auto flex max-w-[1248px] flex-col items-start gap-4 px-6 py-24",
            p { class: "eyebrow", "Not found" }
            h1 { class: "text-[length:clamp(32px,4vw,52px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                "Nothing here"
            }
            p { class: "text-muted", "That page doesn't exist. The server list is on the home page." }
            Link {
                to: Route::home(),
                class: "button-primary mt-2 min-h-[52px] px-[26px]",
                "Go home"
                {Icon::ArrowRight.render(18)}
            }
        }
    }
}

/// The stroke icons the site uses, drawn inline so they take the text color.
#[derive(Clone, Copy, PartialEq)]
pub enum Icon {
    ArrowLeft,
    ArrowRight,
    ArrowUpRight,
    Copy,
    Check,
    Lock,
    Close,
    Play,
}

impl Icon {
    /// Draws the icon as a square `size` pixels wide, hidden from screen
    /// readers. The control holding it carries the accessible name.
    pub fn render(self, size: u32) -> Element {
        let (paths, stroke_width): (&[&str], &str) = match self {
            Icon::ArrowLeft => (&["M19 12H6M12 6l-6 6 6 6"], "2.5"),
            Icon::ArrowRight => (&["M5 12h13M12 6l6 6-6 6"], "2.5"),
            Icon::ArrowUpRight => (&["M7 17L17 7M9 7h8v8"], "2.5"),
            Icon::Copy => (&["M9 9h11v11H9z", "M5 15V5a1 1 0 0 1 1-1h10"], "2"),
            Icon::Check => (&["M5 12l5 5 9-10"], "2.5"),
            Icon::Lock => (&["M5 11h14v9H5z", "M8 11V8a4 4 0 0 1 8 0v3"], "2.5"),
            Icon::Close => (&["M6 6l12 12M18 6L6 18"], "2.5"),
            Icon::Play => (&["M9 6l9 6-9 6z"], "2.5"),
        };

        rsx! {
            svg {
                width: "{size}",
                height: "{size}",
                view_box: "0 0 24 24",
                fill: "none",
                stroke: "currentColor",
                stroke_width,
                stroke_linecap: "square",
                class: "flex-none",
                "aria-hidden": "true",
                for path_data in paths {
                    path { d: *path_data }
                }
            }
        }
    }
}
