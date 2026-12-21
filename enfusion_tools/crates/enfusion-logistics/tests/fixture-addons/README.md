# fixture-addons — the workspace's live-test target projects

The one vendored fixture tree every live suite in the workspace
launches and probes instead of any real mod. It is a library surface of
this crate: `src/testkit/fixtures.rs` (behind the `testkit` feature) exposes
the path/GUID constants and the guards that install a throwaway copy,
and `enfusion-workbench-client` re-exports that module for the suites
above it. Suites launch **scratch copies installed by those guards,
never this checked-in tree** — Workbench writes resource databases and
settings beside whatever it opens. The notes below travel with the
files; they record the constraints under which each fixture was
authored, including the ones that only matter to the NET-API probes in
`enfusion-workbench-client`, and remain binding on the whole tree.

`DuctFixtureCore` is the project the suite opens for readiness and
script-path endpoints. Its script content is a test contract: the
suite addresses `Scripts/Game/DTF_Types.c` by that relative path, and
the script must compile cleanly because the run asserts
`scripts_compiled` and a clean `ValidateScripts`.

`DuctFixtureAssets` is loaded only by campaigns that need its prefab or
world resources. `DTF_MarkerChild.et` inherits `DTF_MarkerBase.et` so the
supported `GetPrefabChildInfo` container reader has real structure to
answer with.

`DuctFixtureBroken` carries a deliberate compile error for
diagnostics-focused tests. The live lifecycle suite copies it but never
loads it; loading it would fail the compile assertions by design.

`DuctFixtureMissions` is the only project here that holds missions. Every
other one holds none, which is what makes them the "no missions to
select" case; this one exists to drive the other two branches of mission
auto-selection. See its section below before changing it.

The addon and resource GUIDs were generated for these fixtures and
reference nothing outside them. Two base-game GUIDs are named from
inside this tree, both content of the dependency every project here
already declares: `58D0FB3206B6F859`, that dependency itself, and
`9DF143A76F5C6460`, the world `DuctFixtureMissions` points its missions
at so an auto-selected launch can complete. Neither is a new dependency;
adding a *third* is worth pausing over.

Grow these projects handler-by-handler as the suite needs new shapes —
locked layers, localization tables, deep hierarchies — instead of
reaching for real project files.

## World fixture (`.ent`): live-verified, engine-authored metadata

`DuctFixtureAssets/Worlds/DTF_SaveTarget.ent` (+ `.ent.meta`) is the
minimal world `docs/workbench-save-quit/` (correction C8) calls for the
save/quit live probes. The `.ent` body (`SubScene {\n}\n`) opens, binds,
edits, and saves cleanly with no `Parent` — confirmed across the 2026-08-11
probe runs.

The checked-in `.ent.meta` is **the engine's own output**, captured
verbatim from a live `RegisterResource` call (probe run 14): the
hand-authored `MetaFileClass { Name … }`-only form this file originally
shipped with was refused by `resourceManager.GetMetaFile` under every
path form tried, which blocked plain save for four probe runs. The
engine-authored form adds the per-platform `Configurations` block with
`ENTResourceClass` entries — the world flavor of the
`EntityTemplateResourceClass` block this addon's `.et.meta` files carry —
and its GUID (`7E023E9F4E689B8D`) is deterministic: two independent
registrations of this file produced the same GUID. A later run (15)
confirmed the checked-in form indexes at launch scan with no live
registration, exactly like a real mod world with committed metadata.

Do not hand-edit `.meta` files in this fixture; if a resource needs new
metadata, delete the `.meta` and capture what a live `RegisterResource`
writes (never call `RegisterResource` on a file whose `.meta` already
exists — that opens a native modal that blocks the whole NET API).

World Editor lifecycle campaigns treat the `.ent` and every sibling
`<stem>_*.layer` file as one bundle. A scratch run may create new layers while
authoring, saving, or saving under a new identity; comparisons normalize layer
names by the suffix after the world stem so bound sources and Save As
destinations can be compared without conflating their different identities.

