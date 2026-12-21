use std::fmt::{self, Display, Formatter};

use crate::AddonVersion;
use non_empty_string::NonEmptyString;

use crate::{
    ParamErr,
    launch::arguments::{
        path::LaunchPath,
        value::{ListName, Password},
    },
};

/// These parameters apply to the Workbench executable.
///
/// `-forcesettings` forces to use the specified Workbench settings from a file instead of the
/// usual settings stored in Windows registry which will be entirely ignored.
///
/// The settings in a file will be used for reading and also writing.
///
/// This functionality is compatible with `wbSettingsDump.ini` files being attached to crash
/// reports.
///
/// It is possible to export Workbench settings to an `.ini` file from Workbench options.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ForceSettings(pub LaunchPath);

impl TryFrom<String> for ForceSettings {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-forcesettings", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-gproj` defines the addon project to be loaded - it can be used to skip the Workbench's addon
/// selection screen.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Gproj(pub LaunchPath);

impl TryFrom<String> for Gproj {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-gproj", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-gprojConfig` forces loading the provided configuration e.g. `PC`, `HEADLESS` etc.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct GprojConfig(pub ListName);

impl TryFrom<String> for GprojConfig {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-gprojConfig", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-wbModule` specifies which Workbench module must be launched (with `-run`):
///
/// - `resourceManager`
/// - `worldEditor`
/// - `particleEditor`
/// - `animEditor`
/// - `scriptEditor`
/// - `audioEditor`
/// - `behaviorEditor`
/// - `procAnimEditor`
/// - `localizationEditor`
/// - `navmeshGeneratorMain`
///
/// `-wbmodule` requires an equal sign `=` to work.
///
/// Parameters specified after the module name are considered to be parameters to the module
/// specifically.
///
/// The `-run` parameter must be added after each instance of `-wbModule` for them to launch.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum WbModule {
    ResourceManager,
    WorldEditor,
    ParticleEditor,
    AnimEditor,
    ScriptEditor,
    AudioEditor,
    BehaviorEditor,
    ProcAnimEditor,
    LocalizationEditor,
    NavmeshGeneratorMain,
}

impl WbModule {
    pub const ALL: [Self; 10] = [
        Self::ResourceManager,
        Self::WorldEditor,
        Self::ParticleEditor,
        Self::AnimEditor,
        Self::ScriptEditor,
        Self::AudioEditor,
        Self::BehaviorEditor,
        Self::ProcAnimEditor,
        Self::LocalizationEditor,
        Self::NavmeshGeneratorMain,
    ];

    #[must_use]
    pub const fn code(self) -> &'static str {
        match self {
            Self::ResourceManager => "resourceManager",
            Self::WorldEditor => "worldEditor",
            Self::ParticleEditor => "particleEditor",
            Self::AnimEditor => "animEditor",
            Self::ScriptEditor => "scriptEditor",
            Self::AudioEditor => "audioEditor",
            Self::BehaviorEditor => "behaviorEditor",
            Self::ProcAnimEditor => "procAnimEditor",
            Self::LocalizationEditor => "localizationEditor",
            Self::NavmeshGeneratorMain => "navmeshGeneratorMain",
        }
    }

    /// The `-wbModule=` spelling a launch emits.
    ///
    /// Distinct from [`Self::code`] (the wiki parameter page's casing,
    /// kept for parsing): `WorldEditor`, `ScriptEditor`, and
    /// `ResourceManager` are the live-captured argv spellings — this
    /// crate's own jobs run with the latter two — and the rest follow
    /// the same recorded `PascalCase` table (`LAUNCH_ARGS.md` module
    /// control). `AnimEditor` keeps this crate's recorded lowercase
    /// form because no `PascalCase` capture of that module exists under
    /// this name.
    #[must_use]
    pub const fn arg_value(self) -> &'static str {
        match self {
            Self::ResourceManager => "ResourceManager",
            Self::WorldEditor => "WorldEditor",
            Self::ParticleEditor => "ParticleEditor",
            Self::AnimEditor => "animEditor",
            Self::ScriptEditor => "ScriptEditor",
            Self::AudioEditor => "AudioEditor",
            Self::BehaviorEditor => "BehaviorEditor",
            Self::ProcAnimEditor => "ProcAnimEditor",
            Self::LocalizationEditor => "LocalizationEditor",
            Self::NavmeshGeneratorMain => "NavmeshGeneratorMain",
        }
    }
}

