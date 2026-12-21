//! Startup parameters are command line interface (CLI) arguments that go after the executable's
//! name in order to set options; e.g. `ArmaReforgerSteam.exe -window` to start the game in windowed
//! mode.
//!
//! Startup parameters' names are case-insensitive - e.g. `-logstats` and `-LogSTATS` are identical.
//!
//! Spaces in parameter values must be wrapped in quotations - e.g.
//! `-addonDownloadDir "E:\\Arma Addons"`.

pub mod addons;
pub mod display;
pub mod engine;
mod error;
pub mod logging;
pub mod network;
pub mod path;
pub mod scripting;
pub mod session;
pub mod simulation;
pub mod value;
pub mod workbench;

pub use error::ParamErr;

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::unreachable,
    reason = "parameter-boundary tests use fail-fast extraction to keep each table row focused on its contract"
)]
mod tests {
    use std::{
        net::{IpAddr, Ipv4Addr},
        time::Duration,
    };

    use super::{
        addons, display, engine, logging, network, path, scripting, session, simulation, value,
        workbench,
    };
    use crate::ParamErr;

    macro_rules! assert_text_enum_contract {
        ($type:ty, $parameter:literal) => {{
            for expected in <$type>::ALL {
                let canonical = expected.code();
                assert_eq!(expected.to_string(), canonical);
                assert_eq!(
                    <$type>::try_from(canonical.to_ascii_uppercase())
                        .expect("a documented code parses case-insensitively"),
                    expected
                );
            }

            let raw = "not-a-known-value".to_string();
            let error = <$type>::try_from(raw.clone()).expect_err("an unknown code is refused");
            assert_eq!(error.parameter, $parameter);
            assert_eq!(error.value, raw);
            assert!(
                error.message.starts_with("expected one of"),
                "the rejection names the accepted domain: {error:?}"
            );
        }};
    }

    #[test]
    fn every_text_enum_round_trips_its_documented_codes_and_rejects_unknowns() {
        assert_text_enum_contract!(display::Language, "-language");
        assert_text_enum_contract!(engine::FreezeCheckMode, "-freezeCheckMode");
        assert_text_enum_contract!(engine::Minidump, "-minidump");
        assert_text_enum_contract!(logging::LogLevel, "-logLevel");
        assert_text_enum_contract!(logging::LogTime, "-logTime");
        assert_text_enum_contract!(scripting::VmErrorMode, "-VMErrorMode");
        assert_text_enum_contract!(workbench::WbModule, "-wbModule");
        assert_text_enum_contract!(workbench::resource_manager::PlatformName, "-buildData");
    }

    #[test]
    fn disabled_and_optional_numeric_values_keep_zero_distinct_from_positive_values() {
        let disabled = engine::FreezeCheck::try_from(0).expect("zero disables freeze checks");
        assert_eq!(disabled, engine::FreezeCheck::Disabled);
        assert_eq!(disabled.wait(), None);
        assert_eq!(disabled.to_string(), "0");

        let bounded = engine::FreezeCheck::try_from(engine::FreezeCheck::MAX_SECONDS)
            .expect("the maximum freeze-check delay is inclusive");
        assert_eq!(u16::from(bounded), engine::FreezeCheck::MAX_SECONDS);
        assert_eq!(bounded.wait(), Some(Duration::from_secs(600)));
        assert_eq!(
            engine::FreezeCheck::try_from(601),
            Err(ParamErr::new(
                "-freezeCheck",
                601,
                "expected a time in seconds between 0 and 600"
            ))
        );

        assert_eq!(network::Nds::from(0), network::Nds::Disabled);
        assert_eq!(u16::from(network::Nds::from(7)), 7);
        assert_eq!(simulation::AiLimit::from(-1), simulation::AiLimit::Disabled);
        assert_eq!(simulation::AiLimit::from(0), simulation::AiLimit::Disabled);
        let ai = simulation::AiLimit::from(7);
        assert_eq!(ai.ceiling().map(simulation::AiCeiling::get), Some(7));
        assert_eq!(i32::from(ai), 7);
    }

