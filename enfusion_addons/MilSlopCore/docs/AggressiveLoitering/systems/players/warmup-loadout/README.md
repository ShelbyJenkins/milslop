# Warm-up Loadout

Every player staged in the warm-up area is the neutral Mil Slop staging
character instead of a body created from their faction loadout. Nothing in the
profile carries a team color. A consuming host may select an opaque staging
prefab per player and tint a presentation garment with an identity color that
is independent of team. Mil Slop uses those hooks to select its MEN or
WOMEN outfit from the retained OPZO gender and color that outfit's shirt or
jacket with the color retained alongside the same profile.

The rule exists because warm-up is when SaltLine is still resolving assignment
from where each player walks. A faction loadout announces the assignment the
player is in the middle of choosing, and it makes the three teams read as
already separated before the roster is locked. One neutral profile removes both
effects and makes the staging area legible.

## Profile

The shared profile begins at `MS_Character_MilSlop.et` in Mil Slop: Everon
(affiliated with Core's Mil Slop faction, key `MILSLOP`). Its product variants
inherit the common faction, watch, hat, and identity behavior, then author clothing appropriate to their
silhouette:

- `MS_Character_MilSlop_Men.et` wears a civilian turtleneck, ivory streetwear
  shorts, and the approved Mil Slop cowboy hat;
- `MS_Character_MilSlop_Women.et` wears the cropped bomber jacket, with its
  strap harness, in Jacket and the cargo mini skirt in Pants, with Hat
  disabled, on a black-swimsuit body. All three are Natasha's, and OPZO
  changes them for the woman's own once it applies her profile; and
- both retain the wristwatch, with Boots disabled.

The women's jacket colors only its leather, which is the beige of the men's
shirt, so both mute the color alike; its harness and the skirt retain their
own colors.
The men's shorts are ivory. Their native deflated variant tucks the
waistband beneath an equipped jacket. The women's jacket hides the upper arm
sections.

Each staging profile carries chromatic smoke and a flare. The fallback gender
variants also carry a paper map, compass and flashlight; inspect the selected
prefab for its full inventory.

Staging characters spawn dressed and unarmed from their authored prefabs.

`MS_WarmupLoadoutComponent` on the game-mode prefab owns a default staging
character reference as an authored field. Neutral staging stays off, and
staging uses faction-loadout bodies, until a host enables it. A host can then
select a different opaque prefab per player or require that selection to exist
before spawn, without coupling AL to the host's identity system. Mil Slop
Everon enables it, requires the per-player choice and authors its own
OPZO-to-prefab mapping on `MS_OPZOIdentityAdapterComponent`.

When a staged body is announced, the component emits
`GetOnWarmupLoadoutApplied()` with only the player and body. The event carries
no slot, gender, or color contract and keeps the reusable mode independent of
OPZO, ZEL, and TastyWax. Mil Slop consumes it in its assembly adapter,
resolves the variant's presentation garment, looks up the opaque packed
profile color in OPZO, and writes that value to the replicated garment color
component. The announcement fires at body creation and again on the guaranteed
post-possession pass, so a prestage that ran before identity was ready cannot
leave the garment at its neutral white.

The per-player selection is a spawn-submission prerequisite. When a host marks
it required, AL does not enqueue a warm-up placement until the host has chosen
a prefab, and materialization never creates a fallback body to replace later.
A later profile change updates the selection used by the next staged body; it
does not hot-swap a body that has already been created.

## Application

A staged body is announced twice.

The first announcement runs the moment the body is created, before it is
possessed. Warm-up bodies are created for the whole cohort and only then
handed over as one possession wave, so a body created early stands in the
staging area for as long as the slowest placement takes. It spawns already
dressed, so the faction loadout is never what other staged players see
standing there, and the host's garment presentation is applied while it waits.

The second announcement runs when the body is possessed. That completion is
the funnel every staged body passes through, including a player who joins
part-way through warm-up, so it is where host presentation is guaranteed even
when the first announcement ran before the player's identity was ready.

Spawn logic verifies every staged body it creates resolves to the `MILSLOP`
faction before committing it, exactly as combat bodies are verified against
their team's faction, so a mis-authored staging prefab fails the placement
loudly instead of staging a faction body.

Combat bodies are never touched by this service. The
[round-start transition](../../match/README.md#preparing-and-starting) retires staged bodies
and creates combat replacements from their faction loadouts, so the faction
kit returns untouched. That lifecycle owner defines retirement and cleanup;
the loadout service does not keep its own corpse or transition policy.

## Related

- [Validation](validation.md)
- [Match lifecycle and win conditions](../../match/README.md)
- [Team assignment](../../teams/team-assignment/README.md)
- [Endless respawn](../endless-respawn/README.md)