impl Display for WbModule {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.code())
    }
}

impl TryFrom<String> for WbModule {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        Self::ALL
            .into_iter()
            .find(|module| module.code().eq_ignore_ascii_case(&raw))
            .ok_or_else(|| {
                ParamErr::new(
                    "-wbModule",
                    raw,
                    "expected one of `resourceManager`, `worldEditor`, `particleEditor`, \
                     `animEditor`, `scriptEditor`, `audioEditor`, `behaviorEditor`, \
                     `procAnimEditor`, `localizationEditor`, `navmeshGeneratorMain`",
                )
            })
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-plugin` specifies which Workbench plugin must be launched (`WorldTestPlugin`,
/// `TextureImportTool`, `MaterialImportTool`, `WorldDataExport` etc).
///
/// Parameters specified after the plugin are considered to be parameters to the plugin
/// specifically.
///
/// Plugins are loaded for specific modules. Before loading a plugin specify the appropriate
/// `wbModule`.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Plugin(pub ListName);

impl TryFrom<String> for Plugin {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        ListName::parse("-plugin", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-load` tells the executable to open selected file in the designated Workbench module
/// (specified by `-wbModule` usage).
///
/// The file path can be specified either by absolute path, relative path, exact path or by
/// resource name.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Load(pub LaunchPath);

impl TryFrom<String> for Load {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-load", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-packAddonDir` specifies the output directory where resulting PAKs will be saved.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PackAddonDir(pub LaunchPath);

impl TryFrom<String> for PackAddonDir {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-packAddonDir", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonDir` specifies the pre-packed data directory (obtained by the `-packAddon`
/// parameter).
///
/// When not specified, directory from the last session is used.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonDir(pub LaunchPath);

impl TryFrom<String> for PublishAddonDir {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-publishAddonDir", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonVersion` specifies the mod's version number.
///
/// When not specified, newest version found on back-end is used and its last digit is
/// automatically incremented.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonVersion(pub AddonVersion);

impl TryFrom<String> for PublishAddonVersion {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        let Ok(version) = raw.parse::<AddonVersion>() else {
            return Err(ParamErr::new(
                "-publishAddonVersion",
                raw,
                "expected a Workshop version: printable, trimmed, at most 128 bytes",
            ));
        };
        Ok(Self(version))
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonChangeNote` is an optional parameter that specifies a note to the provided
/// update.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonChangeNote(NonEmptyString);

impl PublishAddonChangeNote {
    /// The validated change note as engine text.
    #[must_use]
    pub fn as_str(&self) -> &str {
        self.0.as_str()
    }
}

impl TryFrom<String> for PublishAddonChangeNote {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        if raw.contains('\0') {
            return Err(ParamErr::new(
                "-publishAddonChangeNote",
                raw,
                "the change note contains a NUL and cannot be emitted",
            ));
        }
        NonEmptyString::new(raw).map(Self).map_err(|raw| {
            ParamErr::new("-publishAddonChangeNote", raw, "the change note is empty")
        })
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonChangeNoteFile` is an optional parameter which is used to specify this update's
/// change note.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonChangeNoteFile(pub LaunchPath);

impl TryFrom<String> for PublishAddonChangeNoteFile {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-publishAddonChangeNoteFile", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonPreviewImage` is an optional parameter which you can use to specify the preview
/// image file's path.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonPreviewImage(pub LaunchPath);

impl TryFrom<String> for PublishAddonPreviewImage {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-publishAddonPreviewImage", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-publishAddonScreenshots` is an optional parameter that specifies the directory from where
/// the screenshots should be taken. It is then automatically scanned for all valid image file
/// types (jpg, png, bmp).
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PublishAddonScreenshots(pub LaunchPath);

impl TryFrom<String> for PublishAddonScreenshots {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-publishAddonScreenshots", raw).map(Self)
    }
}

/// These parameters apply to the Workbench executable.
///
/// `-wbBackendLogin` enforces a specific account to log in. The password
/// remains redacted in this crate's diagnostics regardless of how the engine
/// renders its own console log.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WbBackendLogin {
    pub user: ListName,
    pub password: Password,
}

impl TryFrom<(String, String)> for WbBackendLogin {
    type Error = ParamErr<String>;