    #[test]
    fn bounded_numeric_types_accept_their_edges_and_refuse_the_nearest_outsiders() {
        for value in [network::NwkResolution::MIN, network::NwkResolution::MAX] {
            assert_eq!(
                network::NwkResolution::new(value)
                    .expect("a documented edge is inclusive")
                    .get(),
                value
            );
        }
        for value in [
            network::NwkResolution::MIN - 1,
            network::NwkResolution::MAX + 1,
        ] {
            let error = network::NwkResolution::new(value).expect_err("outside the range");
            assert_eq!((error.parameter, error.value), ("-nwkResolution", value));
        }

        assert_eq!(network::RplVcons::new(0).expect("zero is allowed").get(), 0);
        assert_eq!(network::RplVcons::new(200).expect("maximum").get(), 200);
        assert_eq!(
            network::RplVcons::new(201)
                .expect_err("past maximum")
                .parameter,
            "-rpl-vcons"
        );

        for value in [
            network::StaggeringBudget::MIN,
            network::StaggeringBudget::MAX,
        ] {
            assert_eq!(
                network::StaggeringBudget::new(value)
                    .expect("a documented edge is inclusive")
                    .get(),
                value
            );
        }
        for value in [0, network::StaggeringBudget::MAX + 1] {
            let error = network::StaggeringBudget::new(value).expect_err("outside the range");
            assert_eq!((error.parameter, error.value), ("-staggeringBudget", value));
        }

        assert_eq!(
            network::StreamingBudget::new(network::StreamingBudget::MIN)
                .expect("minimum")
                .get(),
            network::StreamingBudget::MIN
        );
        assert_eq!(
            network::StreamingBudget::new(network::StreamingBudget::MIN - 1)
                .expect_err("below minimum")
                .parameter,
            "-streamingBudget"
        );

        for value in [network::StreamsDelta::MIN, network::StreamsDelta::MAX] {
            assert_eq!(
                network::StreamsDelta::new(value)
                    .expect("a documented edge is inclusive")
                    .get(),
                value
            );
        }
        for value in [0, network::StreamsDelta::MAX + 1] {
            let error = network::StreamsDelta::new(value).expect_err("outside the range");
            assert_eq!((error.parameter, error.value), ("-streamsDelta", value));
        }

        assert_eq!(
            simulation::AiCeiling::new(simulation::AiCeiling::MAX)
                .expect("the signed engine maximum is inclusive")
                .get(),
            simulation::AiCeiling::MAX
        );
        for value in [0, simulation::AiCeiling::MAX + 1] {
            let error = simulation::AiCeiling::new(value).expect_err("outside the engine field");
            assert_eq!((error.parameter, error.value), ("-aiLimit", value));
        }
    }

    #[test]
    fn lexical_values_reject_ambiguous_or_unemittable_text_and_redact_credentials() {
        let relative = path::LaunchPath::parse_any("-path", r"folder\file")
            .expect("a backslash alone is a legal Linux file-name character");
        assert_eq!(relative.platform(), path::Platform::Linux);
        assert!(!relative.is_absolute());

        let windows = path::LaunchPath::parse_any("-path", r"C:\valid\file.txt")
            .expect("a legal absolute Windows path");
        assert_eq!(windows.platform(), path::Platform::Windows);
        assert!(windows.is_absolute());

        let unix = path::LaunchPath::parse_any("-path", "/valid/file.txt")
            .expect("a legal absolute Unix path");
        assert_eq!(unix.platform(), path::Platform::Linux);
        assert!(unix.is_absolute());

        for (raw, message) in [
            ("", "the path is empty"),
            ("a\0b", "the path contains a NUL"),
            ("a\nb", "the path contains a control character"),
            (
                r"C:\bad<name>\file.txt",
                "a path component is not a legal Windows file name",
            ),
            (
                r"C:\CON\file.txt",
                "a path component is not a legal Windows file name",
            ),
            (
                r"C:\valid\name.",
                "a path component is not a legal Windows file name",
            ),
            (
                r"\\?\C:\valid\file.txt",
                r"the path uses a verbatim \\?\ prefix; pass the plain spelling",
            ),
            (
                r"\\.\PIPE\reforger",
                r"the path uses the \\.\ device namespace",
            ),
        ] {
            let error = path::LaunchPath::parse_any("-path", raw)
                .expect_err("an invalid lexical path is refused");
            assert_eq!(
                (error.parameter, error.value.as_str(), error.message),
                ("-path", raw, message)
            );
        }

        let comma = path::ListPath::parse_any("-addonsDir", "one,two")
            .expect_err("a comma would split one path into two entries");
        assert_eq!(comma.parameter, "-addonsDir");
        assert_eq!(
            comma.message,
            "the path contains a comma, which separates entries in this parameter"
        );

        for (raw, message) in [
            ("", "the name is empty"),
            (" padded", "the name has surrounding whitespace"),
            ("padded ", "the name has surrounding whitespace"),
            (
                "one,two",
                "the name contains a comma, which separates entries in this parameter",
            ),
            ("line\nbreak", "the name contains a control character"),
        ] {
            let error = value::ListName::parse("-name", raw)
                .expect_err("an ambiguous list name is refused");
            assert_eq!(
                (error.parameter, error.value.as_str(), error.message),
                ("-name", raw, message)
            );
        }

        let password = value::Password::parse("-password", "top-secret")
            .expect("a nonempty credential is emittable");
        assert_eq!(password.expose(), "top-secret");
        assert_eq!(password.to_string(), "<redacted>");
        assert_eq!(format!("{password:?}"), "Password(<redacted>)");

        for raw in ["", "top-secret\0suffix"] {
            let error = value::Password::parse("-password", raw)
                .expect_err("an unemittable credential is refused");
            assert_eq!(error.parameter, "-password");
            assert_eq!(error.value, "<redacted>");
            assert!(
                !error.to_string().contains("top-secret"),
                "credential errors never retain the supplied secret"
            );
        }
    }

