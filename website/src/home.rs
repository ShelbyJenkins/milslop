//! Mil Slop Website - Home
//! ===========================
//!
//! The landing page and server list.

use std::num::NonZeroU8;

use dioxus::logger::tracing::warn;
use dioxus::prelude::*;

use crate::Route;
use crate::arenas::{ARENAS, Arena, MAIN_IMAGE};
use crate::layout::{Icon, PageHead, ROUND_BUTTON, StepButton, SwipeArea, arrow_step, stepped};
use crate::servers::ServerBrowser;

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
            title: "Mil Slop | friend slop with bullet drop",
            description: "A very serious milsim, used incorrectly. Play the free Arma mod here.",
        }
        h1 { class: "sr-only", "Mil Slop" }
        Carousel {}
        ServerBrowser { open: section }
        nav {
            aria_label: "Explore",
            class: "mx-auto grid max-w-[1248px] gap-3 px-6 pb-[clamp(80px,9vw,128px)] sm:grid-cols-2",
            PageLink {
                to: Route::Systems {},
                name: "Systems",
                summary: "The add-ons the servers run",
            }
            PageLink {
                to: Route::Arenas {},
                name: "Arenas",
                summary: "Areas on the map where various game modes take place",
            }
        }
    }
}

/// A panel that opens another page of the site.
#[component]
fn PageLink(to: Route, name: &'static str, summary: &'static str) -> Element {
    rsx! {
        Link {
            to,
            class: "flex items-center justify-between gap-4 rounded-xs border border-line bg-surface p-5 hover:bg-raised sm:p-6",
            span { class: "flex flex-col gap-1.5 self-start",
                span { class: "section-title", "{name}" }
                span { class: "text-[17px] leading-[1.4] text-muted", "{summary}" }
            }
            span { class: "flex-none text-signal", {Icon::ArrowRight.render(24)} }
        }
    }
}

/// A gameplay video on YouTube, of any shape.
#[derive(PartialEq)]
struct Video {
    youtube_id: &'static str,
    title: &'static str,
    /// The picture's shape, such as 9 by 16, 1 by 1 or 16 by 9.
    width: NonZeroU8,
    height: NonZeroU8,
}

/// The videos the carousel opens with, newest first.
static VIDEOS: [Video; 3] = [
    Video {
        youtube_id: "Ee4ZTOL22xw",
        title: "Aircraft carrier battle in Arma Reforger",
        width: NonZeroU8::new(16).unwrap(),
        height: NonZeroU8::new(9).unwrap(),
    },
    Video {
        youtube_id: "BmEojaRpuqI",
        title: "Getting weird in Arma Reforger",
        width: NonZeroU8::new(16).unwrap(),
        height: NonZeroU8::new(9).unwrap(),
    },
    Video {
        youtube_id: "JIa8C5kQtHk",
        title: "On and around the Adelaide",
        width: NonZeroU8::new(9).unwrap(),
        height: NonZeroU8::new(16).unwrap(),
    },
];

impl Video {
    fn shape(&self) -> String {
        format!(
            "--shape: {}/{}; aspect-ratio: var(--shape)",
            self.width, self.height
        )
    }

    /// YouTube's cover, whole, over a zoomed and blurred copy that fills the
    /// slide. YouTube pads covers to 16:9, so both copies crop to the shape.
    fn cover(&self) -> Element {
        let src = format!(
            "https://i.ytimg.com/vi/{}/maxresdefault.jpg",
            self.youtube_id
        );
        rsx! {
            div { class: "absolute inset-0 flex items-center justify-center overflow-hidden",
                img {
                    src: "{src}",
                    alt: "",
                    draggable: "false",
                    style: self.shape(),
                    class: "w-full flex-none scale-125 object-cover blur-2xl brightness-50",
                }
            }
            div { class: "absolute inset-0 flex justify-center",
                img {
                    src: "{src}",
                    alt: "",
                    draggable: "false",
                    style: self.shape(),
                    class: "h-full object-cover",
                }
            }
        }
    }
}

/// One screen of the carousel.
#[derive(Clone, Copy)]
enum Slide {
    Video(&'static Video),
    Main,
    Arena(&'static Arena),
}

impl Slide {
    fn all() -> Vec<Self> {
        VIDEOS
            .iter()
            .map(Self::Video)
            .chain(std::iter::once(Self::Main))
            .chain(ARENAS.iter().map(Self::Arena))
            .collect()
    }

    fn name(self) -> &'static str {
        match self {
            Self::Main => "Mil Slop",
            Self::Video(video) => video.title,
            Self::Arena(arena) => arena.name,
        }
    }

    /// The short line above the name.
    fn kind(self) -> &'static str {
        match self {
            Self::Main => "Friend slop with bullet drop",
            Self::Video(_) => "Gameplay",
            Self::Arena(arena) => arena.mode,
        }
    }
}