    fn try_from((user, password): (String, String)) -> Result<Self, Self::Error> {
        let user = ListName::parse("-wbBackendLogin", user)?;
        let password = Password::parse("-wbBackendLogin", password)?;
        Ok(Self { user, password })
    }
}

pub mod localization_editor {

    use crate::{ParamErr, launch::arguments::path::LaunchPath};

    /// A localization string table accepted by the module's build command.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct StringTable(LaunchPath);

    impl StringTable {
        /// The validated `.st` path as engine text.
        #[must_use]
        pub fn as_str(&self) -> &str {
            self.0.as_str()
        }
    }

    impl TryFrom<String> for StringTable {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            let table = LaunchPath::parse_any("-load", raw)?;
            let file_name = table
                .as_str()
                .rsplit(['/', '\\'])
                .next()
                .unwrap_or_default();
            let is_string_table = file_name
                .rsplit_once('.')
                .is_some_and(|(_, extension)| extension.eq_ignore_ascii_case("st"));
            if !is_string_table {
                return Err(ParamErr::new(
                    "-load",
                    table.into_string(),
                    "the localization build input must be a .st string table",
                ));
            }
            Ok(Self(table))
        }
    }

    /// `-saveDir` specifies the (absolute) save directory for the module's `build` command.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct SaveDir(LaunchPath);

    impl SaveDir {
        /// The validated absolute directory as engine text.
        #[must_use]
        pub fn as_str(&self) -> &str {
            self.0.as_str()
        }
    }

    impl TryFrom<String> for SaveDir {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            let path = LaunchPath::parse_any("-saveDir", raw)?;
            if !path.is_absolute() {
                return Err(ParamErr::new(
                    "-saveDir",
                    path.into_string(),
                    "the localization build save directory must be absolute",
                ));
            }
            Ok(Self(path))
        }
    }
}

pub mod navmesh_generator_main {

    use nonempty::NonEmpty;

    use crate::{
        ParamErr,
        launch::arguments::{path::LaunchPath, value::ListName},
    };

    #[derive(Clone, Debug, Eq, PartialEq)]
    pub enum NavmeshProjects {
        All,
        Named(NonEmpty<ListName>),
    }

    /// `-autogenerate` generates the provided world's navmesh.
    ///
    /// Navmesh projects are optional and can be `ALL` to generate all projects.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct Autogenerate {
        pub world: LaunchPath,
        pub projects: Option<NavmeshProjects>,
    }

    impl TryFrom<(String, Option<String>)> for Autogenerate {
        type Error = ParamErr<String>;

