# Core faction content preview

Open `MS_FactionContentPreview.ent` in Workbench with MilSlopTestContent
loaded, then Play. It loads only Survivors and Mil Slop (`MILSLOP`) into the
native faction manager; it does not alter Everon's roster or playlist. The real local observer
spawns behind the lineup through the existing native Survivors rifleman
loadout, then the preview switches to its fixed camera.

Six unpossessed subjects appear at a time. The first batch leads with the three
former factions and the men's and women's warm-up outfits and lasts 20 seconds.
Remaining Survivors presets advance every eight seconds. The last batch stays
until Play stops.

The live log prefix `MS_FACTION_PREVIEW` reports catalog counts, native
loadout counts, each subject's actual affiliation/name/weapon count, missing
resources, and completion. The camera faces the lineup automatically.

This is an attended content viewer, not a multiplayer acceptance test. No
synthetic connectors, active AI groups, bot population, scores, or match policies are
created. Mil Slop has no native player-loadout entries. Its bodies are spawned
directly from the existing warm-up prefabs. The viewer does not apply player
OPZO identity binding or assigned garment colors; those remain the existing
warm-up pipeline's responsibility.

See [Core's faction-content validation](../../../../../MilSlopCore/docs/FACTION_CONTENT_VALIDATION.md)
for the checks this world exists to run.
