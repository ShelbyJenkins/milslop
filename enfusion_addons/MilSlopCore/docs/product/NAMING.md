# Mil Slop Vocabulary and Remaining Renames

This page owns the agreed vocabulary and unapplied naming work. Current code
still calls a gameplay variant a `mode`; the agreed replacement is **sport**.
The arena rename, the shared warm-up authoring, and the matchup rename of the
authoring surface are implemented.

## Vocabulary

A **sport** is one gameplay variant with its own rules, setup, matchup type,
and arenas. Its factory creates one module per match. The distinct word avoids
confusing it with Enfusion's engine-level `SCR_BaseGameMode`, which hosts the
complete product.

A **ruleset** is the name of the rules a matchup type plays, such as
`timed-team-deathmatch`. It appears in logs, results and derived matchup IDs.

An **arena** is an authored venue with a stable ID, bounded play area, and
spawn routing. A **matchup** pairs an arena with a mode and the teams that
play it, and owns the policy that depends on all three: bot convene marker,
warm-up area, spawn policy, environment, RainbowVeil overrides,
playlist listing order, cooldown, and activation. A **match** is one playthrough of a
matchup. The **playlist** is the world's rotation of enabled matchups.

Workbench, the prefabs, and the authoring documentation say matchup. Core's
compiled contract still calls the same thing a playlist entry
(`MS_PlaylistEntry`, `m_sPlaylistEntryId`); that is the host's view of a
matchup, and the Everon compiler fills it from the matchup's effective ID.
"Playlist" on its own always means the whole rotation, never one item.

Keep `ruleset`, `matchup`, and `match`. They already distinguish the concepts
they name. This plan does not require moving project roots or changing
published IDs.

## Remaining naming work

Rename the gameplay-variant family consistently across Core, Everon, and AL:
mode definitions, modules, factories, catalogs, join state, IDs, authoring roots,
compilers, contract node kinds, and matching test types use `Sport`/`sport`.
Enfusion's game-mode classes and the engine-level composition keep their native
names. Update source, resource text, authored worlds, and live documentation in
one coordinated pass.

Rename Core's compiled playlist-entry family (`MS_PlaylistEntry`,
`MS_PlaylistSelector`'s entry fields, `MS_MatchContext.m_sPlaylistEntryId`,
and the matching test types) to matchup in one pass, together with every log
field that prints the ID. `MS_Playlist` itself keeps its name.

The RainbowVeil authored `Zone ID` label may become `Arena ID` where consumed
as an arena identity. Leave shape names such as `RV_ZoneShape`, `RV_ZonePolygon`,
and `RV_ZoneCircle` intact: they name RainbowVeil's geometric model.

Operating modes such as `SL_SelectionMode`, `VDEP_ENoSpawnAreaMode`, and
RainbowVeil's vertical/update modes are already unambiguous. VoroDeploy's
`m_sArenaKey` and Core's `m_sArenaId` also remain separate across their deliberate
system boundary; VoroDeploy need not adopt Mil Slop terminology.

## Procedure

Search current source and resources for the relevant symbols before each
rename; do not rely on occurrence counts copied into a document. Entity class
names are literal in scripts, prefabs, and world layers, so they must change
together. Preserve project IDs, resource GUIDs, and Workshop identities.

Use the existing authoring and host regression gates, then the hosted rotation
procedure from [arena validation](../../../MilSlopEveron/docs/ADD_ARENA.md#verify).
The [validation rule](../../../../../docs/development/validation.md) defines what that review
establishes. The [architecture](ARCHITECTURE.md) owns the product boundaries;
this page does not schedule new gameplay features.
