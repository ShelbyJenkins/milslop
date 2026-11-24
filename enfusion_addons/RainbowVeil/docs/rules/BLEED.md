# Bleed

[Rules module](README.md)

- **Class:** `RV_RuleBleedComponent`
- **Authority:** server
- **Configuration default:** enabled, `250 ms` tick, `Chest` torso hit zone

## Behavior

Bleed consumes the unified
`RV_BoundaryPositionSample.GetOuterBoundsProgress01()` value directly. The
normalized value is `0` inside or exactly on the authored boundary, increases
linearly with signed outside distance, reaches `1` at Outer Bounds, and remains
clamped to `1` beyond it.

At the configured server tick rate, the membership service supplies a complete
player batch shared with other due server-player consumers, including radio.
It acquires one query and samples each connected player once. Vehicle occupants
are evaluated at the vehicle root. Increasing
percentage increases blood loss, decreasing percentage reduces it, and
reaching `0` removes only the zone's bleed contribution.

The shared RV runtime prefab installs this component, and is the only thing
that starts it: a copy placed directly on a game mode is never activated. It does not run on clients,
and it copies its settings from the authoritative zone configuration when it
starts and on each accepted provider revision. A zone swap restores every
tracked torso's live combat baseline before applying the new host's enabled
flag, torso name, and cadence. Runtime clamps the evaluation interval to at
least `100 ms`.

Unavailable and disconnected records restore owned bleed state. Disconnect
delivery is retained across different consumer intervals, and each complete
batch also clears tracked IDs absent from the batch.
The percentage is the rule's only intensity input. The rule does not alter
body-part health or the blood hit zone directly.

## Native bleed rate

Apply one native bleed to the configured authoritative torso hit zone (`Chest`
by default). Do not create
additional effects on the head, abdomen, arms, or legs. Resolve the Chest from
the character's damage manager and skip the player safely if that hit zone is
missing, null, or a proxy.

Calculate the zone contribution as:

```text
zoneRate = chest.GetMaxBleedingRate() * zonePercentage
```

Express that contribution through a native `SCR_BleedingDamageEffect` on the
Chest. `SetDPS(...)` is the Enfusion API translation from the normalized
zone percentage to the native bleeding rate; RainbowVeil does not apply custom
blood damage. At `100%`, the zone contribution equals the Chest's native
maximum bleeding rate.

The Chest effect's applied rate is:

```text
appliedDPS = combatBaselineDPS + zoneRate
```

Native bleeding retains blood loss, wound presentation, tourniquet interaction,
bandaging, unconsciousness, and death behavior.

## Combat-baseline composition

Enfusion permits only one native bleeding effect per physical hit zone, so the
zone contribution must compose with an ordinary combat wound on the Chest.
Track one entry per player containing the Chest, the exact native effect, its
combat baseline DPS, the last zone rate, the last combined DPS written by
RainbowVeil, and whether RainbowVeil created the effect.

When the zone percentage first becomes positive:

- if the Chest already has a native bleed, record its current DPS as the
  combat baseline and reuse that effect;
- otherwise create an infinite native bleed on the Chest and use a zero
  combat baseline.

On every tick with a positive percentage, write the additive combined rate:

```text
appliedDPS = combatBaselineDPS + zoneRate
```

Do not clamp the combined value back to the hit zone's native maximum. A combat
wound and the zone are separate contributors; clamping their sum would silently
discard part of one contribution.

If the tracked effect's observed DPS differs from RainbowVeil's last written
value, a native combat wound or another medical system changed it. Treat the
new observed rate as the latest combat baseline, then reapply the current zone
rate. Use a small epsilon when comparing floats.

If bandaging removes the effect while the percentage remains positive, discard
the stale reference and its treated combat baseline, then recreate only the
zone contribution on the next server pass.

## Leaving and cleanup

When the percentage reaches `0`, remove the zone contribution from the tracked
Chest effect:

- restore the latest combat baseline when it is positive;
- terminate the exact tracked effect only when RainbowVeil created it and its
  combat baseline is zero; and
- never terminate or reduce an untracked effect.

Apply the same cleanup on re-entry or exit from the effect region, character
replacement, disconnect, component shutdown, and any other loss of rule
ownership. Death may discard state without mutating the deleted character.
Setting DPS to zero is not sufficient cleanup because the persistent native
effect would still exist.

At zero percentage, "stop bleeding" means stop bleeding caused by the zone. A
player with a combat baseline continues bleeding at that baseline until treated
normally.

## Configuration

The **Bleed** group contains **Enabled** and **Torso Hit Zone**. Bleed and radio
range share **Server Player Tick Interval** in the **General** group, so both
rules read the same player pass whenever they start together. `Chest` is the
default torso name so prefab variations can identify a different central hit
zone without changing code. Boundary progress is the only intensity input; there
is no rule-local start/end window.

## Validation requirements

Runtime validation must sample at least `0%`, two intermediate percentages, and
`100%`. Verify that the Chest zone contribution equals its native maximum bleed
rate multiplied by the sampled percentage and that no other body part receives
a zone-created bleed. Verify that the rate increases and decreases with position
and that a zero percentage terminates a zone-created Chest effect.

Repeat with a pre-existing Chest combat wound. Confirm that the active rate is
`combat baseline + zone rate`, that combat changes while the zone is active
become the latest baseline, and that leaving restores the baseline exactly.
Confirm that wounds on other body parts remain independent and unchanged. Also
validate Chest bandaging while active, reapplication after bandaging, character
replacement, death, respawn, disconnect, and component shutdown.
