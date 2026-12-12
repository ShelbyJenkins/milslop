//! Mil Slop Website - Systems
//! ===========================
//!
//! The add-ons the servers run, grouped the way players meet them: the game
//! modes, the add-ons that show up in play, and the building blocks that other
//! add-ons and scenarios use. Home shows a few of the same cards.
//!
//! Card art is each add-on's Workshop cover, resized for cards at build time.

use dioxus::prelude::*;

/// Cards are at most about 600 CSS pixels wide, so 960 covers 1.5x screens.
const CARD_ART: AssetOptions = AssetOptions::image()
    .with_size(ImageSize::Manual {
        width: 960,
        height: 540,
    })
    .with_jpg()
    .into_asset_options();

/// An add-on with Workshop art, shown as a card.
pub struct Addon {
    name: &'static str,
    summary: &'static str,
    cover: Asset,
    cover_alt: &'static str,
}

static GAME_MODES: [Addon; 2] = [
    Addon {
        name: "Mil Slop Core",
        summary: "The match rotation behind the servers: a warm-up, then Aggressive Loitering, Free for All, Survivor or a race.",
        cover: asset!("/assets/art/mil-slop-core.jpg", CARD_ART),
        cover_alt: "Mil Slop Core cover: four match panels, warm-up, deathmatch, survivor and race, joined in a loop.",
    },
    Addon {
        name: "Mil Slop: Everon",
        summary: "The arenas and matchups on Everon that the rotation plays through.",
        cover: asset!("/assets/art/mil-slop-everon.jpg", CARD_ART),
        cover_alt: "Painting of three soldiers watching red, green and blue smoke rise over a village church on Everon.",
    },
];

static IN_PLAY: [Addon; 12] = [
    Addon {
        name: "HMAS Adelaide",
        summary: "A landing ship with a working flight deck, well dock and anchors.",
        cover: asset!("/assets/art/adelaide.jpg", CARD_ART),
        cover_alt: "HMAS Adelaide cover: helicopters, armored cars and a Cessna parked on the landing ship's flight deck at sea.",
    },
    Addon {
        name: "Montique",
        summary: "A fishing boat with a wheelhouse you can walk through.",
        cover: asset!("/assets/art/montique.jpg", CARD_ART),
        cover_alt: "Montique cover: a grey fishing boat with a tall mast on a dark blue sea.",
    },
    Addon {
        name: "Armed Cessna",
        summary: "One unarmed and four armed Cessna 172s.",
        cover: asset!("/assets/art/armed-cessna.jpg", CARD_ART),
        cover_alt: "Red and white Cessna 172s lined up on a tiled deck by the sea, a machine gun in the nearest one's door.",
    },
    Addon {
        name: "Jumping Duckmobile",
        summary: "The Duckmobile, now with boost and a jump.",
        cover: asset!("/assets/art/jumping-duckmobile.jpg", CARD_ART),
        cover_alt: "Painting of a giant orange duck in a mill pond beside a waterwheel, smaller colored ducks on the hill behind.",
    },
    Addon {
        name: "Kozan GT 3000 Touge",
        summary: "Drift tuning and rechargeable boost.",
        cover: asset!("/assets/art/kozan-touge.jpg", CARD_ART),
        cover_alt: "Painting of a white sports coupe drifting through tire smoke on a seaside airfield, a control tower and windsock behind.",
    },
    Addon {
        name: "Lift, Boost, Race",
        summary: "Adjustable lift and boost for wheeled vehicles.",
        cover: asset!("/assets/art/lift-boost-race.jpg", CARD_ART),
        cover_alt: "A lifted white S105 sedan in tall grass on a hillside, a blue open-top four-by-four behind it.",
    },
    Addon {
        name: "Tasty Wax",
        summary: "Smoke, flares and mortar effects in any color you pick.",
        cover: asset!("/assets/art/tasty-wax.jpg", CARD_ART),
        cover_alt: "Tasty Wax cover: four rainbow-striped smoke grenades and flares on a wooden table under red, yellow, green and blue smoke.",
    },
    Addon {
        name: "Rainbow Veil",
        summary: "A play-area boundary that stands up as a rainbow wall.",
        cover: asset!("/assets/art/rainbow-veil.jpg", CARD_ART),
        cover_alt: "Rainbow Veil cover: an oval rainbow wall standing around a play area, a small tornado beside it.",
    },
    Addon {
        name: "Nobody's Sea",
        summary: "Sea states 0 to 9 and current for the ocean and rivers.",
        cover: asset!("/assets/art/nobodys-sea.jpg", CARD_ART),
        cover_alt: "Nobody's Sea cover: a wave line that grows from calm to towering, with a lightning bolt over the biggest peak.",
    },
    Addon {
        name: "Baiae Bridge",
        summary: "Floating docks and a shore bridge that break and get fixed.",
        cover: asset!("/assets/art/baiae-bridge.jpg", CARD_ART),
        cover_alt: "Baiae Bridge cover: a chain of floating docks moored to the seabed and bridged to the shore, one hinge snapping.",
    },
    Addon {
        name: "Localized Low Gravity",
        summary: "Zones where characters, vehicles and loose objects float.",
        cover: asset!("/assets/art/low-gravity.jpg", CARD_ART),
        cover_alt: "Painting of a rotting fishing boat and an army jeep hovering over a coastal meadow, their shadows on the grass below.",
    },
    Addon {
        name: "Rope Ladder",
        summary: "Climbable rope ladders that move with their ship.",
        cover: asset!("/assets/art/rope-ladder.jpg", CARD_ART),
        cover_alt: "Two rope ladders, one modern and one traditional, hanging down a stack of three blue shipping containers.",
    },
];

