//! Mil Slop Website - Layout
//! ===========================
//!
//! The frame around every page: the header with the main navigation, the
//! routed page, and the footer. Also holds the parts several pages share: the
//! icon set and the page for unknown addresses.

use dioxus::prelude::*;

use crate::{DISCORD_INVITE_URL, Route, STEAM_STORE_URL, WORKSHOP_AUTHOR_URL};

const FOOTER_HEADING: &str = "mb-1 text-xs font-bold uppercase tracking-[.18em] text-faint";
const FOOTER_LINK: &str = "inline-flex min-h-11 items-center text-ink no-underline hover:underline";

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

    rsx! {
        header { class: "border-b border-line",
            div { class: "mx-auto flex max-w-[1248px] flex-wrap items-center justify-between gap-x-6 gap-y-2 px-6 py-3",
                Link {
                    to: Route::home(),
                    class: "inline-flex min-h-11 items-center text-[19px] font-bold uppercase tracking-[.24em] text-ink no-underline",
                    aria_current: matches!(route, Route::Home { .. }).then_some("page"),
                    "Mil Slop"
                }
                nav {
                    aria_label: "Main",
                    class: "flex flex-wrap items-center gap-1",
                    NavLink {
                        to: Route::Systems {},
                        label: "Systems",
                        is_current: route == Route::Systems {},
                    }
                    NavLink {
                        to: Route::About {},
                        label: "About",
                        is_current: route == Route::About {},
                    }
                }
            }
        }
    }
}

/// A header link. The current page gets full-strength text and an amber rule.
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
            aria_current: is_current.then_some("page"),
            "{label}"
        }
    }
}

#[component]
fn SiteFooter() -> Element {
    rsx! {
        footer { class: "border-t border-line text-[15px] text-muted",
            div { class: "mx-auto flex max-w-[1248px] flex-col gap-8 px-6 pt-12 pb-10",
                div { class: "flex flex-wrap justify-between gap-x-16 gap-y-8",
                    div { class: "flex flex-[1_1_280px] flex-col gap-1.5",
                        p { class: "text-lg font-bold uppercase tracking-[.24em] text-ink",
                            "Mil Slop"
                        }
                        p { "Arma Reforger add-ons and the servers that run them." }
                    }
                    div { class: "flex flex-wrap gap-x-10 gap-y-6",
                        nav { aria_label: "Site", class: "flex flex-col",
                            p { class: FOOTER_HEADING, "Site" }
                            Link { to: Route::home(), class: FOOTER_LINK, "Home" }
                            Link { to: Route::Systems {}, class: FOOTER_LINK, "Systems" }
                            Link { to: Route::About {}, class: FOOTER_LINK, "About" }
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
    ArrowRight,
    ArrowUpRight,
    Refresh,
    Copy,
    Check,
    Lock,
    Close,
    Warning,
}

impl Icon {
    /// Draws the icon as a square `size` pixels wide, hidden from screen
    /// readers. The control holding it carries the accessible name.
    pub fn render(self, size: u32) -> Element {
        let (paths, stroke_width): (&[&str], &str) = match self {
            Icon::ArrowRight => (&["M5 12h13M12 6l6 6-6 6"], "2.5"),
            Icon::ArrowUpRight => (&["M7 17L17 7M9 7h8v8"], "2.5"),
            Icon::Refresh => (&["M20 11a8 8 0 1 0-2.3 5.7M20 4v7h-7"], "2.5"),
            Icon::Copy => (&["M9 9h11v11H9z", "M5 15V5a1 1 0 0 1 1-1h10"], "2"),
            Icon::Check => (&["M5 12l5 5 9-10"], "2.5"),
            Icon::Lock => (&["M5 11h14v9H5z", "M8 11V8a4 4 0 0 1 8 0v3"], "2.5"),
            Icon::Close => (&["M6 6l12 12M18 6L6 18"], "2.5"),
            Icon::Warning => (&["M12 4l9 16H3z", "M12 10v4M12 17v.5"], "2.5"),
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
