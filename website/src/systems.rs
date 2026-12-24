//! Mil Slop Website - Systems
//! ===========================
//!
//! The add-ons the servers run, grouped the way players meet them: the add-ons
//! that show up in play, and the building blocks that other add-ons and
//! scenarios use. The development tools follow.
//!
//! Card art is each add-on's Workshop cover, resized for cards at build time.

use dioxus::prelude::*;

use crate::layout::{Icon, PageHead};

const REPOSITORY_URL: &str = "https://github.com/ShelbyJenkins/milslop";

/// Cards are at most about 600 CSS pixels wide, so 960 covers 1.5x screens.
const CARD_ART: AssetOptions = AssetOptions::image()
    .with_size(ImageSize::Manual {
        width: 960,
        height: 540,
    })
    .with_jpg()
    .into_asset_options();

/// An add-on with Workshop art, shown as a card.
struct Addon {
    name: &'static str,
    summary: &'static str,
    /// Its folder in the repository's `enfusion_addons`.
    folder: &'static str,
    workshop_id: &'static str,
    cover: Asset,
    cover_alt: &'static str,
}

static IN_PLAY: [Addon; 12] = [
    Addon {
        name: "HMAS Adelaide",
        summary: "A landing ship with a working flight deck, well dock and anchors.",
        folder: "Adelaide",
        workshop_id: "ADE1A1DE00000002",
        cover: asset!("/assets/art/adelaide.jpg", CARD_ART),
        cover_alt: "HMAS Adelaide cover: helicopters, armored cars and a Cessna parked on the landing ship's flight deck at sea.",
    },
    Addon {
        name: "Montique",
        summary: "A fishing boat with a wheelhouse you can walk through.",
        folder: "Montique",
        workshop_id: "ADE1A1DE00000005",
        cover: asset!("/assets/art/montique.jpg", CARD_ART),
        cover_alt: "Montique cover: a grey fishing boat with a tall mast on a dark blue sea.",
    },
    Addon {
        name: "Armed Cessna",
        summary: "One unarmed and four armed Cessna 172s.",
        folder: "ArmedCessna",
        workshop_id: "C87DEAA4AA32FF94",
        cover: asset!("/assets/art/armed-cessna.jpg", CARD_ART),
        cover_alt: "Red and white Cessna 172s lined up on a tiled deck by the sea, a machine gun in the nearest one's door.",
    },
    Addon {
        name: "Jumping Duckmobile",
        summary: "The Duckmobile, now with boost and a jump.",
        folder: "JumpingDuckmobile",
        workshop_id: "6323FB854E6746E1",
        cover: asset!("/assets/art/jumping-duckmobile.jpg", CARD_ART),
        cover_alt: "Painting of a giant orange duck in a mill pond beside a waterwheel, smaller colored ducks on the hill behind.",
    },
    Addon {
        name: "Kozan GT 3000 Touge",
        summary: "Drift tuning and rechargeable boost.",
        folder: "KozanGT3000Touge",
        workshop_id: "B0FC99C547946A86",
        cover: asset!("/assets/art/kozan-touge.jpg", CARD_ART),
        cover_alt: "Painting of a white sports coupe drifting through tire smoke on a seaside airfield, a control tower and windsock behind.",
    },
    Addon {
        name: "Lift, Boost, Race",
        summary: "Adjustable lift and boost for wheeled vehicles.",
        folder: "LiftBoostRace",
        workshop_id: "20A292D50A16BAD4",
        cover: asset!("/assets/art/lift-boost-race.jpg", CARD_ART),
        cover_alt: "A lifted white S105 sedan in tall grass on a hillside, a blue open-top four-by-four behind it.",
    },
    Addon {
        name: "Tasty Wax",
        summary: "Smoke, flares and mortar effects in any color you pick.",
        folder: "TastyWax",
        workshop_id: "C640000000000001",
        cover: asset!("/assets/art/tasty-wax.jpg", CARD_ART),
        cover_alt: "Tasty Wax cover: four rainbow-striped smoke grenades and flares on a wooden table under red, yellow, green and blue smoke.",
    },
    Addon {
        name: "Rainbow Veil",
        summary: "A play-area boundary that stands up as a rainbow wall.",
        folder: "RainbowVeil",
        workshop_id: "62E1FACFF5F0914C",
        cover: asset!("/assets/art/rainbow-veil.jpg", CARD_ART),
        cover_alt: "Rainbow Veil cover: an oval rainbow wall standing around a play area, a small tornado beside it.",
    },
    Addon {
        name: "Nobody's Sea",
        summary: "Sea states 0 to 9 and current for the ocean and rivers.",
        folder: "NobodysSea",
        workshop_id: "B2FC35E0102E446D",
        cover: asset!("/assets/art/nobodys-sea.jpg", CARD_ART),
        cover_alt: "Nobody's Sea cover: a wave line that grows from calm to towering, with a lightning bolt over the biggest peak.",
    },
    Addon {
        name: "Baiae Bridge",
        summary: "Floating docks and a shore bridge that break and get fixed.",
        folder: "BaiaeBridge",
        workshop_id: "2F9D7B2082E0CD14",
        cover: asset!("/assets/art/baiae-bridge.jpg", CARD_ART),
        cover_alt: "Baiae Bridge cover: a chain of floating docks moored to the seabed and bridged to the shore, one hinge snapping.",
    },
    Addon {
        name: "Localized Low Gravity",
        summary: "Zones where characters, vehicles and loose objects float.",
        folder: "LocalizedLowGravity",
        workshop_id: "922E53352F3F4A35",
        cover: asset!("/assets/art/low-gravity.jpg", CARD_ART),
        cover_alt: "Painting of a rotting fishing boat and an army jeep hovering over a coastal meadow, their shadows on the grass below.",
    },
    Addon {
        name: "Rope Ladder",
        summary: "Climbable rope ladders that move with their ship.",
        folder: "RopeLadder",
        workshop_id: "D2DB6C83F306AC44",
        cover: asset!("/assets/art/rope-ladder.jpg", CARD_ART),
        cover_alt: "Two rope ladders, one modern and one traditional, hanging down a stack of three blue shipping containers.",
    },
];

