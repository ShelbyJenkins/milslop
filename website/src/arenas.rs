//! Mil Slop Website - Arenas
//! ===========================
//!
//! Picking an arena shows its loading screen with the opening text the game
//! lays over it. Below that, the shared join and post-match images have a
//! picker of their own. Clicking a thumbnail picks it, and the arrows on the
//! picture step through the rest.
//!
//! An arena without its own loading screen draws a random join image in game.
//! Here it always shows the same one.
//!
//! The `opening-text` utility in `tailwind.css` draws the text box as the
//! game does. Phones get the text under the picture, which it would cover.
//! Each arena carries its start message layout's font size, text alignment,
//! box width and anchor.

use std::num::{NonZeroU8, NonZeroU16};

use dioxus::prelude::*;

use crate::layout::{PageHead, StepButton, SwipeArea, arrow_step, stepped};

/// The selected screen is at most 1200 CSS pixels wide.
const SCREEN_ART: AssetOptions = AssetOptions::image().with_jpg().into_asset_options();

/// Picker thumbnails are about 160 CSS pixels wide.
const THUMBNAIL_ART: AssetOptions = AssetOptions::image()
    .with_size(ImageSize::Manual {
        width: 480,
        height: 270,
    })
    .with_jpg()
    .into_asset_options();

/// One arena in the picker, with the loading screen shown when it's picked.
pub struct Arena {
    pub name: &'static str,
    /// Short game mode line under the thumbnail.
    pub mode: &'static str,
    /// Game modes and teams beside the arena's name above the screen.
    details: &'static str,
    pub screen: Asset,
    thumbnail: Asset,
    pub screen_alt: &'static str,
    opening_text: Option<OpeningText>,
}

/// The text the game lays over an arena's loading screen.
struct OpeningText {
    text: &'static str,
    /// The layout's font size in pixels of the game's 1920 by 1080 frame.
    /// Layouts that don't set one use 30.
    font_size: NonZeroU8,
    is_centered: bool,
    /// The box's width in game pixels, or `None` when it shrinks to the text.
    width: Option<NonZeroU16>,
    /// The layout's anchor, which is also its alignment, inside the screen's
    /// 12 pixel margin: 0 puts the box against the left or top, 1 against the
    /// right or bottom.
    anchor: (f32, f32),
}

impl OpeningText {
    /// The text box, for the screen figure. The figure is the size container,
    /// so 100cqw is the game frame's 1920 pixels.
    fn render(&self) -> Element {
        let (x, y) = self.anchor;
        debug_assert!((0.0..=1.0).contains(&x) && (0.0..=1.0).contains(&y));
        // The free space splits around the box as the anchor splits it.
        let tracks = format!(
            "grid-template-columns: {x}fr auto {}fr; grid-template-rows: {y}fr auto {}fr",
            1.0 - x,
            1.0 - y
        );
        // The floor keeps lines readable on tablets.
        let width = match self.width {
            Some(width) => format!(
                "--box-width: max({:.4}cqw, 340px)",
                f32::from(width.get()) / 19.2
            ),
            None => "--box-width: max-content".to_string(),
        };
        let alignment = if self.is_centered {
            "text-center"
        } else {
            "text-left"
        };
        // Scales with the screen as the game's text does. Half the game size
        // is the floor, so phones can read it.
        let game_pixels = f32::from(self.font_size.get());
        let font_size = format!(
            "font-size: max({}px, {:.4}cqw)",
            game_pixels / 2.0,
            game_pixels / 19.2
        );

        rsx! {
            div { class: "relative md:grid md:p-3", style: tracks,
                div { class: "opening-text col-start-2 row-start-2 md:w-(--box-width) md:max-w-[calc(100cqw-24px)]", style: width,
                    p { class: alignment, style: font_size, "{self.text}" }
                }
            }
        }
    }
}

/// A shared join or post-match image in the world picker.
pub struct WorldImage {
    name: &'static str,
    pub screen: Asset,
    thumbnail: Asset,
    pub alt: &'static str,
}