/// A painting that fills its slide.
fn screen(src: Asset, alt: &'static str) -> Element {
    rsx! {
        img {
            src,
            alt,
            draggable: "false",
            width: "1920",
            height: "1080",
            decoding: "async",
            class: "block size-full object-cover",
        }
    }
}

/// The videos, the main image and the arenas' loading screens, the picked one
/// in front and its neighbours tilted away on either side. It turns itself
/// while the active dot fills, and stops for good once someone picks a slide or
/// plays a video. Hover or focus holds it.
#[component]
fn Carousel() -> Element {
    let slides = Slide::all();
    let count = slides.len();
    let mut current = use_signal(|| 0usize);
    let mut is_turning = use_signal(|| true);
    let mut is_playing = use_signal(|| false);
    let mut pick = move |index: usize| {
        is_turning.set(false);
        is_playing.set(false);
        current.set(index);
    };
    let mut step = move |by: isize| pick(stepped(current(), by, count));
    let shown = slides[current()];

    rsx! {
        section {
            aria_roledescription: "carousel",
            aria_label: "Gameplay and arenas",
            class: "group/carousel overflow-hidden pt-[clamp(28px,4vw,56px)] pb-[clamp(20px,3vw,36px)]",
            onkeydown: move |event: KeyboardEvent| {
                if let Some(by) = arrow_step(&event) {
                    step(by);
                }
            },
            div { class: "relative mx-auto w-[min(84vw,1100px)]",
                SwipeArea {
                    class: "relative aspect-video [perspective:1800px]",
                    onstep: step,
                    for (index, slide) in slides.iter().copied().enumerate() {
                        {
                            // Places every screen within half the ring of the
                            // current one, so the ring wraps either way.
                            let offset = (index + count + count / 2 - current()) % count;
                            let offset = offset as isize - (count / 2) as isize;
                            let distance = offset.unsigned_abs();
                            let transform = format!(
                                "transform: translateX({}%) scale({}) rotateY({}deg)",
                                offset * 84,
                                if offset == 0 { 1.0 } else { 0.78 },
                                -offset.signum() * 24,
                            );
                            let look = match distance {
                                0 => "z-20 opacity-100",
                                1 => "z-10 cursor-pointer opacity-45 hover:opacity-70",
                                _ => "pointer-events-none opacity-0",
                            };
                            rsx! {
                                div {
                                    key: "{slide.name()}",
                                    aria_hidden: (offset != 0).then_some("true"),
                                    // A side screen takes a click, so a drag on
                                    // it mustn't turn the carousel as well.
                                    onpointerdown: move |event: PointerEvent| if offset != 0 { event.stop_propagation() },
                                    onclick: move |_| if offset != 0 { step(offset) },
                                    style: transform,
                                    class: "absolute inset-0 overflow-hidden rounded-xs bg-black shadow-2xl shadow-black/60 transition-[transform,opacity] duration-700 ease-[cubic-bezier(.2,.8,.2,1)] motion-reduce:transition-none {look}",
                                    // Only near screens load, so the page doesn't
                                    // fetch every painting up front.
                                    if distance <= 2 {
                                        match slide {
                                            Slide::Video(video) => rsx! {
                                                {video.cover()}
                                                if offset == 0 {
                                                    button {
                                                        r#type: "button",
                                                        aria_label: "Play video: {video.title}",
                                                        // A press here plays, so it can't start a swipe.
                                                        onpointerdown: move |event: PointerEvent| event.stop_propagation(),
                                                        onclick: move |_| {
                                                            is_turning.set(false);
                                                            is_playing.set(true);
                                                        },
                                                        class: "absolute inset-0 m-auto flex size-14 cursor-pointer items-center justify-center rounded-full bg-signal text-ground shadow-lg hover:bg-signal-hover sm:size-20 [&_svg]:fill-current",
                                                        {Icon::Play.render(32)}
                                                    }
                                                }
                                            },
                                            Slide::Main => screen(MAIN_IMAGE.screen, MAIN_IMAGE.alt),
                                            Slide::Arena(arena) => screen(arena.screen, arena.screen_alt),
                                        }
                                    }
                                }
                            }
                        }
                    }
                    div {
                        aria_live: if is_turning() { "off" } else { "polite" },
                        // The player would cover part of the text, so it all goes.
                        class: if is_playing() { "invisible opacity-0" },
                        class: "pointer-events-none absolute inset-x-0 bottom-0 z-30 flex flex-wrap items-end justify-between gap-x-6 gap-y-2 rounded-b-xs bg-linear-to-t from-black/85 via-black/40 to-transparent transition-[opacity,visibility] duration-300 px-[clamp(16px,2.5vw,36px)] pt-12 pb-[clamp(10px,2vw,28px)] sm:pt-16",
                        div { class: "flex flex-col gap-1",
                            p { class: "text-[11px] font-semibold uppercase tracking-[.18em] text-signal sm:text-[13px]",
                                "{shown.kind()}"
                            }
                            h2 { class: "text-[length:clamp(19px,3.4vw,48px)] font-bold leading-[1.05] tracking-[.02em] text-ink [text-shadow:0_2px_12px_rgb(0_0_0/.6)]",
                                "{shown.name()}"
                            }
                        }
                        Link {
                            to: Route::Arenas {},
                            class: "pointer-events-auto hidden min-h-11 items-center gap-2 text-sm font-bold uppercase tracking-[.14em] text-ink no-underline hover:underline sm:inline-flex",
                            "All arenas"
                            {Icon::ArrowRight.render(16)}
                        }
                    }
                }
                // Outside the swipe area, whose perspective would pin a fixed
                // child to the slide instead of the screen.
                if let (true, Slide::Video(video)) = (is_playing(), shown) {
                    Player { video, onclose: move |_| is_playing.set(false) }
                }
            }
            div { class: "mx-auto mt-5 flex w-[min(84vw,1100px)] items-center justify-center gap-2 sm:gap-4",
                StepButton { by: -1, noun: "slide", onstep: step }
                div { role: "group", aria_label: "Pick a slide", class: "flex",
                    for (index, slide) in slides.iter().copied().enumerate() {
                        button {
                            key: "{slide.name()}",
                            r#type: "button",
                            aria_label: "{slide.name()}",
                            aria_current: (index == current()).then_some("true"),
                            onclick: move |_| pick(index),
                            class: "group flex h-11 cursor-pointer items-center px-0.5 sm:px-1",
                            span {
                                class: if index == current() { "relative block h-1.5 w-8 overflow-hidden rounded-full bg-edge transition-all duration-300" } else { "block h-1.5 w-1.5 rounded-full bg-edge transition-all duration-300 group-hover:bg-muted" },
                                // The end of the fill turns the carousel.
                                // Reduced motion hides it, so nothing turns.
                                if index == current() {
                                    span {
                                        class: "absolute inset-0 bg-signal",
                                        class: if is_turning() { "origin-left animate-[carousel-dwell_6s_linear_forwards] group-focus-within/carousel:[animation-play-state:paused] group-hover/carousel:[animation-play-state:paused] motion-reduce:hidden" },
                                        onanimationend: move |_| current.set((current() + 1) % count),
                                    }
                                }
                            }
                        }
                    }
                }
                StepButton { by: 1, noun: "slide", onstep: step }
            }
        }
    }
}

/// YouTube's player, over the slide. Phones get it over the whole screen, since
/// a tall video in the slide would be too small to watch.
#[component]
fn Player(video: &'static Video, onclose: EventHandler<()>) -> Element {
    rsx! {
        div { class: "fixed inset-0 z-50 flex items-center justify-center bg-black/95 sm:pointer-events-none sm:absolute sm:z-40 sm:rounded-xs sm:bg-black/75 transition-opacity duration-300 starting:opacity-0",
            iframe {
                src: "https://www.youtube-nocookie.com/embed/{video.youtube_id}?autoplay=1&playsinline=1&rel=0",
                title: video.title,
                allow: "autoplay; encrypted-media; fullscreen; picture-in-picture",
                // YouTube refuses to play without the site's address.
                referrerpolicy: "strict-origin-when-cross-origin",
                style: video.shape(),
                class: "pointer-events-auto w-[min(100vw,calc((100dvh-128px)*var(--shape)))] bg-black sm:h-full sm:w-auto",
            }
            button {
                r#type: "button",
                aria_label: "Close video",
                onclick: move |_| onclose.call(()),
                class: "{ROUND_BUTTON} absolute top-2.5 right-4 sm:hidden",
                {Icon::Close.render(18)}
            }
        }
    }
}