/// Add-ons other add-ons and scenarios are built with.
static BUILDING_BLOCKS: [Addon; 7] = [
    Addon {
        name: "Catalina Boat Mixer",
        summary: "The framework under the drivable boats: helm, motors, flooding and anchors.",
        folder: "CatalinaBoatMixer",
        workshop_id: "ADE1A1DE00000001",
        cover: asset!("/assets/art/catalina-boat-mixer.jpg", CARD_ART),
        cover_alt: "Catalina Boat Mixer cover: a cutaway boat at anchor with a helm readout, labeled helm, flooding, decks and anchors.",
    },
    Addon {
        name: "Physics Moorings",
        summary: "Mooring lines and anchors that hold boats to piers, docks and each other, until they snap.",
        folder: "PhysicsMoorings",
        workshop_id: "DFEBE2D19F584025",
        cover: asset!("/assets/art/physics-moorings.jpg", CARD_ART),
        cover_alt: "Physics Moorings cover: a mooring line strung from a cleat through a pad eye and an anchor, sparking where it breaks beside a wrench.",
    },
    Addon {
        name: "Motor Pool",
        summary: "Vehicle pads, starting grids and AI drivers for the game modes.",
        folder: "MotorPool",
        workshop_id: "4EB83A64B83E0A74",
        cover: asset!("/assets/art/motor-pool.jpg", CARD_ART),
        cover_alt: "Motor Pool cover: a map of vehicle pads, an AI driver's dashed route from the shore into the water, and a plane leaving its pad.",
    },
    Addon {
        name: "Surface Text",
        summary: "Painted lettering for signs, race markings and labels that ride on vehicles.",
        folder: "SurfaceText",
        workshop_id: "BA4A831D755A49F3",
        cover: asset!("/assets/art/surface-text.jpg", CARD_ART),
        cover_alt: "The word PAINT and a checkered line painted in white across a wooden pier.",
    },
    Addon {
        name: "Track Props",
        summary: "Tire barricades that scatter when hit hard, plus ramps and finish flags for race tracks.",
        folder: "TrackProps",
        workshop_id: "AB3928825CFD4AC8",
        cover: asset!("/assets/art/track-props.jpg", CARD_ART),
        cover_alt: "Two stacks of tires beside three tire barricades, one painted with red and white chevrons and one with stripes, and checkered finish flags behind them.",
    },
    Addon {
        name: "VoroDeploy",
        summary: "Picks where players, AI and vehicles spawn inside each arena, clear of obstacles.",
        folder: "VoroDeploy",
        workshop_id: "7A3E1C9B24D5F806",
        cover: asset!("/assets/art/vorodeploy.jpg", CARD_ART),
        cover_alt: "VoroDeploy cover: an arena map with a blue team area, a red team area, squad circles and a blocked-off square.",
    },
    Addon {
        name: "Shootin' Seats",
        summary: "Vehicle seats where riders shoot with their own weapons.",
        folder: "ShootinSeats",
        workshop_id: "7692E14D31484DA5",
        cover: asset!("/assets/art/shootin-seats.jpg", CARD_ART),
        cover_alt: "Shootin' Seats cover: a rider leaning out of a sedan's rear window and a gunner on a party boat's bow, each with an arc showing how far they can aim.",
    },
];