pub static ARENAS: [Arena; 14] = [
    Arena {
        name: "Vanilla",
        mode: "Deathmatch, king of the hill",
        details: "Team deathmatch · King of the hill · US, USSR, FIA",
        screen: asset!("/assets/arenas/vanilla.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/vanilla.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a soldier pulling another out of a swamp below a water tower.",
        opening_text: Some(OpeningText {
            text: "\"It's better to have a fort and not need it, than to not have a fort and need it,\" is what Tom always said. Well, ole' Tom, looks like everyone needs having a fort now.",
            font_size: NonZeroU8::new(36).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(740).unwrap()),
            anchor: (0.0, 0.0),
        }),
    },
    Arena {
        name: "It's like i'm living in my favorite movie!",
        mode: "Race",
        details: "Race · Free for all",
        screen: asset!("/assets/arenas/favorite-movie.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/favorite-movie.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a landing ship at sea seen from above, a small plane parked on its flight deck.",
        opening_text: Some(OpeningText {
            text: "'It's like I'm living in my favorite movie!'",
            font_size: NonZeroU8::new(42).unwrap(),
            is_centered: false,
            width: None,
            anchor: (1.0, 0.0),
        }),
    },
    Arena {
        name: "Islanded in a stream of stars",
        mode: "Team survivor",
        details: "Team survivor · US, USSR, FIA",
        screen: asset!(
            "/assets/arenas/islanded-in-a-stream-of-stars.jpg",
            SCREEN_ART
        ),
        thumbnail: asset!(
            "/assets/arenas/islanded-in-a-stream-of-stars.jpg",
            THUMBNAIL_ART
        ),
        screen_alt: "Painting of a soldier tying an old boat to a pier as others run along it, a towering white wall rising behind the village.",
        opening_text: Some(OpeningText {
            text: "There are decades where nothing happens and days where decades happen. You and your antiques can have a victory, or a future. Either way, the Adelaide will hold as long as possible for you.",
            font_size: NonZeroU8::new(30).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1896).unwrap()),
            anchor: (0.5, 0.0),
        }),
    },
    Arena {
        name: "The Fast and the Tyrannous",
        mode: "Race",
        details: "Race · Free for all",
        screen: asset!("/assets/arenas/the-fast-and-the-tyrannous.jpg", SCREEN_ART),
        thumbnail: asset!(
            "/assets/arenas/the-fast-and-the-tyrannous.jpg",
            THUMBNAIL_ART
        ),
        screen_alt: "Painting of a white sports car drifting on a runway between plumes of pink smoke while a man films it from the grass.",
        opening_text: Some(OpeningText {
            text: "I asked Sean if the 'D' stood for 'Dinosaur,' and he just looked at me like an idiot. I had nightmares before the big day, OK! It's probably just nerves. Ever since he brought those tapes back from his trip to Japan, half the island has been living and breathing it. Initial D, I thought it was silly, but people have been streaming in over the past week for the event. You know you made it as a place when someone from Dallas wants to judge how you cook meat over the fire!",
            font_size: NonZeroU8::new(30).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1300).unwrap()),
            anchor: (0.0, 1.0),
        }),
    },
    Arena {
        name: "Argent Artifact Assault",
        mode: "Team deathmatch",
        details: "Team deathmatch · Survivors, US",
        screen: asset!("/assets/arenas/argent.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/argent.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of two soldiers in camouflage crouching with rifles below a battlemented wall painted with GO AWAY in red, flares falling through the night sky.",
        opening_text: Some(OpeningText {
            text: "\"Join the Marines,\" they said. \"See the world,\" they said. Not, \"Storm the castle\" or \"Capture the mystery science briefcase.\" I should have been a plumber - fewer MacGuffins and better MacBenefits.",
            font_size: NonZeroU8::new(36).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1100).unwrap()),
            anchor: (1.0, 0.0),
        }),
    },
    Arena {
        name: "Saint-Pierre",
        mode: "Team deathmatch",
        details: "Team deathmatch · US, USSR, FIA, Survivors",
        screen: asset!("/assets/arenas/saint-pierre-ttdm.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/saint-pierre-ttdm.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a woman at a phone booth on a wet harbor quay at dusk, watching a ship trail smoke through the fog.",
        opening_text: Some(OpeningText {
            text: "It was a Sunday eve. It came from the water. It crawled upon the shore. We could only wonder: Did it just arrive or did it awaken?",
            font_size: NonZeroU8::new(42).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(900).unwrap()),
            anchor: (0.0, 0.0),
        }),
    },
    Arena {
        name: "Adelaide, Bismarck, Chase",
        mode: "Team race",
        details: "Team race · US, USSR",
        screen: asset!("/assets/arenas/abc.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/abc.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a crew member in a headset looking out of an aircraft door at two landing ships at sea.",
        opening_text: Some(OpeningText {
            text: "Action stations! Action stations! Set condition one across the ship. Launch alert fighters, prepare for boarding parties, and have damage control ready to handle flooding in all starboard and engine compartments!",
            font_size: NonZeroU8::new(36).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1085).unwrap()),
            anchor: (1.0, 0.0),
        }),
    },
    Arena {
        name: "Mount 2 Mount",
        mode: "Race",
        details: "Race · Free for all",
        screen: asset!("/assets/arenas/mount-2-mount.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/mount-2-mount.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of an orange hatchback driving across a wooden bridge toward a hilltop.",
        opening_text: None,
    },
    Arena {
        name: "Skau Point",
        mode: "Team deathmatch",
        details: "Team deathmatch · US, USSR",
        screen: asset!("/assets/arenas/skau-point.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/skau-point.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a couple on a wooden lookout above a rocky coast, a grey warship offshore and a pale wall rising from the sea.",
        opening_text: Some(OpeningText {
            text: "The veil. Anyone who slept next to a radio knew it. The familiar chirp and static dragging you between worlds. This morning's call was not unexpected. The world it dragged them into was.",
            font_size: NonZeroU8::new(42).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(960).unwrap()),
            anchor: (0.5, 1.0),
        }),
    },
    Arena {
        name: "Sine qua non",
        mode: "Survivor",
        details: "Survivor · Free for all",
        screen: asset!("/assets/arenas/sine-qua-non.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/sine-qua-non.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a man clinging to a motorboat flung into the air above a pier, water pouring from its hull, a glittering white wall rising from the sea beside it.",
        opening_text: Some(OpeningText {
            text: "That which without. That's why we'll wait until the fourth horn. We won't leave friends at the beach. You shouldn't either.",
            font_size: NonZeroU8::new(30).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1000).unwrap()),
            anchor: (0.5, 0.0),
        }),
    },
    Arena {
        name: "Pils",
        mode: "Deathmatch, king of the hill",
        details: "Team deathmatch · King of the hill · US, USSR, FIA",
        screen: asset!("/assets/arenas/pils.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/pils.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a yellow speedboat racing toward a landing ship with its stern open, a soldier aboard trading fire with soldiers on a concrete pier beside a red pickup, a small helicopter overhead.",
        opening_text: None,
    },
    Arena {
        name: "32 Miles an Hour",
        mode: "Last survivor race",
        details: "Last survivor race · Free for all",
        screen: asset!("/assets/arenas/thirty-two-miles-an-hour.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/thirty-two-miles-an-hour.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a lakeside campsite with tents, campers and a barbecue, and a boat at the dock painted with the 37th annual Harvest Fest kart race and BBQ.",
        opening_text: Some(OpeningText {
            text: "Ask not for whom the dinner bell tolls....",
            font_size: NonZeroU8::new(40).unwrap(),
            is_centered: true,
            width: None,
            anchor: (0.5, 0.0),
        }),
    },
    Arena {
        name: "It's better than i ever even knew",
        mode: "Race",
        details: "Race · Free for all",
        screen: asset!(
            "/assets/arenas/its-better-than-i-ever-even-knew.jpg",
            SCREEN_ART
        ),
        thumbnail: asset!(
            "/assets/arenas/its-better-than-i-ever-even-knew.jpg",
            THUMBNAIL_ART
        ),
        screen_alt: "Painting of a woman in an apron on a river bank watching a pink-haired driver race a white speedboat past a wooden dock, an orange one chasing behind.",
        opening_text: Some(OpeningText {
            text: "\"WHATEVER ANIMAL OF WAR LANA!\"",
            font_size: NonZeroU8::new(48).unwrap(),
            is_centered: false,
            width: None,
            anchor: (0.0, 1.0),
        }),
    },
    Arena {
        name: "Duck Down",
        mode: "Race",
        details: "Race · Free for all",
        screen: asset!("/assets/arenas/duck-down.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/duck-down.jpg", THUMBNAIL_ART),
        screen_alt: "Painting of a young man and woman at a desk at night, holding photos of rubber ducks on a beach, a lit harbor through the window.",
        opening_text: Some(OpeningText {
            text: "\"Pip pip,\" she'd say when saw them walking along the beach. A container ship had lost them in a storm, and they washed up for months. Years ago felt like yesterday, but yesterday feels like a dream. \"Pip pi...,\" she started, but then trailed off. I looked in the mirror to see her transfixed face staring out the window and out into the bay. What is the purpose of a rubber duck? What is the purpose of a parent that can't help their kid? They were no longer little ducks, and it was now me lost in the sea.",
            font_size: NonZeroU8::new(30).unwrap(),
            is_centered: false,
            width: Some(NonZeroU16::new(1896).unwrap()),
            anchor: (0.5, 0.0),
        }),
    },
];

/// The main picture of Mil Slop. It opens the home page as well.
pub static MAIN_IMAGE: WorldImage = WorldImage {
    name: "Mil Slop",
    screen: asset!("/assets/arenas/mil-slop.jpg", SCREEN_ART),
    thumbnail: asset!("/assets/arenas/mil-slop.jpg", THUMBNAIL_ART),
    alt: "Painting of three soldiers in mismatched uniforms, seen from behind, watching red, green and blue smoke rise over a village in front of a towering white wall.",
};

static WORLD: [&WorldImage; 10] = [
    &MAIN_IMAGE,
    &WorldImage {
        name: "Airfield",
        screen: asset!("/assets/arenas/airfield.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/airfield.jpg", THUMBNAIL_ART),
        alt: "Painting of a woman pressing her palm against a towering white wall at the edge of an airfield at dusk.",
    },
    &WorldImage {
        name: "Unexplained Mysteries",
        screen: asset!("/assets/arenas/unexplained-mysteries.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/unexplained-mysteries.jpg", THUMBNAIL_ART),
        alt: "Painting of a man in glasses beside a lava lamp and a beige computer showing a news page headlined Unexplained mysteries continue around island.",
    },
    &WorldImage {
        name: "AI Breakthrough",
        screen: asset!("/assets/arenas/ai-breakthrough.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/ai-breakthrough.jpg", THUMBNAIL_ART),
        alt: "Painting of a woman at a beige computer showing a news page headlined AI breakthrough.",
    },
    &WorldImage {
        name: "Military Crisis on Avalon",
        screen: asset!("/assets/arenas/military-crisis-on-avalon.jpg", SCREEN_ART),
        thumbnail: asset!(
            "/assets/arenas/military-crisis-on-avalon.jpg",
            THUMBNAIL_ART
        ),
        alt: "Painting of a woman at a computer showing a news page headlined Military crisis on Avalon.",
    },
    &WorldImage {
        name: "Bubbles in the Arctic",
        screen: asset!("/assets/arenas/bubbles-in-the-arctic.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/bubbles-in-the-arctic.jpg", THUMBNAIL_ART),
        alt: "Painting of a smiling woman in glasses at a home computer showing a news page headlined Bubbles in the Arctic.",
    },
    &WorldImage {
        name: "Hike the Peaks",
        screen: asset!("/assets/arenas/hike-the-peaks.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/hike-the-peaks.jpg", THUMBNAIL_ART),
        alt: "Travel poster of three hikers looking across forested hills to a bridge at sunset, listing four Everon peaks and their heights.",
    },
    &WorldImage {
        name: "Île-aux-Pins",
        screen: asset!("/assets/arenas/ile-aux-pins.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/ile-aux-pins.jpg", THUMBNAIL_ART),
        alt: "Travel poster of a sailboat off a pine-covered beach with stilt cabins, titled Île-aux-Pins, Everon.",
    },
    &WorldImage {
        name: "Isle d'Argent",
        screen: asset!("/assets/arenas/isle-d-argent.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/isle-d-argent.jpg", THUMBNAIL_ART),
        alt: "Travel poster of an island castle across blue water, framed by red geraniums, titled Isle d'Argent, Everon.",
    },
    &WorldImage {
        name: "Saint-Pierre",
        screen: asset!("/assets/arenas/saint-pierre.jpg", SCREEN_ART),
        thumbnail: asset!("/assets/arenas/saint-pierre.jpg", THUMBNAIL_ART),
        alt: "Travel poster of a harbor town seen from castle battlements, titled Saint-Pierre, le port, vu du château de Montfort, Everon.",
    },
];

/// Narrow screens scroll a picker sideways. pt-1.5 keeps the focus outline,
/// 5px outside a thumbnail, inside the scroller's clip.
const PICKER_SCROLLER: &str = "-mx-6 overflow-x-auto px-6 pt-1.5 pb-2";
const PICKER_GRID: &str = "grid min-w-[940px] grid-cols-7 gap-x-3 gap-y-5";
const SCREEN_NAME: &str =
    "text-[length:clamp(24px,2.4vw,32px)] font-bold leading-[1.15] tracking-[.02em]";
/// The line beside a section's heading.
const HEADING_NOTE: &str = "text-[17px] leading-[1.4] text-muted";

#[component]
pub fn Arenas() -> Element {
    let mut arena_index = use_signal(|| 0usize);
    let mut world_index = use_signal(|| 0usize);
    let selected = &ARENAS[arena_index()];
    let world = WORLD[world_index()];
    let mut step_arena = move |by: isize| arena_index.set(stepped(arena_index(), by, ARENAS.len()));
    let mut step_world = move |by: isize| world_index.set(stepped(world_index(), by, WORLD.len()));

    rsx! {
        PageHead {
            title: "Arenas | Mil Slop",
            description: "Every arena on the Mil Slop Arma Reforger servers, from deathmatch and king of the hill to survivor and races, each with its loading screen.",
        }
        section {
            aria_labelledby: "arenas-title",
            class: "mx-auto flex max-w-[1248px] flex-wrap items-baseline gap-x-6 gap-y-3 px-6 pt-[clamp(48px,5vw,72px)] pb-10",
            h1 {
                id: "arenas-title",
                class: "text-[length:clamp(38px,4.6vw,64px)] font-bold uppercase leading-[1.05] tracking-[.1em]",
                "Arenas"
            }
            p { class: HEADING_NOTE, "Areas on the map where various game modes take place" }
        }
        section {
            aria_labelledby: "screen-title",
            onkeydown: move |event: KeyboardEvent| {
                if let Some(by) = arrow_step(&event) {
                    step_arena(by);
                }
            },
            class: "mx-auto flex max-w-[1248px] flex-col gap-6 px-6 pb-[clamp(64px,8vw,112px)]",
            div { class: PICKER_SCROLLER,
                div { role: "group", aria_label: "Arenas", class: PICKER_GRID,
                    for (index, arena) in ARENAS.iter().enumerate() {
                        ScreenPick {
                            key: "{arena.name}",
                            name: arena.name,
                            detail: Some(arena.mode),
                            thumbnail: arena.thumbnail,
                            is_selected: index == arena_index(),
                            onpick: move |_| arena_index.set(index),
                        }
                    }
                }
            }
            // Announces the newly picked arena, since focus stays on the picker.
            div {
                aria_live: "polite",
                class: "flex flex-wrap items-baseline justify-between gap-x-6 gap-y-1.5",
                h2 { id: "screen-title", class: SCREEN_NAME, "{selected.name}" }
                p { class: "text-[13px] font-semibold uppercase tracking-[.18em] text-faint",
                    "{selected.details}"
                }
            }
            Stage { noun: "arena", onstep: step_arena,
                figure { class: "@container relative rounded-xs bg-black md:grid md:aspect-video md:grid-cols-1",
                    // Keyed so a pick replaces the element. A reused one keeps the
                    // old painting under the new text until the new image loads.
                    for arena in [selected] {
                        img {
                            key: "{arena.name}",
                            src: arena.screen,
                            alt: arena.screen_alt,
                            draggable: "false",
                            width: "1920",
                            height: "1080",
                            class: "block aspect-video h-auto w-full rounded-xs object-cover md:absolute md:inset-0 md:h-full",
                        }
                    }
                    if let Some(opening) = &selected.opening_text {
                        {opening.render()}
                    }
                }
            }
        }
        section {
            aria_labelledby: "world-title",
            onkeydown: move |event: KeyboardEvent| {
                if let Some(by) = arrow_step(&event) {
                    step_world(by);
                }
            },
            class: "mx-auto flex max-w-[1248px] flex-col gap-6 px-6 pb-[clamp(80px,9vw,128px)]",
            div { class: "flex flex-wrap items-baseline gap-x-6 gap-y-2",
                h2 { id: "world-title", class: "section-title", "The world" }
                p { class: HEADING_NOTE, "Loading screens and lore" }
            }
            div { class: PICKER_SCROLLER,
                div {
                    role: "group",
                    aria_label: "Join and post-match images",
                    class: PICKER_GRID,
                    for (index, image) in WORLD.iter().enumerate() {
                        ScreenPick {
                            key: "{image.name}",
                            name: image.name,
                            detail: None,
                            thumbnail: image.thumbnail,
                            is_selected: index == world_index(),
                            onpick: move |_| world_index.set(index),
                        }
                    }
                }
            }
            div { aria_live: "polite",
                h3 { class: SCREEN_NAME, "{world.name}" }
            }
            Stage { noun: "image", onstep: step_world,
                figure { class: "relative aspect-video rounded-xs bg-black",
                    img {
                        src: world.screen,
                        alt: world.alt,
                        draggable: "false",
                        loading: "lazy",
                        decoding: "async",
                        width: "1920",
                        height: "1080",
                        class: "absolute inset-0 block size-full rounded-xs object-cover",
                    }
                }
            }
        }
    }
}

/// A picker's large picture. A sideways swipe or its buttons step through the
/// list. The buttons sit below it on narrow screens, where they would cover the
/// opening text.
#[component]
fn Stage(
    /// What the buttons step through, for screen readers.
    noun: &'static str,
    onstep: EventHandler<isize>,
    children: Element,
) -> Element {
    rsx! {
        div { class: "relative",
            SwipeArea { onstep, {children} }
            div { class: "mt-4 flex justify-center gap-3 lg:absolute lg:right-5 lg:bottom-5 lg:mt-0",
                StepButton { by: -1, noun, onstep }
                StepButton { by: 1, noun, onstep }
            }
        }
    }
}

/// One thumbnail in a picker. The selected one gets full-strength text and an
/// amber ring.
#[component]
fn ScreenPick(
    name: &'static str,
    /// A short line under the name.
    detail: Option<&'static str>,
    thumbnail: Asset,
    is_selected: bool,
    onpick: EventHandler<()>,
) -> Element {
    let tone = if is_selected {
        "text-ink"
    } else {
        "text-muted hover:text-ink"
    };
    let ring = if is_selected {
        "ring-2 ring-signal ring-offset-2 ring-offset-ground"
    } else {
        "ring-1 ring-line"
    };
    rsx! {
        button {
            r#type: "button",
            aria_current: is_selected.then_some("true"),
            onclick: move |_| onpick.call(()),
            class: "group flex min-h-11 min-w-0 cursor-pointer flex-col gap-2 text-left {tone}",
            img {
                src: thumbnail,
                alt: "",
                width: "480",
                height: "270",
                class: "block aspect-video h-auto w-full rounded-xs object-cover group-hover:brightness-125 {ring}",
            }
            span { class: "flex flex-col gap-0.5",
                span { class: "text-[15px] font-semibold leading-[1.3]", "{name}" }
                if let Some(detail) = detail {
                    span { class: "text-[13px] leading-[1.3] text-faint", "{detail}" }
                }
            }
        }
    }
}
