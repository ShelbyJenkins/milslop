use std::{
    fmt::{self, Display, Formatter},
    num::NonZeroU32,
};

use crate::{ParamErr, launch::arguments::path::LaunchPath};

/// `-posX` and `-posY` define the initial window position. They must be used with `-window`.
///
/// posX 0 is left of the screen.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct PosX(pub i32);

/// `-posX` and `-posY` define the initial window position. They must be used with `-window`.
///
/// posY 0 is top of the screen.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct PosY(pub i32);

/// `-screenWidth` and `-screenHeight` define the window's size (and not its render resolution).
/// They must be used with `-window`.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ScreenWidth(pub NonZeroU32);

/// `-screenWidth` and `-screenHeight` define the window's size (and not its render resolution).
/// They must be used with `-window`.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ScreenHeight(pub NonZeroU32);

/// `-GPUAdapter` forces to use the graphic card at the provided index. GPU index can be found
/// using `DxDiag`.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct GpuAdapter(pub u32);

/// `-maxFPS` sets max FPS limit - useful for a server, or to force a client's max FPS.
///
/// Also works on clients, even though the Video Settings FPS limitation option is preferred.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct MaxFps(pub NonZeroU32);

/// `-cfg` forces to load specific user engine settings config (things like graphics settings,
/// window position and size etc).
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Cfg(pub LaunchPath);

impl TryFrom<String> for Cfg {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-cfg", raw).map(Self)
    }
}

/// `-language` sets the game language by language code - supported language codes depends on
/// `StringTable` which is set in gproj. Arma Reforger supported languages are:
///
/// - `en_us` - English
/// - `fr_fr` - French
/// - `it_it` - Italian
/// - `de_de` - German
/// - `es_es` - Spanish
/// - `cs_cz` - Czech
/// - `pl_pl` - Polish
/// - `ru_ru` - Russian
/// - `ja_jp` - Japanese
/// - `ko_kr` - Korean
/// - `pt_br` - Portuguese
/// - `zh_cn` - Mandarin
/// - `uk_ua` - Ukrainian
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum Language {
    English,
    French,
    Italian,
    German,
    Spanish,
    Czech,
    Polish,
    Russian,
    Japanese,
    Korean,
    Portuguese,
    Mandarin,
    Ukrainian,
}

impl Language {
    pub const ALL: [Self; 13] = [
        Self::English,
        Self::French,
        Self::Italian,
        Self::German,
        Self::Spanish,
        Self::Czech,
        Self::Polish,
        Self::Russian,
        Self::Japanese,
        Self::Korean,
        Self::Portuguese,
        Self::Mandarin,
        Self::Ukrainian,
    ];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::English => "en_us",
            Self::French => "fr_fr",
            Self::Italian => "it_it",
            Self::German => "de_de",
            Self::Spanish => "es_es",
            Self::Czech => "cs_cz",
            Self::Polish => "pl_pl",
            Self::Russian => "ru_ru",
            Self::Japanese => "ja_jp",
            Self::Korean => "ko_kr",
            Self::Portuguese => "pt_br",
            Self::Mandarin => "zh_cn",
            Self::Ukrainian => "uk_ua",
        }
    }
}

impl Display for Language {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for Language {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Self::ALL
            .into_iter()
            .find(|language| language.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-language",
                    raw,
                    "expected one of `en_us`, `fr_fr`, `it_it`, `de_de`, `es_es`, `cs_cz`, \
                     `pl_pl`, `ru_ru`, `ja_jp`, `ko_kr`, `pt_br`, `zh_cn`, `uk_ua`",
                )
            })
    }
}
