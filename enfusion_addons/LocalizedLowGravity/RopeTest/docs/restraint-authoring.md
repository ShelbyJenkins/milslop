# Authoring moorings

The `LLG_` restraint and placement prefabs live in this rope sandbox.
It declares PhysicsRope directly and uses Physics Moorings for PadEye and VineGrip art;
the separate `PM_` restraint is not required for these tethers.
Stop Play before editing; preserve unsaved changes before reopening a world
or refreshing resources after external edits.

For 80 possible hardware/anchor designs and proposed tied-off/tangled rope
visuals, see the asset brief in the private repository at
`EnfusionMods/LocalizedLowGravity/RopeTest/docs/assets/README.md`.
It separates ground anchors, body fixtures and cosmetic rope dressing, and
documents replacing the crate placeholder without its destruction setup.

## Place a fixed tether

1. Place a dynamic rigid-body target and give its root a unique entity name.
   Use unit scale for this prototype; scaled attachment transforms have not
   been qualified. The target must not be a character or held equipment.
2. Add `LLG_MooringBodyComponent` for native-step restraint and a shared
   force budget. Add `LLG_GravityBodyComponent` only when your project also
   depends on Localized Low Gravity and uses its authored gravity fields; it
   is not required for a rope under normal gravity.
   Without the mooring handler, the anchor's fixed-frame fallback remains
   available, but lacks the shared budget and handoff blend.
3. For multiplayer loose props, retain a valid `RplComponent` and add
   `NwkPhysicsMovementComponent`. Do not add a second movement component to
   a vehicle that already has one. Save new derived prefabs before hosting;
   their entity IDs must be stable on server and client.
4. Place `LLG_Mooring_Fixed.et` on the ground, keeping the anchor static.
   Set Target Name on `LLG_MooringComponent` to the target root's name.
5. Place `LLG_AttachmentPoint.et` at the desired hull contact and give the
   marker a unique name. Set Attachment Name on the mooring to that name.
   At startup the marker position is captured relative to the hull and then
   follows it; a standalone marker itself does not move the hull in Play.
   Alternatively parent the marker to the target and leave Target Name empty.
6. Select the anchor to inspect its editor line and endpoint crosses. Blue
   means the endpoint resolved; red means the target or marker is missing.
   This preview still needs attended appearance/save-reload review.
7. Set an explicit Authored Length, or leave it automatic and use Slack to
   add length beyond the initial endpoint separation. A slack line does not
   push. Stiffness and damping describe an elastic tether, not a hard maximum
   distance constraint. Increase them carefully and test actual impacts.

The body handler also owns a separate safety envelope. **Max Restraint
Acceleration** limits the sum of all mooring impulse magnitudes on that body;
it is not a per-line allowance or a guarantee about total collision forces.
All lines are scaled equally if the envelope is reached. **Handoff Blend
Time** eases restraint back in after ownership changes, without recapturing
rest length or resetting native velocity. These body settings replicate to
streamed copies. Saturated tethers can stretch farther; do not increase the
limit merely to hide a replication problem. The anchor-only fallback lacks the
shared multi-line budget and handoff blend, so use the body handler for authored
multiplayer targets.

If no marker is specified, Hull Offset is in target-local axes measured from
its centre of mass. A marker overrides that offset. Prefer markers when the
model's pivot or centre of mass is not obvious. Move the marker before Play;
changing a marker after initialization does not re-author the attachment.

## Which break setting matters?

Use **Load Breaking Enabled** and **Break Force** on `LLG_MooringComponent`.
Break Force is a demanded load in Newtons, sustained for Break Delay. The
applied force can differ because of spring/damper stabilization, the body-wide
safety envelope and handoff blend. Disabling breakage does not disable these
force limits.

For an intact load-bearing line, disable Load Breaking Enabled or place
`LLG_Mooring_NoLoadBreak.et`. Setting Break Force to zero or negative also
disables overload release. This does not make the hull or anchor invulnerable:
native deletion of an endpoint cannot preserve a physical tether to it.

PhysicsRope's **Break Tension** is deliberately overridden to a disabled
value before simulation. It is an extension-based solver quantity, not this
mooring's Newton threshold. Editing it cannot tune or disable the adapter's
load release. Restart Play after changing these settings.

No new shooting, cutting, anchor-damage or manual-release actions are provided
in this pass. `[LLG-ROPE] RELEASED` identifies an overload or a removed target;
an independent visual-solver stop is logged separately.

## Optional integration hooks

`LLG_MooringBodyComponent.SetSimulationExtension()` accepts an optional
`LLG_MooringSimulationExtension` instance for instrumentation or local force
policy. The restraint installs none. The callbacks observe native steps,
prepared budgets and submitted impulses; they do not establish what native
prediction replay retains. Extensions are not replicated. Consumers must
install consistent force policy on every simulating peer and must not treat
this interface as an ownership or network-reconciliation fix.

The scripted driving harness and its force-off/tracing extension live beside
the restraint in this sandbox. Only the explicitly enabled driving harness
installs an extension on its tethered target's mooring body.