        fn try_from((world, projects): (String, Option<String>)) -> Result<Self, Self::Error> {
            let world = LaunchPath::parse_any("-autogenerate", world)?;
            let Some(projects) = projects else {
                return Ok(Self {
                    world,
                    projects: None,
                });
            };
            if projects.eq_ignore_ascii_case("ALL") {
                return Ok(Self {
                    world,
                    projects: Some(NavmeshProjects::All),
                });
            }
            if projects.is_empty() {
                return Err(ParamErr::new(
                    "-autogenerate",
                    projects,
                    "expected at least one navmesh project name",
                ));
            }
            let (head, tail) = match projects.split_once(',') {
                Some((head, tail)) => (
                    ListName::parse("-autogenerate", head)?,
                    tail.split(',')
                        .map(|name| ListName::parse("-autogenerate", name))
                        .collect::<Result<Vec<_>, _>>()?,
                ),
                None => (ListName::parse("-autogenerate", projects)?, Vec::new()),
            };
            Ok(Self {
                world,
                projects: Some(NavmeshProjects::Named(NonEmpty { head, tail })),
            })
        }
    }

    /// `-saveDir` is an optional parameter that defines in which directory the data will be
    /// exported.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct SaveDir(pub LaunchPath);

    impl TryFrom<String> for SaveDir {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            LaunchPath::parse_any("-saveDir", raw).map(Self)
        }
    }
}

pub mod resource_manager {
    use std::fmt::{self, Display, Formatter};

    use nonempty::NonEmpty;

    use crate::{
        ParamErr,
        launch::arguments::{path::LaunchPath, value::ListName},
    };

    #[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
    pub enum PlatformName {
        Pc,
        PcWb,
        XboxOne,
        XboxSeries,
        Ps4,
        Headless,
    }

    impl PlatformName {
        pub const ALL: [Self; 6] = [
            Self::Pc,
            Self::PcWb,
            Self::XboxOne,
            Self::XboxSeries,
            Self::Ps4,
            Self::Headless,
        ];

        #[must_use]
        pub const fn code(self) -> &'static str {
            match self {
                Self::Pc => "PC",
                Self::PcWb => "PC_WB",
                Self::XboxOne => "XBOX_ONE",
                Self::XboxSeries => "XBOX_SERIES",
                Self::Ps4 => "PS4",
                Self::Headless => "HEADLESS",
            }
        }
    }

