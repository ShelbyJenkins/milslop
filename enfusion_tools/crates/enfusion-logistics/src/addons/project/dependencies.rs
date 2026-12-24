//! enfusion-logistics - Dependency graph resolution
//! ======================================================
//!
//! Resolves a project's declared `Dependencies` — direct and transitive —
//! against an already-scanned [`Inventory`], regardless of whether each
//! dependency is a Workshop download or a bare `.gproj` location. Pure
//! graph logic over an already-built `Inventory`: no filesystem access of
//! its own, so callers control exactly which roots get scanned.

use std::{
    collections::{HashSet, VecDeque},
    path::{Path, PathBuf},
};

use crate::{
    AddonLocation, GprojIdentity, Inventory, ModId, addons::inventory::DependencyDiagnostics,
};

/// One dependency GUID resolved to exactly one on-disk location.
#[derive(Clone, Copy, Debug)]
pub struct ResolvedDependency<'a> {
    /// Declared dependency GUID.
    pub guid: ModId,
    /// The single location that resolved it.
    pub location: AddonLocation<'a>,
}

/// A bounded, fail-closed reason the dependency graph can't be trusted.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
#[serde(tag = "kind", rename_all = "snake_case")]
pub enum DependencyFinding {
    /// A declared dependency GUID resolved to no location under any
    /// scanned root.
    Missing {
        /// The unresolved GUID.
        guid: ModId,
    },
    /// A declared dependency GUID resolved to more than one distinct
    /// location, with no way to pick one: multiple Workshop copies, or
    /// multiple bare-`.gproj` copies. One bare `.gproj` among Workshop
    /// copies is *not* ambiguous — the dev copy wins (see
    /// [`resolve_dependencies`]).
    Ambiguous {
        /// The ambiguous GUID.
        guid: ModId,
        /// Every distinct location claiming it.
        locations: Vec<PathBuf>,
    },
    /// A `Dependencies` entry was not sixteen hexadecimal digits.
    MalformedGuid {
        /// The rejected raw text.
        raw: String,
    },
    /// The target project declares no usable GUID, so its provider cannot
    /// be proven unique.
    TargetGuidMissing {
        /// Target `.gproj` whose identity was incomplete or malformed.
        gproj: PathBuf,
    },
    /// The target project's own GUID is also claimed by another location —
    /// the "exactly one provider" proof a GUID-only selection (`-addons
    /// <GUID>`) needs, since a path-qualified `-gproj` selection can't be
    /// fooled by this but a bare GUID can.
    TargetCollision {
        /// The target's own GUID.
        guid: ModId,
        /// The target `.gproj` this resolution was run for.
        canonical: PathBuf,
        /// Every other location also claiming this GUID.
        others: Vec<PathBuf>,
    },
}

impl DependencyFinding {
    pub(crate) fn malformed(entries: &[String]) -> impl Iterator<Item = Self> + '_ {
        entries
            .iter()
            .cloned()
            .map(|raw| Self::MalformedGuid { raw })
    }
}

/// Every dependency GUID resolved for one project, and every reason the
/// resolution can't be trusted.
///
/// Findings are collected exhaustively in one pass rather than stopping at
/// the first — a refusal built from this should name everything wrong at once.
#[derive(Debug)]
pub struct DependencyResolution<'a> {
    /// Every direct or transitive dependency uniquely resolved.
    pub resolved: Vec<ResolvedDependency<'a>>,
    /// Every reason the graph can't be trusted as resolved.
    pub findings: Vec<DependencyFinding>,
}

impl DependencyResolution<'_> {
    /// Whether any finding should block a launch. A caller may still choose
    /// to report [`DependencyFinding::Ambiguous`]-free, resolved-only
    /// results even when this is `true`, but should not treat the launch
    /// as safe.
    #[must_use]
    pub const fn is_blocked(&self) -> bool {
        !self.findings.is_empty()
    }
}

