//! Mil Slop Website - Home
//! ===========================
//!
//! The landing page and server list.

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::layout::PageHead;
use crate::servers::ServerBrowser;

const STORM_PAINTING: Asset = asset!("/assets/art/storm.jpg", AssetOptions::image().with_jpg());

/// Scrolls to the element whose id is sent in. The browser only scrolls to an
/// address's fragment if the element exists at load, and Home renders later.
const SCROLL_TO_SECTION_SCRIPT: &str = r#"
const id = await dioxus.recv();
await new Promise((resolve) => requestAnimationFrame(resolve));
document.getElementById(id)?.scrollIntoView();
return true;
"#;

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
        PageHead {
            title: "Mil Slop | Arma Reforger servers",
            description: "Arma Reforger servers running Mil Slop: landing ships, boats that flood, smoke in any color. Find a server and join via Steam.",
        }
        section {
            aria_labelledby: "hero-title",
            class: "flex flex-col items-center gap-5 px-6 pt-[clamp(56px,7vw,112px)] pb-[clamp(36px,4vw,56px)] text-center",
            h1 {
                id: "hero-title",
                class: "pl-[.12em] text-[length:clamp(56px,12.5vw,168px)] font-bold uppercase leading-[.95] tracking-[.12em]",
                "Mil Slop"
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
        ServerBrowser { open: section }
    }
}
