//! Mil Slop Website - About
//! ===========================
//!
//! What Mil Slop is, how joining works, who the add-ons build on, and the
//! community links.

use dioxus::prelude::*;

use crate::layout::Icon;
use crate::{CONTACT_URL, DISCORD_INVITE_URL, Route, STEAM_STORE_URL, WORKSHOP_AUTHOR_URL};

const LOW_GRAVITY_PAINTING: Asset = asset!(
    "/assets/art/low-gravity.jpg",
    AssetOptions::image().with_jpg()
);

const INLINE_LINK: &str =
    "text-ink underline decoration-edge underline-offset-[3px] hover:decoration-ink";
const STEP_LABEL: &str =
    "flex-[0_0_140px] text-[13px] font-bold uppercase leading-[1.9] tracking-[.18em] text-faint";
const STEP_TEXT: &str = "min-w-0 flex-[1_1_320px]";
const STEP: &str = "flex flex-wrap gap-x-6 gap-y-1 border-b border-line py-4";
const LINK_ROW: &str =
    "flex min-h-[60px] items-center justify-between gap-4 text-ink no-underline hover:text-signal";

#[component]
pub fn About() -> Element {
    rsx! {
        document::Title { "About | Mil Slop" }
        section {
            aria_labelledby: "about-title",
            class: "mx-auto flex max-w-[1248px] flex-col gap-4 px-6 pt-[clamp(48px,5vw,72px)] pb-12",
            p { class: "eyebrow", "About" }
            h1 {
                id: "about-title",
                class: "text-[length:clamp(38px,4.6vw,64px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                "About Mil Slop"
            }
            p { class: "mt-2 max-w-[62ch] text-[length:clamp(18px,1.6vw,21px)] leading-[1.55] text-lede",
                "Mil Slop is a set of Arma Reforger add-ons and the servers that run them. Landing ships you can walk around while they sail. Fishing boats that flood and sink. Smoke, flares and mortar shells in any color. Low-gravity zones, drift cars and a rainbow wall at the edge of the map."
            }
        }
        figure {
            img {
                src: LOW_GRAVITY_PAINTING,
                alt: "Painting of a rotting fishing boat and an army jeep hovering over a coastal meadow, their shadows on the grass below.",
                width: "1600",
                height: "900",
                class: "block h-[clamp(220px,34vw,520px)] w-full object-cover object-[50%_40%]",
            }
            figcaption { class: "mx-auto max-w-[1248px] px-6 pt-3 text-[13px] font-semibold uppercase tracking-[.18em] text-faint",
                "Localized Low Gravity"
            }
        }
        div { class: "mx-auto flex max-w-[1248px] flex-wrap items-start gap-x-16 gap-y-14 px-6 pt-18 pb-24",
            div { class: "flex min-w-0 flex-[999_1_560px] flex-col gap-16",
                section {
                    aria_labelledby: "joining-title",
                    class: "flex flex-col gap-4",
                    h2 { id: "joining-title", class: "section-title", "Joining a server" }
                    ul { class: "border-t border-line",
                        li { class: STEP,
                            span { class: STEP_LABEL, "You need" }
                            span { class: STEP_TEXT,
                                "Arma Reforger on Steam, on PC. "
                                a { href: STEAM_STORE_URL, class: INLINE_LINK, "Get it on Steam" }
                            }
                        }
                        li { class: STEP,
                            span { class: STEP_LABEL, "Pick" }
                            span { class: STEP_TEXT,
                                "Find a server in the "
                                Link {
                                    to: Route::server_list(),
                                    class: INLINE_LINK,
                                    "list on the home page"
                                }
                                " and press Join now on any server that isn't full."
                            }
                        }
                        li { class: STEP,
                            span { class: STEP_LABEL, "Allow" }
                            span { class: STEP_TEXT,
                                "Steam starts the game. If it asks about launch options, allow them: they carry the server's address."
                            }
                        }
                        li { class: STEP,
                            span { class: STEP_LABEL, "Nothing opened" }
                            span { class: STEP_TEXT,
                                "Copy the address from the server's row and paste it into Direct Join in the game's server browser."
                            }
                        }
                    }
                }
                section {
                    aria_labelledby: "credits-title",
                    class: "flex flex-col gap-4",
                    h2 { id: "credits-title", class: "section-title", "Credits" }
                    p { class: "max-w-[66ch] text-muted",
                        "Some add-ons build on other people's work, including HMAS Adelaide by Worst Case Scenario, Cessna 172 by zboq0, The Duckmobile by CypherStalker, Arma 2's fishing boat by Bohemia Interactive, TornadoAndEarthquake by Zwanidinho, Dieselpunk Compass by ChickenHatMan and 5 Different Flag Assets by Incg5764. Each add-on's Workshop page carries its full credits and licenses. "
                        Link { to: Route::Systems {}, class: INLINE_LINK, "See every add-on" }
                        "."
                    }
                }
            }
            aside {
                aria_labelledby: "links-title",
                class: "flex min-w-0 flex-[1_1_300px] flex-col gap-3",
                h2 {
                    id: "links-title",
                    class: "text-[15px] font-bold uppercase tracking-[.18em] text-muted",
                    "Links"
                }
                ul { class: "border-t border-line",
                    if let Some(url) = DISCORD_INVITE_URL {
                        li { class: "border-b border-line",
                            ExternalLinkRow {
                                href: url,
                                title: "Discord",
                                detail: "Community chat",
                            }
                        }
                    }
                    if let Some(url) = WORKSHOP_AUTHOR_URL {
                        li { class: "border-b border-line",
                            ExternalLinkRow {
                                href: url,
                                title: "Reforger Workshop",
                                detail: "Every Mil Slop add-on",
                            }
                        }
                    }
                    li { class: "border-b border-line",
                        ExternalLinkRow {
                            href: STEAM_STORE_URL,
                            title: "Arma Reforger on Steam",
                            detail: "store.steampowered.com",
                        }
                    }
                    li { class: "border-b border-line",
                        Link { to: Route::server_list(), class: LINK_ROW,
                            LinkRowText {
                                title: "Server status",
                                detail: "Live list on this site",
                            }
                            {Icon::ArrowRight.render(18)}
                        }
                    }
                    if let Some(url) = CONTACT_URL {
                        li { class: "border-b border-line",
                            ExternalLinkRow { href: url, title: "Contact", detail: url }
                        }
                    }
                }
            }
        }
    }
}

#[component]
fn ExternalLinkRow(href: &'static str, title: &'static str, detail: &'static str) -> Element {
    rsx! {
        a { href, class: LINK_ROW,
            LinkRowText { title, detail }
            {Icon::ArrowUpRight.render(18)}
        }
    }
}

#[component]
fn LinkRowText(title: &'static str, detail: &'static str) -> Element {
    rsx! {
        span { class: "flex flex-col leading-[1.35]",
            span { class: "text-[17px] font-semibold", "{title}" }
            span { class: "font-mono text-[13px] text-faint", "{detail}" }
        }
    }
}
