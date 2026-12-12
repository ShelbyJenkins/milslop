//! Mil Slop Website - Home
//! ===========================
//!
//! The landing page: what the servers are, the live server browser, and a few
//! add-on cards with a way through to Systems.

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::Icon;
use crate::servers::ServerBrowser;
use crate::systems::Addon;
use crate::{Route, SERVER_LIST_ID};

const STORM_PAINTING: Asset = asset!("/assets/art/storm.jpg", AssetOptions::image().with_jpg());

/// Scrolls to the element whose id is sent in. The browser only scrolls to an
/// address's fragment if the element exists at load, and Home renders later.
const SCROLL_TO_SECTION_SCRIPT: &str = r#"
const id = await dioxus.recv();
await new Promise((resolve) => requestAnimationFrame(resolve));
document.getElementById(id)?.scrollIntoView();
return true;
"#;

const HEADLINE_FEATURES: [&str; 4] = ["Landing ships", "Flooding", "Colored smoke", "Low gravity"];

/// `section` is the address's fragment: the id of the part of the page to
/// show, or empty for the top.
#[component]
pub fn Home(section: String) -> Element {
    use_effect(use_reactive!(|section| {
        if section.is_empty() {
            return;
        }
        spawn(async move {
            let scroll = document::eval(SCROLL_TO_SECTION_SCRIPT);
            if let Err(error) = scroll.send(&section) {
                warn!("couldn't scroll to #{section}: {error:?}");
                return;
            }
            if let Err(error) = scroll.join::<bool>().await {
                warn!("couldn't scroll to #{section}: {error:?}");
            }
        });
    }));

    rsx! {
        document::Title { "Mil Slop | Arma Reforger servers" }
        section {
            aria_labelledby: "hero-title",
            class: "flex flex-col items-center gap-5 px-6 pt-[clamp(56px,7vw,112px)] pb-[clamp(36px,4vw,56px)] text-center",
            p { class: "eyebrow", "Arma Reforger servers" }
            h1 {
                id: "hero-title",
                class: "pl-[.12em] text-[length:clamp(56px,12.5vw,168px)] font-bold uppercase leading-[.95] tracking-[.12em]",
                "Mil Slop"
            }
            p { class: "max-w-[36ch] text-balance text-[length:clamp(19px,2vw,25px)] leading-[1.45] tracking-[.02em] text-lede",
                "Landing ships with working flight decks, boats that flood, smoke in any color you pick. Find a server and press Join."
            }
            div { class: "mt-3 flex flex-wrap justify-center gap-3",
                a {
                    href: "#{SERVER_LIST_ID}",
                    class: "button-primary min-h-[52px] px-[26px]",
                    "Browse servers"
                    {Icon::ArrowRight.render(18)}
                }
                Link {
                    to: Route::About {},
                    class: "button-secondary min-h-[52px] px-[26px] text-[15px] tracking-[.14em]",
                    "How joining works"
                }
            }
        }
        figure {
            img {
                src: STORM_PAINTING,
                alt: "Painting of a battered fishing boat climbing a storm wave at night, its mast lamp lit and a lighthouse on the shore behind it.",
                width: "1600",
                height: "900",
                class: "block h-[clamp(240px,40vw,620px)] w-full object-cover object-[50%_55%]",
            }
        }
        div { class: "mx-auto flex max-w-[1248px] flex-col items-center gap-4.5 px-6 pt-8",
            ul {
                aria_label: "On the servers",
                class: "grid w-full grid-cols-[repeat(auto-fit,minmax(min(150px,100%),1fr))] gap-x-6 gap-y-3 text-center",
                for feature in HEADLINE_FEATURES {
                    li {
                        key: "{feature}",
                        class: "text-[length:clamp(15px,1.4vw,20px)] font-bold uppercase tracking-[.2em] text-muted",
                        "{feature}"
                    }
                }
            }
            p { class: "text-base tracking-[.14em] text-faint", "Mostly seaworthy." }
        }
        ServerBrowser {}
        section {
            aria_labelledby: "running-title",
            class: "mx-auto flex max-w-[1248px] flex-col gap-7 px-6 pt-[clamp(64px,8vw,112px)] pb-[clamp(80px,9vw,128px)]",
            div { class: "flex flex-col gap-2",
                p { class: "eyebrow", "Systems" }
                h2 { id: "running-title", class: "section-title", "What's running" }
            }
            ul { class: "grid grid-cols-[repeat(auto-fit,minmax(min(340px,100%),1fr))] gap-x-6 gap-y-8",
                for addon in Addon::home_picks() {
                    {addon.card()}
                }
            }
            Link {
                to: Route::Systems {},
                class: "inline-flex min-h-11 items-center gap-2 self-start text-sm font-bold uppercase tracking-[.16em] text-ink no-underline hover:underline",
                "All systems"
                {Icon::ArrowRight.render(16)}
            }
        }
    }
}