Resources that also serve launcher or higher-level qualification remain here.
That includes the Particle boundary bundle and World save target; assigning
either to one editor would hide their cross-suite ownership.

## Config fixture (`.conf`): deliberately unregistered

`DuctFixtureCore/Configs/DTF_FixtureConfig.conf` and its backing class
`Scripts/Game/DTF_FixtureConfig.c` exist for the `CONFResourceClass`
branch build 24548213 added to `GetResourceInfo` — a class this handler
could not read before, and one no base-game `.conf` can stand in for
safely (they are packed, shared, and not disposable).

It ships **without a `.meta` on purpose**, unlike every other resource
here. A live-Workbench probe registers it inside the scratch copy — the
modal-free case, since the file has no `.meta` — so the engine authors
the metadata and the probe reports the class, GUID, and body it wrote.
(The original probe, `resource_info_probes_against_live_workbench`, was
removed with `enfusion-workbench-client/tests/live_workbench.rs`; this
fixture still exists for whatever live suite covers `GetResourceInfo`
next.) Follow the process above if that output should later become a
checked-in `.meta`: capture it from a live run, never by hand.

The class is a `configRoot` container with three scalar members, a nested
non-array object (`m_Nested`), and an object array (`m_aItems`) carrying
two real entries. The two structured members exist for issue #86: build
24548213 dropped `ContainerJSONSerializer`'s class-name wrapper for
non-array object values, and an empty `{}` or `[]` cannot tell a wrapped
encoding from a direct one — the earlier fixture could only produce
`editor:{}` and `components:[]`, which proved nothing. Keep both members
populated.

It is part of `DuctFixtureCore`, so it compiles on every live boot and a
syntax error in it fails **all** campaigns through the `scripts_compiled`
assertion, not only the resource probes.

## Texture fixtures (`.png`): suffix classification, also unregistered

`DuctFixtureCore/Textures/` holds three 4×4 PNGs — `DTF_Fixture.png`,
`DTF_Fixture_bn.png`, and `DTF_Fixture_ti.png`. Like the `.conf`, they
ship **without `.meta`**, so a live-Workbench probe can register them the
modal-free way and read back the import type the engine chose. (The
original probe, `export_contract_probes_against_live_workbench`, was
removed with `enfusion-workbench-client/tests/live_workbench.rs`.)

The suffixes are the whole point of the pair. Build 24548213's
`TextureImportTool.c` added `_bn` and `_ti` classifications that steer
`ExportTextureResource`'s auto-fix step, and the unsuffixed file is the
control that shows what "no suffix" resolves to. 4×4 is deliberate:
power-of-two, large enough to survive mip and format handling, small
enough that the whole set is under 400 bytes.

These are the only writable targets the texture export probes touch.

## Material fixture (`.emat`): hand-authored, also unregistered

`DuctFixtureCore/Materials/DTF_FixtureMaterial.emat` is a plain
`MatPBRBasic` written for this suite — original, generic values, nothing
copied from shipped content. `.emat` is a plain-text container, so the
file is readable and editable by hand.