/// Add-ons other add-ons and scenarios are built with.
static BUILDING_BLOCKS: [Addon; 7] = [
    Addon {
        name: "Catalina Boat Mixer",
        summary: "The framework under the drivable boats: helm, motors, flooding and anchors.",
        cover: asset!("/assets/art/catalina-boat-mixer.jpg", CARD_ART),
        cover_alt: "Catalina Boat Mixer cover: a cutaway boat at anchor with a helm readout, labeled helm, flooding, decks and anchors.",
    },
    Addon {
        name: "Physics Moorings",
        summary: "Mooring lines and anchors that hold boats to piers, docks and each other, until they snap.",
        cover: asset!("/assets/art/physics-moorings.jpg", CARD_ART),
        cover_alt: "Physics Moorings cover: a mooring line strung from a cleat through a pad eye and an anchor, sparking where it breaks beside a wrench.",
    },
    Addon {
        name: "Motor Pool",
        summary: "Vehicle pads, starting grids and AI drivers for the game modes.",
        cover: asset!("/assets/art/motor-pool.jpg", CARD_ART),
        cover_alt: "Motor Pool cover: a map of vehicle pads, an AI driver's dashed route from the shore into the water, and a plane leaving its pad.",
    },
    Addon {
        name: "Surface Text",
        summary: "Painted lettering for signs, race markings and labels that ride on vehicles.",
        cover: asset!("/assets/art/surface-text.jpg", CARD_ART),
        cover_alt: "The word PAINT and a checkered line painted in white across a wooden pier.",
    },
    Addon {
        name: "Track Props",
        summary: "Tire barricades that scatter when hit hard, plus ramps and finish flags for race tracks.",
        cover: asset!("/assets/art/track-props.jpg", CARD_ART),
        cover_alt: "Stacks of tires and tire barricades with red and white chevron boards, a wooden ramp behind them.",
    },
    Addon {
        name: "VoroDeploy",
        summary: "Picks where players, AI and vehicles spawn inside each arena, clear of obstacles.",
        cover: asset!("/assets/art/vorodeploy.jpg", CARD_ART),
        cover_alt: "VoroDeploy cover: an arena map with a blue team area, a red team area, squad circles and a blocked-off square.",
    },
    Addon {
        name: "Shootin' Seats",
        summary: "Vehicle seats where riders shoot with their own weapons.",
        cover: asset!("/assets/art/shootin-seats.jpg", CARD_ART),
        cover_alt: "Shootin' Seats cover: a rider leaning out of a sedan's rear window and a gunner on a party boat's bow, each with an arc showing how far they can aim.",
    },
];

impl Addon {
    /// The cards Home shows, in their Systems order.
    pub fn home_picks() -> impl Iterator<Item = &'static Addon> {
        let picks = IN_PLAY
            .iter()
            .filter(|addon| matches!(addon.name, "HMAS Adelaide" | "Tasty Wax" | "Rainbow Veil"));
        debug_assert_eq!(
            picks.clone().count(),
            3,
            "each Home pick should name an In play add-on"
        );
        picks
    }

    pub fn card(&self) -> Element {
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
                    h3 { class: "text-[17px] font-bold uppercase leading-[1.3] tracking-[.16em]",
                        "{self.name}"
                    }
                    p { class: "text-base text-muted", "{self.summary}" }
                }
            }
        }
    }
}

const CARD_GRID: &str =
    "grid grid-cols-[repeat(auto-fit,minmax(min(340px,100%),1fr))] gap-x-6 gap-y-10";

#[component]
pub fn Systems() -> Element {
    rsx! {
        document::Title { "Systems | Mil Slop" }
        div { class: "mx-auto flex max-w-[1248px] flex-col gap-[clamp(56px,6vw,88px)] px-6 pt-[clamp(48px,5vw,72px)] pb-[clamp(80px,9vw,128px)]",
            header { class: "flex flex-col gap-4",
                p { class: "eyebrow", "Add-ons" }
                h1 { class: "text-[length:clamp(38px,4.6vw,64px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                    "Systems"
                }
                p { class: "mt-2 max-w-[60ch] text-[length:clamp(18px,1.6vw,21px)] leading-[1.55] text-lede",
                    "Everything the servers run that the base game doesn't: the game modes, the add-ons you'll meet in play, and the building blocks underneath."
                }
            }
            section { aria_labelledby: "modes-title", class: "flex flex-col gap-7",
                h2 { id: "modes-title", class: "section-title", "Game modes" }
                ul { class: CARD_GRID,
                    for addon in GAME_MODES.iter() {
                        {addon.card()}
                    }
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
                div { class: "flex flex-col gap-4",
                    h2 { id: "blocks-title", class: "section-title", "Building blocks" }
                    p { class: "max-w-[60ch] text-muted",
                        "These don't show up as things to drive or shoot. Other add-ons and scenarios are built with them."
                    }
                }
                ul { class: CARD_GRID,
                    for addon in BUILDING_BLOCKS.iter() {
                        {addon.card()}
                    }
                }
            }
        }
    }
}
