# Warm-up Loadout Validation

[Design](README.md) | [Validation rule](../../../../../../../../docs/development/validation.md)

Staged bodies spawn from an authored Mil Slop staging character prefab.

For rapid presentation review, Mil Slop Everon supplies the graphical
`MS_WarmupPresentationValidation` world. It displays every sealed profile
exactly once using synthetic connectors
followed by the production OPZO profile, TastyWax color, prefab-selection, and
garment-application pipeline. Its automated pass checks that every profile
resolved and appeared, men equipped the local shorts and
cowboy hat, and women equipped the skirt with no boots. The rendered fit is
the reviewer's judgment, and the
fixture does not qualify the possession, join-in-progress, or remote-client
requirements below.

## AL-OBS-WARMUP-LOADOUT

Surfaces: the connected client's rendered character and inventory, plus the
`MS_WARMUP_LOADOUT` and `MS_GEO_DEPLOYMENT` server diagnostics (run with
`-logLevel debug`; each client and the server have their own threshold).

### 1. Every staged body wears the gender-matched neutral profile

A player standing in the warm-up area wears the staging
variant matching the OPZO-retained gender: MEN wear the turtleneck, ivory
streetwear shorts, and Mil Slop cowboy hat; WOMEN wear the cropped bomber jacket
with its strap harness and the cargo mini skirt, without a hat. Both retain the
wristwatch. The men's shirt, or the women's jacket leather, matches that
player's OPZO-retained identity color; the harness, skirt, and shorts retain
their authored colors. No item encodes the SaltLine team.

Host the Mil Slop Everon scenario with at least two connected
clients that geographic sampling will assign to different teams. Observe both
genders in third person during PREPARING and compare every worn slot to its
authored variant. Require one `MS_WARMUP_LOADOUT event=staged` and one
`Mil Slop Identity Adapter: warmup garment color applied` line per player.
Require the OPZO profile selection to precede materialization, exactly one
staged body per player, and no
`reason=warmup_character_selection_missing` cancellation.

### 2. Every staged body carries its authored kit

During PREPARING inspect the client inventory against the selected staging
prefab. Confirm the chromatic smoke and flare are present, and no combat firearm
or ammunition is carried.

### 3. Every staged body resolves to the Mil Slop faction

Each staged body affiliates with the neutral Mil Slop faction (`MILSLOP`), not
with the player's assigned combat faction, so no engine faction
surface (perceived faction, editor labels) reveals the pending assignment.

During PREPARING, require one
`MS_GEO_DEPLOYMENT event=materialized ... possession=pending` line per staged
player and no placement failure. Spawn logic deletes any staged body whose
faction key is not `MILSLOP` and fails that placement as FATAL, so an ordinary
staging sequence with no such failure is the witness.

### 4. A late joiner receives the correct profile

A client that connects part-way through warm-up is staged with
the gender-matched staging outfit and shared kit rather than its faction
loadout.

Connect a second client after PREPARING has begun. Require its own
`MS_WARMUP_LOADOUT event=staged` line and compare its rendered character and
inventory against the client already staged.

### 5. Combat bodies keep their faction loadout

At the round-start barrier the warm-up profile is gone. Each
combat body carries its faction character's own clothing, weapon, and
equipment, and no player enters LIVE wearing the neutral profile or unarmed.

Observe the same clients through the PREPARING-to-STARTING
transition and into LIVE. Confirm the rendered outfit and the inventory both
changed and that the faction weapon is present and loaded, and require no
`MS_WARMUP_LOADOUT` line after the transition for that match sequence.

### 6. A body is never rendered in its faction loadout

A staged body is already wearing the neutral profile the first
frame any client can see it: it spawns from the staging prefab, so no frame
ever renders faction clothing.

With one client already staged and watching the area, drive a
round-start-to-warm-up transition that stages at least two more bodies. Watch
the arriving bodies rather than the observer's own. Require an
`MS_WARMUP_LOADOUT event=staged ... context=warmup_prestage` line preceding the
matching `MS_GEO_DEPLOYMENT event=materialized ... possession=pending` line for
each, and record whether any faction clothing was visible.

### 7. Warm-up presentation reveals no team

A reviewer watching the staging area cannot tell which team a
player has been assigned from the character alone. Garment colors distinguish
player identities, and outfit silhouette follows identity gender, but both
remain independent of SaltLine team assignment.

With three clients assigned across all three teams, view the
staging area and attempt to identify each player's team from the rendered
character. Any tell that survives is a finding.

### 8. Garment color follows the retained player profile

Each warm-up shirt or jacket renders the exact packed color
stored on that player's OPZO profile. A reconnect to the same running server
restores the same color without issuing another TastyWax color. An OPZO profile
reset issues and applies a fresh garment color, and the former color remains
burned.

During PREPARING, record each player's
`warmup garment color applied ... packedColor=` line and compare the rendered
garment against a material swatch set to that same packed value. Disconnect and
reconnect one client without restarting the host, then exercise both immediate
and queued-next-respawn OPZO reset paths while the affected player is staged.
Require the reconnect value to remain identical, each committed reset value to
change, and a remote client to observe the same result after replication.

### 9. Round start removes every staged body last

The warm-up characters killed by the round-start barrier are
deleted after every other game-start action has completed. No combat body is
deleted or disturbed, and returning to PREPARING reveals no corpse from the
previous visit.

Host at least two full Mil Slop playlist entries with two remote
clients. At each `AL_MATCH event=live`, confirm both clients retain their combat characters and
can move, damage, die, and respawn normally. On the next playlist entry, inspect
the warm-up area before moving and require no previous staged body or clothing
to remain.

## Regression guard

A Workbench build of `MilSlopCore.gproj` and `MilSlopEveron.gproj`
for PC and HEADLESS confirms that the staging character prefabs, the Mil Slop
faction config, the per-player selection and warm-up staged events, both
Mil Slop identity garments, the replicated color component, and the deferred
staged-body cleanup all resolve.

It establishes no item above. The retired runtime-dressing mechanism is the
caution against leaning on it: a prefab that passed that same build still
rendered no trousers.