    #[test]
    fn pinned_platform_parsing_overrides_the_spelling_and_shares_windows_legality() {
        let pinned_windows = path::LaunchPath::parse_windows("-path", "configs/server.json")
            .expect("a Windows-pinned relative spelling");
        assert_eq!(pinned_windows.platform(), path::Platform::Windows);
        assert!(!pinned_windows.is_absolute());

        let pinned_linux = path::LaunchPath::parse_linux("-path", r"C:\server\config.json")
            .expect("one odd component is still a legal Linux name");
        assert_eq!(pinned_linux.platform(), path::Platform::Linux);
        assert!(
            !pinned_linux.is_absolute(),
            "a Windows spelling pinned to Linux must not read as absolute"
        );
        assert!(
            path::LaunchPath::parse_linux("-path", "/opt/reforger/server.json")
                .expect("a legal absolute Unix path")
                .is_absolute()
        );

        for raw in [r"\\?\C:\valid\file.txt", r"C:\bad<name>\file.txt"] {
            path::LaunchPath::parse_windows("-path", raw)
                .expect_err("Windows-pinned parsing enforces the same legality");
        }
    }

    #[test]
    fn list_parameters_distinguish_omission_from_an_explicit_empty_list() {
        let guid = addons::AddonId::parse("-addons", "AAAAAAAAAAAAAAAA")
            .expect("the planning layer GUID boundary accepts its canonical form");
        assert!(matches!(guid, addons::AddonId::Guid(_)));
        assert_eq!(guid.to_string(), "AAAAAAAAAAAAAAAA");
        let name = addons::AddonId::parse("-addons", "CheckoutName")
            .expect("a non-GUID remains a validated fallback name");
        assert!(matches!(name, addons::AddonId::Name(_)));

        let no_addons = addons::Addons::try_from(Vec::new()).expect_err("empty add-on list");
        assert_eq!(
            no_addons,
            ParamErr::new("-addons", String::new(), "at least one mod ID is required")
        );
        let no_dirs = addons::AddonsDir::try_from(Vec::new()).expect_err("empty directory list");
        assert_eq!(
            no_dirs,
            ParamErr::new(
                "-addonsDir",
                String::new(),
                "at least one directory is required"
            )
        );

        assert_eq!(
            simulation::DisableNavmeshStreaming::try_from(None)
                .expect("omission means all projects"),
            simulation::DisableNavmeshStreaming::All
        );
        let empty = simulation::DisableNavmeshStreaming::try_from(Some(Vec::new()))
            .expect_err("an explicit empty list is not omission");
        assert_eq!(empty.parameter, "-disableNavmeshStreaming");
        assert_eq!(
            empty.message,
            "the navmesh project list is empty; omit it to disable streaming on all worlds"
        );

        let projects = simulation::DisableNavmeshStreaming::try_from(Some(vec![
            "Soldiers".to_string(),
            "Vehicles".to_string(),
        ]))
        .expect("two named projects");
        let simulation::DisableNavmeshStreaming::Projects(projects) = projects else {
            unreachable!("an explicit nonempty list remains named")
        };
        assert_eq!(projects.head.as_str(), "Soldiers");
        assert_eq!(
            projects.tail.first().map(value::ListName::as_str),
            Some("Vehicles")
        );

        let no_types = workbench::resource_manager::IncludeTypes::try_from(Vec::new())
            .expect_err("empty include list");
        assert_eq!(no_types.parameter, "-includeTypes");
        assert_eq!(no_types.message, "at least one file type is required");
        let no_types = workbench::resource_manager::ExcludeTypes::try_from(Vec::new())
            .expect_err("empty exclude list");
        assert_eq!(no_types.parameter, "-excludeTypes");
    }

