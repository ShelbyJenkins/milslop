# Survivors tint preview

Unpublished, attended comparison of the real Core combat presets. Open
`MS_SurvivorsTintPreview.ent` in the **MilSlopTestContent** Workbench project
and press **Play**. A real native-spawned local observer completes loading,
then the preview creates the full lineup (48 characters).

## Controls

Use the normal game controls to walk around the lineup and look at each pair.
There are no custom camera controls, cycling views, or test overlays.
Stop and replay to reset the lineup.

Each pair is **original fabric on the left**, **navy tint on the right**.
Both copies use the same Survivors prefab, affiliation and equipment; the
left copy disables only its local cosmetic component. Heads may be randomized.
There is no custom UI or overlay in this test world. The separate orange team
color remains authored in the native faction configuration.

All pairs remain spawned simultaneously in six rows (four pairs per row):
US rows 1–2, USSR rows 3–4, FIA rows 5–6. No active AI groups or combat are
started. Weapon presets are intact; characters are unpossessed display subjects.

## Selected pool

The preview loads AL's real optional character-catalog mapping, validates its
native affiliation and consumes Core's
`Configs/EntityCatalog/Survivors/MS_Survivors_CombatCharacters.conf`.
This is also the default optional SURVIVORS mapping in AL. Stock factions keep
their current single-prefab mappings; no shipping roster or playlist is changed.

| Pair | Origin | Preset |
|---|---|---|
| 1 | US | Rifleman |
| 2 | US | AR |
| 3 | US | MG |
| 4 | US | GL |
| 5 | US | LAT |
| 6 | US | Sniper |
| 7 | US | Medic |
| 8 | US | SF LMG |
| 9 | USSR | Rifleman |
| 10 | USSR | AR |
| 11 | USSR | MG |
| 12 | USSR | GL |
| 13 | USSR | AT |
| 14 | USSR | Sharpshooter |
| 15 | USSR | Medic |
| 16 | USSR | SF LMG |
| 17 | FIA | Rifleman |
| 18 | FIA | AR |
| 19 | FIA | MG |
| 20 | FIA | GL |
| 21 | FIA | AT |
| 22 | FIA | Sharpshooter |
| 23 | FIA | Medic |
| 24 | FIA | Scout |

AR = automatic rifleman; MG = machine gunner; GL = grenadier; LAT/AT =
anti-tank; SF LMG = special-forces light machine gunner. These are existing
native presets, not newly assembled loadouts or new AI behaviors.

## Tuning and scope

Change one Core resource:
`Configs/Factions/MS_Survivors_UniformTint.conf`.
It changes the jacket, trouser, headgear and body-armor albedo multiplier.
The retained tint is a lighter, moderately saturated slate/navy blue
(`0.38 0.74 1 1`). Camo detail, meshes,
textures, skin, boots, load-bearing webbing, packs and weapons remain original.
The separate team/UI orange is in `Configs/Factions/MS_Survivors.conf`.

Existing camouflage pigments affect the resulting hue; a multiplier cannot
make every source fabric identical. No new texture or material is supplied.

`MS_TINT_PREVIEW event=body` diagnostics report live affiliation, armed slots
and applied garment count (left 0; right includes the available jacket,
trousers, headgear and body armor). An absent armor slot is not a failure.
These checks do not establish visual quality. The
[Core faction validation page](../../../../../MilSlopCore/docs/FACTION_CONTENT_VALIDATION.md)
owns the current observation and limitations. This local preview does not
qualify remote-client replication, clothing transfers, bot combat or AL refill.