/// Pick the one location a GUID resolves to, or say why it cannot be
/// picked.
///
/// When a GUID resolves to several locations of which exactly one is a bare
/// `.gproj`, that one wins instead of raising
/// [`DependencyFinding::Ambiguous`]: a dev working on a mod they have also
/// published sees both their sibling dev copy and the Workshop download,
/// and the dev copy is the one they mean. Two copies of the *same* kind
/// stay ambiguous either way.
///
/// Shared by [`resolve_dependencies`]'s graph walk and by a caller
/// resolving a single GUID it was handed directly, so the two agree by
/// construction rather than by keeping two copies in step.
pub fn choose_location<'a>(
    guid: ModId,
    locations: &[AddonLocation<'a>],
) -> Result<AddonLocation<'a>, DependencyFinding> {
    match locations {
        [] => Err(DependencyFinding::Missing { guid }),
        [location] => Ok(*location),
        many => {
            let mut bare = many
                .iter()
                .filter(|location| matches!(location, AddonLocation::Gproj(_)));
            if let (Some(only_bare), None) = (bare.next(), bare.next()) {
                Ok(*only_bare)
            } else {
                Err(DependencyFinding::Ambiguous {
                    guid,
                    locations: many
                        .iter()
                        .map(AddonLocation::path)
                        .map(Path::to_path_buf)
                        .collect(),
                })
            }
        }
    }
}

/// Resolve `target`'s direct and transitive dependencies against
/// `inventory`, and prove `target`'s own GUID has exactly one provider.
///
/// When a GUID resolves to several locations of which exactly one is a
/// bare `.gproj`, that one wins instead of raising
/// [`DependencyFinding::Ambiguous`]: a dev working on a mod they have
/// also published sees both their sibling dev copy and the Workshop
/// download, and the dev copy is the one they mean.
///
/// `target_gproj` must be the canonical path of the `.gproj` `target` was
/// read from — it is compared against `inventory`'s locations to tell the
/// target apart from another claimant of the same GUID.
#[must_use]
pub fn resolve_dependencies<'a>(
    target_gproj: &Path,
    target: &GprojIdentity,
    inventory: &'a Inventory,
) -> DependencyResolution<'a> {
    resolve_with_chooser(target_gproj, target, inventory, &mut KindChooser, true)
}

/// The graph walk behind [`resolve_dependencies`], parameterized over the
/// per-GUID location choice and over whether claimants of the target's own
/// GUID are checked here.
///
/// One walk, two callers: the public resolver keeps [`choose_location`]'s
/// kind-based precedence and counts every claimant of the target's GUID,
/// while the launch preflight substitutes root-class-aware precedence (the
/// store outranks the sources feeding it) and runs its own collision proof
/// afterwards over engine-visible roots only — a published copy of the
/// project sitting in a source the engine never searches is the normal
/// state of developing a released mod, not a collision.
pub trait ChooseLocation {
    /// Pick the one location a GUID resolves to, or say why it cannot be
    /// picked.
    fn choose<'a>(
        &mut self,
        guid: ModId,
        locations: &[AddonLocation<'a>],
    ) -> Result<AddonLocation<'a>, DependencyFinding>;
}

/// The kind-based precedence [`choose_location`] applies, as a chooser.
struct KindChooser;

impl ChooseLocation for KindChooser {
    fn choose<'a>(
        &mut self,
        guid: ModId,
        locations: &[AddonLocation<'a>],
    ) -> Result<AddonLocation<'a>, DependencyFinding> {
        choose_location(guid, locations)
    }
}