impl Addon {
    fn card(&self) -> Element {
        rsx! {
            li { class: "flex flex-col gap-3.5",
                img {
                    src: self.cover,
                    alt: self.cover_alt,
                    loading: "lazy",
                    decoding: "async",
                    width: "960",
                    height: "540",
                    class: "block aspect-video h-auto w-full rounded-xs border border-line object-cover",
                }
                div { class: "flex flex-col gap-1",
                    h3 { class: ITEM_TITLE, "{self.name}" }
                    p { class: "text-base text-muted", "{self.summary}" }
                    div { class: "flex flex-wrap gap-x-6",
                        ExternalLink {
                            site: "Workshop",
                            subject: self.name,
                            address: "https://reforger.armaplatform.com/workshop/{self.workshop_id}",
                        }
                        ExternalLink {
                            site: "GitHub",
                            subject: self.name,
                            address: "{REPOSITORY_URL}/tree/main/enfusion_addons/{self.folder}",
                        }
                    }
                }
            }
        }
    }
}

/// A development tool, shown as a row. `github` is its page in the repository
/// and `package` its name on crates.io.
#[component]
fn Tool(
    name: &'static str,
    github: &'static str,
    package: Option<&'static str>,
    children: Element,
) -> Element {
    rsx! {
        li { class: "flex flex-wrap items-baseline gap-x-6 gap-y-1 border-t border-line py-3.5",
            h3 { class: "flex-[0_1_330px] {ITEM_TITLE}", "{name}" }
            div { class: "flex flex-[1_1_614px] flex-wrap items-baseline gap-x-6 gap-y-1",
                p { class: "flex-[1_1_380px] text-base text-muted", {children} }
                div { class: "flex flex-[0_0_210px] flex-wrap gap-x-6",
                    ExternalLink {
                        site: "GitHub",
                        subject: name,
                        address: "{REPOSITORY_URL}/{github}",
                    }
                    if let Some(package) = package {
                        ExternalLink {
                            site: "crates.io",
                            subject: name,
                            address: "https://crates.io/crates/{package}",
                        }
                    }
                }
            }
        }
    }
}

/// A link to the page an add-on or a tool has on another site.
#[component]
fn ExternalLink(site: &'static str, subject: &'static str, address: String) -> Element {
    rsx! {
        a {
            href: address,
            aria_label: "{site} page for {subject}",
            class: "inline-flex min-h-11 items-center gap-1.5 text-[13px] font-bold uppercase tracking-[.14em] text-ink no-underline hover:underline",
            "{site}"
            span { class: "text-signal", {Icon::ArrowUpRight.render(14)} }
        }
    }
}

