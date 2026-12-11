//! Mil Slop Website - Entry
//! ===========================
//!
//! The Mil Slop website: a client-side Dioxus app published to GitHub Pages.
//! Home carries the live server browser, Systems lists the add-ons the servers
//! run, and About covers joining, credits and links.
//!
//! Styling is Tailwind v4. `dx` compiles `tailwind.css` at the crate root into
//! `assets/tailwind.css` on every build, and the theme tokens live there.
//!
//! `index.html` is the page shell. The stylesheet, fonts and meta tags are in
//! it rather than added by the app, so the page is styled from its first paint
//! and link previews can read it.

mod about;
mod home;
mod layout;
mod servers;
mod systems;

use dioxus::prelude::*;

use about::About;
use home::Home;
use layout::{NotFound, SiteLayout};
use systems::Systems;

/// Arma Reforger's Steam app ID, used by the join link.
const REFORGER_STEAM_APP_ID: u32 = 1874880;
const STEAM_STORE_URL: &str = "https://store.steampowered.com/app/1874880/";

/// Community links. A link left as `None` is hidden everywhere it would appear.
const DISCORD_INVITE_URL: Option<&str> = None;
const WORKSHOP_AUTHOR_URL: Option<&str> = None;
const CONTACT_URL: Option<&str> = None;

// Linked from the page shell by dx, so the app never references it.
const _: Asset = asset!(
    "/assets/tailwind.css",
    AssetOptions::css().with_static_head(true)
);
const FAVICON: Asset = asset!("/assets/favicon.svg");
/// Element id of the server browser on Home. `/#servers` links straight to it.
const SERVER_LIST_ID: &str = "servers";

#[derive(Clone, Debug, PartialEq, Routable)]
#[rustfmt::skip]
enum Route {
    #[layout(SiteLayout)]
        #[route("/#:section")]
        Home { section: String },
        #[route("/systems")]
        Systems {},
        #[route("/about")]
        About {},
        #[route("/:..segments")]
        NotFound { segments: Vec<String> },
}

impl Route {
    fn home() -> Self {
        Route::Home {
            section: String::new(),
        }
    }

    /// Home, scrolled to the server browser.
    fn server_list() -> Self {
        Route::Home {
            section: SERVER_LIST_ID.to_string(),
        }
    }
}

fn main() {
    dioxus::launch(App);
}

#[component]
fn App() -> Element {
    rsx! {
        document::Link { rel: "icon", href: FAVICON }
        Router::<Route> {}
    }
}
