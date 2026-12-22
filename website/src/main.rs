//! Mil Slop Website - Entry
//! ===========================
//!
//! The Mil Slop website: a Dioxus app pre-rendered to static pages for GitHub
//! Pages. The server build runs only while `dx build --ssg` renders them.
//!
//! Styling is Tailwind v4. `dx` compiles `tailwind.css` at the crate root into
//! `assets/tailwind.css` on every build, and the theme tokens live there.
//!
//! `index.html` is the page shell. The stylesheet, fonts and site-wide meta
//! tags are in it rather than added by the app, so the page is styled from its
//! first paint. Each page adds its own title and description with `PageHead`.

mod arenas;
mod home;
mod layout;
mod servers;
mod systems;

use dioxus::prelude::*;

use arenas::Arenas;
use home::Home;
use layout::{NotFound, SiteLayout};
use systems::Systems;

/// Arma Reforger's Steam app ID, used by the join link.
const REFORGER_STEAM_APP_ID: u32 = 1874880;
const STEAM_STORE_URL: &str = "https://store.steampowered.com/app/1874880/";

/// Community links. A link left as `None` is hidden everywhere it would appear.
const DISCORD_INVITE_URL: Option<&str> = None;
const WORKSHOP_AUTHOR_URL: Option<&str> = None;

/// Footer social accounts as name and address. A `None` address shows the
/// name without a link.
const SOCIAL_LINKS: [(&str, Option<&str>); 6] = [
    ("GitHub", None),
    ("Instagram", Some("https://www.instagram.com/milslop_official/")),
    ("Reddit profile", Some("https://old.reddit.com/user/milslop/")),
    ("r/milslop", Some("https://www.reddit.com/r/milslop/")),
    ("YouTube", Some("https://www.youtube.com/@milslop")),
    ("X", Some("https://x.com/milslop_gaming")),
];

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
        // Pages serves each page from its folder, at the address with the slash.
        #[route("/systems/")]
        Systems {},
        #[redirect("/about", || Route::Arenas {})]
        #[route("/arenas/")]
        Arenas {},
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
    dioxus::LaunchBuilder::new()
        .with_cfg(server_only! {
            ServeConfig::builder().incremental(
                dioxus::server::IncrementalRendererConfig::new()
                    .static_dir(std::env::current_exe().unwrap().parent().unwrap().join("public"))
                    .clear_cache(false),
            )
        })
        .launch(App);
}

/// The pages `dx build --ssg` renders to HTML.
#[server(endpoint = "static_routes")]
async fn static_routes() -> ServerFnResult<Vec<String>> {
    Ok(Route::static_routes()
        .iter()
        .map(ToString::to_string)
        .collect())
}

#[component]
fn App() -> Element {
    servers::use_server_list();
    rsx! {
        document::Link { rel: "icon", href: FAVICON }
        Router::<Route> {}
    }
}