It exists because `BlendMode` and `Cull` (issue #86) live only on
`EMATResourceClass`, and **`GetResourceInfo` cannot reach a packed
base-game material**: it resolves through loose `.meta` files and a
`.pak` build ships none. That was established the hard way — every
address form failed for a real ResourceName read out of the game's own
`Apis.xob`, and the control that settled it was the currently-open world
path, which also answers `Resource not found`. Vendoring or extracting
shipped materials would not have helped; only a loose file does.

Keep `Cull` and `BlendMode` set to non-default enum values. Their whole
purpose is showing that the serializer returns `1` and `7` rather than
`none` and `AlphaBlend`. Do **not** run `ExportMaterialResource` against
any of these files: an edit on a registered material is the standing
NET-API hang hazard, and reading is all the probes need.

There are **three** materials, one per shader class, because the expanded
dump emits a class's entire member set — a field missing from the output
means it is not a member, so no value chosen for one material can surface
another's fields:

| File | Class | Carries |
| --- | --- | --- |
| `DTF_FixtureMaterial.emat` | `MatPBRBasic` | `BlendMode`, `Cull` |
| `DTF_FixtureMaterialMulti.emat` | `MatPBRMulti` | `GlobalMCRMode` |
| `DTF_FixtureMaterialCamo.emat` | `MatPBRCamo` | `CamoBlendMode` |

Those are the four fields issue #86 names. The class names came from
enumerating what the base game's own `.emat` corpus uses (44 distinct
classes across 838 sampled materials, read with this repo's
`game-data-pak list`/`read`) — reading shipped content to learn *which
class to author* is fine; copying it into this tree is not.

## Mission fixture (`Missions/*.conf`): enumeration targets, not a playable scenario

`DuctFixtureMissions` ships two missions, `Missions/DTF_Alpha.conf` and
`Missions/DTF_Bravo.conf`. Two is the whole point. Auto-selection demands
exactly one mission, so the project as vendored is the *ambiguity* case:
`enfusion_logistics::enumerate_missions` returns both, selection
refuses, and the caller is handed both names as candidates.
`src/testkit/fixtures.rs` exports them as `MISSION_RELS`, and a conformance test
there fails if the vendored set and that constant ever disagree — add or
rename a mission and you must refresh the constant.

To drive the *single-mission* branch, remove one of the two from a
scratch copy (`ScratchFixture::project_file`) rather than adding a
third project. The scratch root is per-run and disposable, so the
removal cannot affect anything else.

The header shape is a `SCR_MissionHeader` container carrying `World` and
display members. That class name and member set were learned by reading
the base game's own headers out of `addons/data/data007.pak` with this
repo's `game-data-pak read` — the same "read shipped content to learn
which class to author, never copy it in" rule the material fixtures
follow. Every value here is original.

**Both missions name a base-game world, and that is what lets an
auto-selected launch complete.** `World` is
`{9DF143A76F5C6460}worlds/MP/CTI_Campaign_Eden.ent` — the world the base
game's own `23_Campaign.conf` names, and the one the interactive live
drivers already prove a client loads to completion. Live 2026-08-18
`standalone.start` auto-selected the single remaining mission, reported it
back as the bare relative `Missions/DTF_Alpha.conf`, and reached a
readiness-confirmed start that then stopped cleanly.

They pointed at this tree's own `DTF_SaveTarget.ent` until 2026-08-18, and
stopped at `WorldLoadedNoGameMode` every time: that world is the minimal
`SubScene {}` the save/quit probes use and holds nothing to run. Authoring a
world with a game mode inside this tree would not have avoided naming
base-game content — a game mode entity is a base-game prefab — so the
reference was moved rather than the world rebuilt.

Both missions name the same world on purpose. Only one survives the trim that
drives the single-mission branch, and which one survives is the caller's
choice; leaving the other pointed somewhere unloadable would be a trap.

**No `.meta` is needed, and one would not help.** An earlier reading of this
had the mission blocked on metadata; it is not. A client resolves a bare
relative `Missions/….conf` against the add-on roots with no metadata and no
resource database, which is why `MissionRef::auto` emits that form. Opening
the project in Workbench does write a `resourceDatabase.rdb` beside every
project here, and it does record a GUID for the mission — but it writes no
`.conf.meta`, and a *dedicated* server never loads that database anyway.

**A dedicated server cannot use these missions at all**, which is a property
of the engine rather than of this fixture: it discovers the project but does
not load an unpublished add-on's resources, so nothing inside one can be
named as a scenario. See `docs/LAUNCH_ARGS.md` §8.5.