pub fn resolve_with_chooser<'a>(
    target_gproj: &Path,
    target: &GprojIdentity,
    inventory: &'a Inventory,
    chooser: &mut dyn ChooseLocation,
    check_target_collision: bool,
) -> DependencyResolution<'a> {
    let mut findings: Vec<_> =
        DependencyFinding::malformed(&target.malformed_dependencies).collect();

    let mut visited: HashSet<ModId> = HashSet::new();

    if target.guid.is_none() {
        findings.push(DependencyFinding::TargetGuidMissing {
            gproj: target_gproj.to_path_buf(),
        });
    }

    if let Some(target_guid) = target.guid {
        visited.insert(target_guid);
        if check_target_collision {
            let target_container = target_gproj.parent().unwrap_or(target_gproj);
            let others: Vec<PathBuf> = inventory
                .locate_any(target_guid)
                .filter(|location| location.path() != target_container)
                .map(|location| location.path().to_path_buf())
                .collect();
            if !others.is_empty() {
                findings.push(DependencyFinding::TargetCollision {
                    guid: target_guid,
                    canonical: target_gproj.to_path_buf(),
                    others,
                });
            }
        }
    }

    let mut queue: VecDeque<ModId> = target.dependencies.iter().copied().collect();
    let mut resolved = Vec::new();
    while let Some(guid) = queue.pop_front() {
        if !visited.insert(guid) {
            continue;
        }
        let locations: Vec<AddonLocation<'a>> = inventory.locate_any(guid).collect();
        let chosen = match chooser.choose(guid, &locations) {
            Ok(chosen) => chosen,
            Err(finding) => {
                findings.push(finding);
                continue;
            }
        };
        findings.extend(DependencyFinding::malformed(
            chosen.malformed_dependencies(),
        ));
        resolved.push(ResolvedDependency {
            guid,
            location: chosen,
        });
        for next in chosen.dependency_ids() {
            if !visited.contains(&next) {
                queue.push_back(next);
            }
        }
    }

    DependencyResolution { resolved, findings }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::unwrap_used,
    reason = "fixture construction and assertions stop immediately with dependency-specific context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::{id, write_gproj, write_installed};
    use std::fs;

    fn identity(guid: &str, dependencies: &[&str]) -> GprojIdentity {
        GprojIdentity {
            id: None,
            guid: Some(id(guid)),
            dependencies: dependencies
                .iter()
                .map(|dependency| id(dependency))
                .collect(),
            malformed_dependencies: Vec::new(),
        }
    }

    #[test]
    fn resolves_a_direct_and_transitive_chain_across_bare_gproj_locations() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        write_gproj(
            &root.join("B"),
            "B.gproj",
            "1111111111111111",
            &["2222222222222222"],
        );
        write_gproj(&root.join("C"), "C.gproj", "2222222222222222", &[]);

        let inventory = Inventory::scan(root);
        let target = identity("0000000000000000", &["1111111111111111"]);
        let target_gproj = root.join("Target.gproj");

        let resolution = resolve_dependencies(&target_gproj, &target, &inventory);
        assert!(resolution.findings.is_empty(), "{:?}", resolution.findings);
        let resolved_guids: Vec<ModId> = resolution.resolved.iter().map(|r| r.guid).collect();
        assert_eq!(
            resolved_guids,
            vec![id("1111111111111111"), id("2222222222222222")]
        );
    }

    #[test]
    fn reports_a_missing_dependency() {
        let temp = tempfile::tempdir().expect("temp dir");
        let inventory = Inventory::scan(temp.path());
        let target = identity("0000000000000000", &["1111111111111111"]);
        let resolution =
            resolve_dependencies(&temp.path().join("Target.gproj"), &target, &inventory);
        assert_eq!(
            resolution.findings,
            vec![DependencyFinding::Missing {
                guid: id("1111111111111111")
            }]
        );
    }

    #[test]
    fn reports_an_ambiguous_dependency_across_two_roots() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root_a = temp.path().join("a");
        let root_b = temp.path().join("b");
        write_gproj(&root_a.join("B"), "B.gproj", "1111111111111111", &[]);
        write_gproj(&root_b.join("B"), "B.gproj", "1111111111111111", &[]);

        let inventory = Inventory::scan_with(root_a.as_path(), [root_b.as_path()]);
        let target = identity("0000000000000000", &["1111111111111111"]);
        let resolution =
            resolve_dependencies(&temp.path().join("Target.gproj"), &target, &inventory);
        assert_eq!(resolution.findings.len(), 1);
        assert!(matches!(
            &resolution.findings[0],
            DependencyFinding::Ambiguous { guid, locations }
                if *guid == id("1111111111111111") && locations.len() == 2
        ));
    }

    #[test]
    fn a_single_bare_gproj_wins_over_a_workshop_copy_of_the_same_guid() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        write_installed(root, "Published", "1111111111111111");
        write_gproj(
            &root.join("DevCopy"),
            "DevCopy.gproj",
            "1111111111111111",
            &[],
        );

        let inventory = Inventory::scan(root);
        let target = identity("0000000000000000", &["1111111111111111"]);
        let resolution = resolve_dependencies(&root.join("Target.gproj"), &target, &inventory);
        assert!(resolution.findings.is_empty(), "{:?}", resolution.findings);
        assert_eq!(resolution.resolved.len(), 1);
        assert!(matches!(
            resolution.resolved[0].location,
            AddonLocation::Gproj(_)
        ));
    }

    #[test]
    fn two_bare_gproj_copies_are_still_ambiguous() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        for name in ["DevCopyA", "DevCopyB"] {
            write_gproj(
                &root.join(name),
                &format!("{name}.gproj"),
                "1111111111111111",
                &[],
            );
        }

        let inventory = Inventory::scan(root);
        let target = identity("0000000000000000", &["1111111111111111"]);
        let resolution = resolve_dependencies(&root.join("Target.gproj"), &target, &inventory);
        assert!(matches!(
            &resolution.findings[..],
            [DependencyFinding::Ambiguous { .. }]
        ));
    }

    #[test]
    fn reports_a_target_collision() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        fs::create_dir(root.join("Target")).unwrap();
        let target_gproj = write_gproj(
            &root.join("Target"),
            "Target.gproj",
            "0000000000000000",
            &[],
        );
        let canonical_target_gproj =
            fs::canonicalize(&target_gproj).expect("canonicalize fixture target .gproj");
        fs::create_dir(root.join("Impostor")).unwrap();
        write_gproj(
            &root.join("Impostor"),
            "Impostor.gproj",
            "0000000000000000",
            &[],
        );

        let inventory = Inventory::scan(root);
        let target = identity("0000000000000000", &[]);
        let resolution = resolve_dependencies(&canonical_target_gproj, &target, &inventory);
        assert_eq!(resolution.findings.len(), 1);
        assert!(matches!(
            &resolution.findings[0],
            DependencyFinding::TargetCollision { guid, others, .. }
                if *guid == "0000000000000000".parse().unwrap() && others.len() == 1
        ));
    }

    #[test]
    fn folds_malformed_dependency_entries_into_findings() {
        let temp = tempfile::tempdir().expect("temp dir");
        let inventory = Inventory::scan(temp.path());
        let mut target = identity("0000000000000000", &[]);
        target.malformed_dependencies.push("not-a-guid".to_string());
        let resolution =
            resolve_dependencies(&temp.path().join("Target.gproj"), &target, &inventory);
        assert_eq!(
            resolution.findings,
            vec![DependencyFinding::MalformedGuid {
                raw: "not-a-guid".to_string()
            }]
        );
    }

    #[test]
    fn a_target_without_a_guid_is_blocked_with_its_project_path() {
        let temp = tempfile::tempdir().expect("temp dir");
        let target_gproj = temp.path().join("Target.gproj");
        let inventory = Inventory::scan(temp.path());

        let resolution = resolve_dependencies(&target_gproj, &GprojIdentity::default(), &inventory);

        assert!(resolution.is_blocked());
        assert_eq!(
            resolution.findings,
            vec![DependencyFinding::TargetGuidMissing {
                gproj: target_gproj
            }]
        );
    }

    #[test]
    fn malformed_transitive_dependencies_are_retained_as_findings() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_gproj(
            &temp.path().join("Dependency"),
            "Dependency.gproj",
            "1111111111111111",
            &["not-a-guid"],
        );
        let inventory = Inventory::scan(temp.path());
        let target = identity("0000000000000000", &["1111111111111111"]);

        let resolution =
            resolve_dependencies(&temp.path().join("Target.gproj"), &target, &inventory);

        assert_eq!(resolution.resolved.len(), 1);
        assert_eq!(
            resolution.findings,
            vec![DependencyFinding::MalformedGuid {
                raw: "not-a-guid".to_owned()
            }]
        );
    }

    #[test]
    fn choose_location_takes_a_lone_location_of_either_kind() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        fs::create_dir(root.join("B")).unwrap();
        write_gproj(&root.join("B"), "B.gproj", "1111111111111111", &[]);
        write_installed(root, "Other", "2222222222222222");
        let inventory = Inventory::scan(root);

        for raw in ["1111111111111111", "2222222222222222"] {
            let guid: ModId = raw.parse().unwrap();
            let locations: Vec<AddonLocation<'_>> = inventory.locate_any(guid).collect();
            assert_eq!(locations.len(), 1, "fixture should provide one location");
            assert!(choose_location(guid, &locations).is_ok());
        }
    }

    #[test]
    fn a_self_referential_cycle_terminates_without_a_finding() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path();
        fs::create_dir(root.join("B")).unwrap();
        // B depends on itself, and on A (the target) — both already visited.
        write_gproj(
            &root.join("B"),
            "B.gproj",
            "1111111111111111",
            &["1111111111111111", "0000000000000000"],
        );

        let inventory = Inventory::scan(root);
        let target = identity("0000000000000000", &["1111111111111111"]);
        let resolution = resolve_dependencies(&root.join("Target.gproj"), &target, &inventory);
        assert!(resolution.findings.is_empty(), "{:?}", resolution.findings);
        assert_eq!(resolution.resolved.len(), 1);
    }
}