    #[test]
    fn session_parsers_preserve_optional_states_and_specific_rejections() {
        assert_eq!(
            session::LoadSessionSave::try_from(None)
                .expect("omission asks for the newest save")
                .0,
            None
        );
        let save = session::LoadSessionSave::try_from(Some(
            "67e55044-10b1-426f-9247-bb680e5fe0c8".to_string(),
        ))
        .expect("a UUID save id");
        assert_eq!(
            save.0.map(|id| id.to_string()).as_deref(),
            Some("67e55044-10b1-426f-9247-bb680e5fe0c8")
        );
        let malformed = session::LoadSessionSave::try_from(Some("latest".to_string()))
            .expect_err("a named save is not a UUID");
        assert_eq!(malformed.parameter, "-loadSessionSave");

        assert_eq!(
            session::Autoreload::try_from("DISABLED".to_string()).expect("case-insensitive"),
            session::Autoreload::Disabled
        );
        let reload = session::Autoreload::try_from("15".to_string()).expect("seconds");
        assert_eq!(reload, session::Autoreload::After(15));
        assert_eq!(reload.delay(), Some(Duration::from_secs(15)));
        assert_eq!(reload.to_string(), "15");
        assert_eq!(
            session::Autoreload::try_from("soon".to_string())
                .expect_err("not seconds")
                .message,
            "expected a delay in seconds, or `disabled`"
        );

        let limits = session::PlayerLimits::try_from("US:32,USSR:16".to_string())
            .expect("two faction limits");
        assert_eq!(limits.0.head.to_string(), "US:32");
        assert_eq!(
            limits.0.tail.first().map(ToString::to_string).as_deref(),
            Some("USSR:16")
        );

        let empty = session::PlayerLimits::try_from(String::new())
            .expect_err("an empty list is rejected at the list boundary");
        assert_eq!(
            empty.message,
            "expected at least one `FactionKey:Number` entry"
        );
        let missing_colon =
            session::PlayerLimits::try_from("US".to_string()).expect_err("a faction needs a count");
        assert_eq!(
            missing_colon.message,
            "expected `FactionKey:Number`, with entries separated by a comma"
        );
        let bad_count = session::PlayerLimits::try_from("US:many".to_string())
            .expect_err("the count is numeric");
        assert_eq!(
            bad_count.message,
            "the player count after the colon is not a whole number"
        );
    }

    #[test]
    fn localization_job_inputs_validate_extension_and_absolute_output_before_launch() {
        let table = workbench::localization_editor::StringTable::try_from(
            "Localization/Strings.ST".to_string(),
        )
        .expect("the extension is case-insensitive");
        assert_eq!(table.as_str(), "Localization/Strings.ST");
        let wrong_extension = workbench::localization_editor::StringTable::try_from(
            "Localization/Strings.csv".to_string(),
        )
        .expect_err("the localization build accepts only string tables");
        assert_eq!(wrong_extension.parameter, "-load");
        assert_eq!(
            wrong_extension.message,
            "the localization build input must be a .st string table"
        );

        let save = workbench::localization_editor::SaveDir::try_from(r"C:\out\strings".to_string())
            .expect("a Windows absolute path is accepted on every host");
        assert_eq!(save.as_str(), r"C:\out\strings");
        let relative = workbench::localization_editor::SaveDir::try_from("out/strings".to_string())
            .expect_err("the build output must be absolute");
        assert_eq!(
            relative.message,
            "the localization build save directory must be absolute"
        );
    }

