# Localized Low Gravity Validation

These checks cover the gravity-only spheres in `Prefabs/GravityAreas`.
Follow the shared validation rule in the private repository's `docs/development/validation.md`.

The reusable runtime lives here; the four test worlds and their fixtures belong
to `LocalizedLowGravityTestContent`, and the world launchers target them there.
See the rope sandbox's
[LLG-R06](../RopeTest/docs/validation.md#llg-r06-restraint-package-boundary)
for the project-boundary gate.

## LLG-01: rigid-body response

Method: set variation to zero and base gravity to 0.2. Place one identical
dynamic box inside the sphere and another entirely outside. Observe both
falling from the same height. Then set a near-zero base with variation enabled,
give a box horizontal velocity, and observe its acceleration change as it moves.

Limits: the saved world has the sphere enlarged and both crates inside it.
Preserve those edits; relocate a control only in a separate experiment.

## LLG-02: gravity distribution

Method: open [the distribution test launcher](../TestContent/tools/Open-World-LLG_GravityDistributionTest.cmd) and start Play. Four
identical 6000 kg shipwreck rigid bodies start tilted in free air, far apart and
away from ground contact. Compare normal gravity, centre counter-gravity,
balanced two-point counter-gravity, and differential two-point counter-gravity.

Limits: a small startup downward velocity precedes the counter-impulses, so
the absolute displacements are not a precise gravity calibration. The
comparison establishes the observed response of this rigid body, not the
engine's internal force integration algorithm.

## LLG-06: trigger-driven gravity

Outcome: maintain affected bodies from trigger callbacks and cached occupants,
independently of force updates. Preserve spatial gravity, held-equipment
exclusions and single-zone force ownership. Leaving, deletion or shutdown must
not leave a stale correction. No scripted-character fixture belongs in this test.

Method: open `LLG_TriggerGravityTest` with `-logLevel debug` and allow the
one-shot fixtures to run for twenty seconds. Inspect entry/exit, runtime-spawned
occupants, attachment, deletion, overlap handoff and disable/resume under `[LLG-MEMBERSHIP]`,
`[LLG-LIFECYCLE]` and `[LLG-TRIGGER-PROBE]`. Restart Play to reset them.
Drive the ground M151 or fly the US Huey through the central field in an attended
session. Check ordinary character controls and held equipment inside/outside.
Repeat with a dedicated host and remote client, including ownership transfer
and join-in-progress.

Limits: the attachment fixture is not an inventory simulation. Extremely fast
complete crossings may be missed.

## LLG-08: native character baseline

Outcome: the gravity-only spheres add no character command hooks, look-gravity
options, character wind, input drivers or global-gravity diagnostic. Characters
and their attached equipment are always excluded from the field. Loose bodies
and vehicles continue receiving the spatial gravity correction.

Method: stop Play, recompile or reopen the project, and start a fresh
`LLG_TriggerGravityTest` session. Check firing, reload, jump, stance changes and
entry into the ground M151 and US Huey before and inside the central field.
Looking up must not cause flight. Observe a loose body responding to the field.
Do not reuse a live session compiled from older scripts.

## LLG-09: editable native character

Outcome: one scene-authored character is both editable before Play and the
character the user controls during Play. Its settings are not bypassed by a
loadout-spawned replacement. No addon input driver, gravity command or forced
ragdoll runs.

Method: open `LLG_CharacterTuningTest` through its launcher and follow
[native character tuning](../TestContent/docs/character-tuning.md). Reload the world if it was
already open while its support entities were being authored. With camera-position
spawning off, check that Play controls `PlayerCharacter` and that no second
rifleman appears. Check firing, reload, jump and stance changes on the floor.
Stop Play, make one instance-level animation/controller change and save. Start
Play again and observe whether it affects that same actor. Repeat from an
elevated saved position for fall timing. After death, restart Play to restore
the authored actor; automatic respawn is intentionally disabled.

Limits: headless loading does not exercise a local human controller. This
scene is not a multiplayer spawn setup and does not add character-local gravity
or a physics carrier.

## LLG-10: sphere prefab authoring

Outcome: authors can place reusable uniform or spatially modulated spheres,
edit their centre/radius and edge transition, and save independent instance
settings. A selected editor preview agrees with the runtime boundary. New
placement presets are invisible during Play, contain no physical obstacle,
leave character behavior untouched and do not add wind drag by default.

Method: open `LLG_GravityAreaAuthoringTest` and follow [area authoring](authoring.md).
Select each sphere, change its radius and centre, and inspect the blue outer
boundary and amber interior boundary. Duplicate a sphere, alter only the copy,
save/reload and confirm independent settings. Disable an area and confirm a
grey preview and no runtime effect. In Play, observe the uniform-area crate,
the modulated-area crates and the outside control. Watch the crossing crate
leave and resume normal downward acceleration. Check no preview survives into
Play unless runtime debug drawing is explicitly enabled. Repeat entry/exit and
overlap with an ordinary dynamic prop or vehicle; characters must retain native
behavior. A dedicated host and connected remote client are required for any
multiplayer acceptance.

Limits: no robust high-speed collision claim is made. Polygon, box and cylinder geometry, stitched modulation and
designer-defined overlap priorities are not implemented. The preview uses
[component editor callbacks](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceScriptComponent.html);
compilation alone does not establish visual behavior.

## LLG-11: authored-body physics step

Outcome: an authored body with `LLG_GravityBodyComponent` receives one field
correction per native simulation step, not an additional correction from the
fallback loop. It still requires trigger membership and must stop correction
on exit, disable, deletion or character attachment. Generic unmodified props
continue using the existing force loop.

Method: use the optional rope world's no-impact boat, with both launchers off.
Observe it from a fresh Workbench Play session. Compare 60 and 20 FPS host
caps, then a connected client. Inspect consecutive physical-step and displayed
pose samples, not only five-second load logs. Repeat trigger entry/exit,
overlap, sleep/wake and ownership handoff with a handler-equipped loose prop.

Two engine facts this case depends on, both worth re-checking when the
coordinate or ownership path changes:

- Native direct physics transforms are COM-centred. On the test M151 the direct
  origin is offset from the model origin by the rotated model-space COM, so
  adding that COM again is wrong. Field sampling uses the direct origin, and
  moorings convert model-local attachments into that same coordinate system.
- Sleeping bodies receive no SIMULATE callback, so the handler wakes an
  eligible sleeping occupant from cached membership when a nonzero correction
  is needed. This adds no discovery queries and does not change global gravity.

Vehicle force ownership needs its own care: the M151's native movement retains
a server simulation while its owner client predicts it, so an owner-only test
impulse is reconciled away and the impulse must reach authority and owner
together to sustain the intended motion. Loose networked props keep their
single-owner path. See [physics](physics.md) for the rationale.

Limits: the optional empty-vehicle probe does not drive any character. Ordinary fields have no prediction-policy
override, native-gravity toggle, player scripting or simulated buoyancy. The
[rope validation page](../RopeTest/docs/validation.md)
owns loaded handoff, visible stability and contact acceptance.
