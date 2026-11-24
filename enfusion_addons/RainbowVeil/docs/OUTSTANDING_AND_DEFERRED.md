# RainbowVeil follow-up ledger

The open decisions and the work deliberately held back. The checks RainbowVeil
must pass live in [validation.md](validation.md).

## Outstanding decisions

### Make the Rainbow Smoke master a canonical authoring reference

The configurator exposes the RainbowVeil master PTC, which makes opening it for
authoring straightforward. It is still an editable resource picker, and its help
text describes selecting a different master and generating a new palette. The
agreed authoring model is one canonical master PTC for this smoke type, not
author-selected master replacement.

- Change the configurator affordance and its wording to present or open the
  canonical `RV_TWSmokeProfile_Master.ptc` rather than invite a new selection.
- Keep the existing palette-source prefab as the generator registration for that
  canonical master.
- Do not introduce a new-master workflow as part of this cleanup.

### Verify heightmap readiness away from players

The layout search and clearance cross-check both call `BaseWorld.GetSurfaceY()`.
If that API returned a low placeholder while terrain data was unavailable, both
could agree on an incorrect top, with nominal ocean level becoming the datum.
This is an unconfirmed failure mode; replacing collision traces did not by
itself establish a heightmap-streaming contract.

Reproduce with a distant inland loop in a fresh hosted world and a connected
client, comparing individual height reads and the shared top before and after
approaching it. Identify an engine-supported readiness signal or establish the
API's behavior before adding a retry or rejecting legitimate sea-level and
terrain-less paths. The public
[GetSurfaceY API](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceBaseWorld.html)
does not document readiness or a placeholder return value.

## Deferred

### Production dynamic zones

Closed zones do not move. Shipping continuous motion would need an update policy
for every geometry-dependent consumer, including walls, collision, environment
probes, markers, smoke, and occluders; measurement and an incremental or
pooling strategy appropriate for continuous motion; and general dynamic shape
authoring guarantees.

### Deferred decal darkening

A native `DeferredDecalEntity` over the play area produced no visible result,
with either the curtain gradient material or a stock `UH1_shadow.emat` control.
No cause was established and the investigation was stopped. This is a failed
experiment, not proof that the decal class cannot render; ground coverage,
behavior inside the box, other receivers, arbitrary tint, and arena-scale frame
cost were never reached. Note that the vehicle's real ShadowAO attachment slot
uses a different transform from the standalone prefab's saved one, so do not
confuse the two when setting up another attempt.

### Smoke lifetime tuning

Smoke lifetime and related visual tuning are left for the owner to adjust in the
master PTC. Palette regeneration is necessary only for baked particle settings
such as collision, not for ordinary runtime-replayed settings.

### TastyWax structural cleanup

TastyWax's legacy single-reference and multi-member composition paths are
unchanged. Multi-member composition is intentionally retained for effects such
as synchronized layered grenade smoke. Broader TastyWax refactoring waits for a
concrete RainbowVeil need.