    impl Display for PlatformName {
        fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
            formatter.write_str(self.code())
        }
    }

    impl TryFrom<String> for PlatformName {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            Self::ALL
                .into_iter()
                .find(|platform| platform.code().eq_ignore_ascii_case(&raw))
                .ok_or_else(|| {
                    ParamErr::new(
                        "-buildData",
                        raw,
                        "expected one of `PC`, `PC_WB`, `XBOX_ONE`, `XBOX_SERIES`, `PS4`, \
                         `HEADLESS`",
                    )
                })
        }
    }

    /// `-buildData` builds all data of one addon in a specified directory. Without addon
    /// specification, it builds data of the current addon (usually a game).
    ///
    /// There are two mandatory parameters: `PlatformName` and `TargetFolder`. The third
    /// parameter, `AddonName`, is not mandatory.
    ///
    /// Possible options for the platform name are PC, `PC_WB`, `XBOX_ONE`, `XBOX_SERIES`, PS4,
    /// HEADLESS.
    ///
    /// Resource database cache file `resourceDatabase.rdb` is being saved after build too. It
    /// contains only the files which are part of the build.
    ///
    /// State of the incremental build progress is being continuously saved every 60 seconds into
    /// `LastBuildInfo.binfo` file. After an unexpected crash, the next build will continue from
    /// this last saved state.
    ///
    /// Note that entire workbench application will be exited when build is completed.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct BuildData {
        pub platform: PlatformName,
        pub target_folder: LaunchPath,
        pub addon: Option<ListName>,
    }

    impl TryFrom<(String, String, Option<String>)> for BuildData {
        type Error = ParamErr<String>;

        fn try_from(
            (platform, target_folder, addon): (String, String, Option<String>),
        ) -> Result<Self, Self::Error> {
            let platform = PlatformName::try_from(platform)?;
            let target_folder = LaunchPath::parse_any("-buildData", target_folder)?;
            let addon = addon
                .map(|addon| ListName::parse("-buildData", addon))
                .transpose()?;
            Ok(Self {
                platform,
                target_folder,
                addon,
            })
        }
    }

    /// `-includeTypes` is an optional parameter used with `-buildData`.
    ///
    /// It specifies a list of file types (separated by a comma) that will be included in data build.
    /// Can be combined together with `-excludeTypes`.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct IncludeTypes(pub NonEmpty<ListName>);

    impl TryFrom<Vec<String>> for IncludeTypes {
        type Error = ParamErr<String>;

        fn try_from(values: Vec<String>) -> Result<Self, Self::Error> {
            parse_types("-includeTypes", values).map(Self)
        }
    }

    /// `-excludeTypes` is an optional parameter used with `-buildData`.
    ///
    /// It specifies a list of file types (separated by a comma) that will not be included in data
    /// build. Can be combined together with `-includeTypes`.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct ExcludeTypes(pub NonEmpty<ListName>);

    impl TryFrom<Vec<String>> for ExcludeTypes {
        type Error = ParamErr<String>;

        fn try_from(values: Vec<String>) -> Result<Self, Self::Error> {
            parse_types("-excludeTypes", values).map(Self)
        }
    }

    fn parse_types(
        parameter: &'static str,
        values: Vec<String>,
    ) -> Result<NonEmpty<ListName>, ParamErr<String>> {
        let mut values = values.into_iter();
        let Some(head) = values.next() else {
            return Err(ParamErr::new(
                parameter,
                String::new(),
                "at least one file type is required",
            ));
        };
        let head = ListName::parse(parameter, head)?;
        let tail = values
            .map(|value| ListName::parse(parameter, value))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(NonEmpty { head, tail })
    }

    /// `-filterPath` is an optional parameter which may be used together with `-buildData` - it
    /// allows to limit data build to only a single folder or file.
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct FilterPath(pub LaunchPath);

    impl TryFrom<String> for FilterPath {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            LaunchPath::parse_any("-filterPath", raw).map(Self)
        }
    }

    /// `-filterTags` is an optional parameter which may be used together with `-buildData` - it
    /// can be used to exclude/include particular files and folders from/to data build.
    ///
    /// It is based on tagging files and folders through the "Build Tags" property which is part
    /// of file/folder import settings. This parameter has a form of a C++ expression where can be
    /// used only string tags and these three operators:
    ///
    /// - `&` - logical AND
    /// - `|` - logical OR
    /// - `!` - logical NOT
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct FilterTags(pub non_empty_string::NonEmptyString);

    impl TryFrom<String> for FilterTags {
        type Error = ParamErr<String>;

        fn try_from(raw: String) -> Result<Self, Self::Error> {
            if raw.chars().any(char::is_control) {
                return Err(ParamErr::new(
                    "-filterTags",
                    raw,
                    "the expression contains a control character",
                ));
            }
            non_empty_string::NonEmptyString::new(raw)
                .map(Self)
                .map_err(|raw| ParamErr::new("-filterTags", raw, "the expression is empty"))
        }
    }
}

pub mod script_editor {

    use crate::{ParamErr, launch::arguments::value::ListName};

    /// string value, default ALL
    ///
    /// `-validate` checks if the game scripts are compilable and returns Workbench application
    /// return code of "-1" when compilation failed and "0" when compilation was successful.
    ///
    /// Value is optional and script configuration name is expected (Configurations can be found
    /// in project settings, it is usually PC, `XBOX_SERIES`, etc).
    #[derive(Clone, Debug, Eq, PartialEq)]
    pub struct Validate(pub Option<ListName>);

    impl TryFrom<Option<String>> for Validate {
        type Error = ParamErr<String>;

        fn try_from(raw: Option<String>) -> Result<Self, Self::Error> {
            raw.map(|raw| ListName::parse("-validate", raw))
                .transpose()
                .map(Self)
        }
    }
}