const ITEM_TITLE: &str = "text-[17px] font-bold uppercase leading-[1.3] tracking-[.16em]";
const PROGRAM_NAME: &str = "whitespace-nowrap font-semibold text-lede";
const CARD_GRID: &str =
    "grid grid-cols-[repeat(auto-fit,minmax(min(340px,100%),1fr))] gap-x-6 gap-y-10";

#[component]
pub fn Systems() -> Element {
    rsx! {
        PageHead {
            title: "Systems | Mil Slop",
            description: "The add-ons the Mil Slop Arma Reforger servers run: the ones you'll meet in play, the building blocks underneath and the dev tools we make them with.",
        }
        div { class: "mx-auto flex max-w-[1248px] flex-col gap-[clamp(56px,6vw,88px)] px-6 pt-[clamp(48px,5vw,72px)] pb-[clamp(80px,9vw,128px)]",
            header { class: "flex flex-col gap-4",
                p { class: "eyebrow", "Add-ons" }
                h1 { class: "text-[length:clamp(38px,4.6vw,64px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                    "Systems"
                }
                p { class: "mt-2 max-w-[60ch] text-[length:clamp(18px,1.6vw,21px)] leading-[1.55] text-lede",
                    "Everything the servers run that the base game doesn't: the add-ons you'll meet in play and the building blocks underneath."
                }
            }
            section {
                aria_labelledby: "in-play-title",
                class: "flex flex-col gap-7",
                h2 { id: "in-play-title", class: "section-title", "In play" }
                ul { class: CARD_GRID,
                    for addon in IN_PLAY.iter() {
                        {addon.card()}
                    }
                }
            }
            section { aria_labelledby: "blocks-title", class: "flex flex-col gap-7",
                h2 { id: "blocks-title", class: "section-title", "Building blocks" }
                ul { class: CARD_GRID,
                    for addon in BUILDING_BLOCKS.iter() {
                        {addon.card()}
                    }
                }
            }
            section { aria_labelledby: "tools-title", class: "flex flex-col gap-7",
                h2 { id: "tools-title", class: "section-title", "Dev tools" }
                ul { class: "border-b border-line",
                    Tool {
                        name: "Duct Tale",
                        github: "blob/main/enfusion_tools/README.md#duct-tale",
                        "An MCP server that lets Claude and Codex work in Workbench and run the game for you."
                    }
                    Tool {
                        name: "duct-ops",
                        github: "tree/main/enfusion_tools/crates/duct-ops-enfusion",
                        package: "duct-ops-enfusion",
                        "Starts games, reads logs and manages Workshop add-ons from a terminal."
                    }
                    Tool {
                        name: "enfusion-logistics",
                        github: "tree/main/enfusion_tools/crates/enfusion-logistics",
                        package: "enfusion-logistics",
                        "Three programs: "
                        strong { class: PROGRAM_NAME, "reforger-quartermaster" }
                        " downloads add-ons, "
                        strong { class: PROGRAM_NAME, "reforger-launcher" }
                        " hosts servers with them on Windows or Linux, and "
                        strong { class: PROGRAM_NAME, "game-data-pak" }
                        " lists, extracts and creates .pak archives."
                    }
                    Tool {
                        name: "enfusion-workbench-client",
                        github: "tree/main/enfusion_tools/crates/enfusion-workbench-client",
                        package: "enfusion-workbench-client",
                        "Controls an open Workbench from a terminal or a Rust program."
                    }
                    Tool {
                        name: "enfusion-connector",
                        github: "tree/main/enfusion_tools/crates/enfusion-connector",
                        package: "enfusion-connector",
                        "Passes messages and files between a running game or server and a Rust program on the same PC."
                    }
                }
            }
        }
    }
}