    #[test]
    fn navmesh_job_inputs_distinguish_omitted_all_named_and_empty_project_sets() {
        let no_projects = workbench::navmesh_generator_main::Autogenerate::try_from((
            "Worlds/Test.ent".to_string(),
            None,
        ))
        .expect("omitting projects keeps them absent");
        assert_eq!(no_projects.projects, None);

        let all_projects = workbench::navmesh_generator_main::Autogenerate::try_from((
            "Worlds/Test.ent".to_string(),
            Some("all".to_string()),
        ))
        .expect("ALL is case-insensitive");
        assert_eq!(
            all_projects.projects,
            Some(workbench::navmesh_generator_main::NavmeshProjects::All)
        );

        let named_request = workbench::navmesh_generator_main::Autogenerate::try_from((
            "Worlds/Test.ent".to_string(),
            Some("Soldiers,Vehicles".to_string()),
        ))
        .expect("named navmesh projects");
        let Some(workbench::navmesh_generator_main::NavmeshProjects::Named(project_names)) =
            named_request.projects
        else {
            unreachable!("a named request remains named")
        };
        assert_eq!(project_names.head.as_str(), "Soldiers");
        assert_eq!(
            project_names.tail.first().map(value::ListName::as_str),
            Some("Vehicles")
        );

        let empty = workbench::navmesh_generator_main::Autogenerate::try_from((
            "Worlds/Test.ent".to_string(),
            Some(String::new()),
        ))
        .expect_err("an explicit empty project list is not omission");
        assert_eq!(empty.message, "expected at least one navmesh project name");
        let trailing = workbench::navmesh_generator_main::Autogenerate::try_from((
            "Worlds/Test.ent".to_string(),
            Some("Soldiers,".to_string()),
        ))
        .expect_err("a trailing separator creates an empty name");
        assert_eq!(trailing.message, "the name is empty");
    }

    #[test]
    fn publishing_and_filter_inputs_reject_unemittable_or_ambiguous_text() {
        let note = workbench::PublishAddonChangeNote::try_from("fixed things".to_string())
            .expect("a nonempty change note");
        assert_eq!(note.as_str(), "fixed things");
        assert_eq!(
            workbench::PublishAddonChangeNote::try_from(String::new())
                .expect_err("empty note")
                .message,
            "the change note is empty"
        );
        assert_eq!(
            workbench::PublishAddonChangeNote::try_from("line\0tail".to_string())
                .expect_err("NUL cannot cross argv")
                .message,
            "the change note contains a NUL and cannot be emitted"
        );

        let version = workbench::PublishAddonVersion::try_from("1.2.3".to_string())
            .expect("the planning layer version boundary accepts a printable version");
        assert_eq!(version.0.to_string(), "1.2.3");
        let invalid_version = workbench::PublishAddonVersion::try_from(" 1.2.3".to_string())
            .expect_err("surrounding whitespace is not a Workshop version");
        assert_eq!(invalid_version.parameter, "-publishAddonVersion");
        assert_eq!(
            invalid_version.message,
            "expected a Workshop version: printable, trimmed, at most 128 bytes"
        );

        let tags = workbench::resource_manager::FilterTags::try_from("tag_a&!tag_b".to_string())
            .expect("a printable expression");
        assert_eq!(tags.0.as_str(), "tag_a&!tag_b");
        assert_eq!(
            workbench::resource_manager::FilterTags::try_from(String::new())
                .expect_err("empty expression")
                .message,
            "the expression is empty"
        );
        assert_eq!(
            workbench::resource_manager::FilterTags::try_from("tag\nother".to_string())
                .expect_err("control character")
                .message,
            "the expression contains a control character"
        );
    }

    #[test]
    fn debugger_parser_accepts_localhost_and_ip_literals_without_name_resolution() {
        assert_eq!(
            scripting::Debugger::try_from("LOCALHOST".to_string()).expect("localhost alias"),
            scripting::Debugger(IpAddr::V4(Ipv4Addr::LOCALHOST))
        );
        assert_eq!(
            scripting::Debugger::try_from("::1".to_string())
                .expect("IPv6 literal")
                .0,
            "::1".parse::<IpAddr>().expect("test literal")
        );
        let error = scripting::Debugger::try_from("example.test".to_string())
            .expect_err("host names are not silently resolved");
        assert_eq!(error.parameter, "-debugger");
        assert_eq!(error.message, "expected an IP address, or `localhost`");
    }
}
