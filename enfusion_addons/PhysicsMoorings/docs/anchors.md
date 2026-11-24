# Anchoring boats

`PM_BoatAnchorComponent` adds Lower/Weigh controls to the mooring solver.
The boat supplies physics, buoyancy and movement replication. [CBM Core](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/CatalinaBoatMixer/README.md)
supplies boat presets; no extra mooring component is needed on the boat root.

## Place an operated anchor assembly

1. Add `Prefabs/Mooring/PM_BoatAnchor.et` as a child or `EntitySlotInfo` prefab.
   It uses the nearest dynamic ancestor with positive mass. Retain the supplied
   replication components.
2. Place **DeploymentPoint** at the cable exit. Keep points as direct assembly
   children. Set reach, Lead and Mouth Distance on `PM_MooringPointComponent`.
   Operated Auto Terrain traces vertically and ignores Anchor Angle and azimuth;
   Lead still places a nonzero mouth offset.
3. Place **Controls** at the interaction point, with its context PointInfo offset
   at zero. Additional `PM_AnchorControls.et` children can share the assembly.
4. Set **Anchor Label**, **Start Lowered**, **Driver Only**, operation times and
   inherited mooring settings. Set a unique boat-local **Anchor Id** for actions
   on the boat's own manager. Configure through Workbench and preserve inherited
   nested block IDs.

One assembly operates all its direct points. Separate assemblies provide
independent commands. The supplied DeploymentPoint has fitting health and
hidden damage/interaction geometry. Its optional visible model is cosmetic.
Use [calibration](anchor-calibration.md) to adapt the small preset to another hull.

### Expose actions in the captain's menu

On the boat's `ActionsManagerComponent`, add `PM_LowerAnchorAction` and
`PM_WeighAnchorAction` to **additionalActions**. Bind **Parent Context List** to
an existing helm context and copy the assembly's **Anchor Id** into both actions.
Give assemblies distinct Anchor Labels; scripted action names use those labels.

Keep native **Duration** positive for a held action; the assembly's **Command
Hold Time** supplies the actual hold duration. Set visibility/use ranges to
reach the seated user. For pilot controls, enable **Driver Only** and set
**Shown In Vehicle State** to **In Vehicle Pilot**.

Boat-bound actions validate reach against their registered context positions.
Keep the context omnidirectional and outside the seated camera, then check
selection from the normal pilot view. Model-free child controls are not collected
automatically as seated actions. Child registration needs interaction geometry
or `RegisteringComponentSlotInfo.RegisterActions`; AllowCrossHierarchy alone
is insufficient. Moving Controls changes nested interaction reach; moving
DeploymentPoint changes the cable exit.

Add `PM_LowerAllAnchorsAction` and `PM_WeighAllAnchorsAction` to the same manager
and context for group commands. Their hold uses the longest Command Hold Time
among all assemblies on the boat, including unavailable ones. Completion
rechecks eligibility and starts only ready, idle, permitted anchors needing
the command. Busy or damaged anchors do not block eligible peers. Carried
boats are excluded. Each assembly retains its own Deploy/Weigh duration.

### Operation and authority

The confirmation hold is silent. Releasing early changes nothing. At completion
the server rechecks life, consciousness, reach, permission and anchor state.
Driver Only requires the current occupant of this boat's pilot compartment,
with no entry/exit transition. After confirmation, leaving the seat or releasing
the button does not cancel the winch. Another command cannot start until it ends.

Lowering leaves the assembly unrestrained for **Deploy Time**, then **Settle
Time**. During the timed lowering operation, excessive horizontal speed,
destroyed/resetting points or a changed/missing body abort it. **Max Lower
Speed** zero allows any speed. The endpoint is captured at the current boat
pose after settling. **Start Lowered** attempts deployment once when ready,
using the same initial eligibility checks but skipping hold and winch time/audio.

Weighing holds the physical line until **Weigh Time** ends, then removes forces
and cables without snap effects or healing. It remains available at any speed,
including for broken lines. Individual labels show the operation countdown and
**(broken)** immediately after a replicated snap or destroyed/resetting fitting.
The marker clears after fitting reset. Group labels count broken assemblies
in the command's corresponding stowed or deployed state.

The server owns deployment, endpoint dragging, damage and breaking. **Predict
On Owner** lets the client owning the boat's rigid body predict intact, fixed
Auto Terrain lines from replicated endpoints and line state, bounded by strength
and grip. Other peers draw only. Manual lines, fasteners, dynamic endpoints and
resetting fittings are excluded from prediction; destroyed lines apply no force.
The separate [boat mooring attachment](cables.md#operated-boat-moorings) also
predicts Manual lines to fixed pier endpoints. Prediction rebuilds after body
ownership or deployment changes; it does not move an authoritative endpoint or
decide a local break. Validate server and connected-owner pilots on each hull.

### Damage and snap strength

The supplied `PM_FittingDamageManagerComponent` stores fitting health in the
non-default **Anchor** zone. Keep the default **Structure** zone alive for reset
and its explosive multiplier positive for blast targeting. The hidden hitbox
supplies blast bounds; hull geometry can shield it. Damage targets the fitting,
not the rendered cable. Fitting health is independent of hull health.

Destroying the boat releases every deployed line, including independently
healthy fittings, without a final spring impulse. A destroyed boat cannot lower
another anchor. Destroying a fitting releases even a slack line. Partial damage adds load-dependent
fatigue. A mechanical cable break transfers one bounded final pull; damage or
fatigue adds none. Weighing preserves damage. Destroyed/resetting points block
lowering. A destroyed stowed fitting resets in place; a deployed fitting must
meet its snap-distance condition and finish its reset pull. Use the held wrench
actions described in [fitting maintenance](cables.md#fittings-health-dismantle-repair-and-reset).

### Anchor mass and seabed drag

Auto Terrain fixes its endpoint at the terrain hit or maximum reach on a miss.
Positive **Anchor Mass** permits horizontal drag against resistance:

```text
holding force = Anchor Mass * 9.81 * Seabed Drag Multiplier
```

Mass controls virtual inertia. Zero mass fixes the endpoint; positive mass with
zero multiplier removes resistance. Drag preserves initial depth and rest
length, including trace misses. It does not follow slopes or classify materials.
Slack stops the anchor. Mechanical checks precede movement, so drag cannot hide
an overloaded catch. Clients interpolate endpoint snapshots sent at most 10 Hz.
Manual lines and fasteners do not use this drag model.

### Surface Slack and the planar rode

Operated Auto Terrain uses one horizontal tension-only rode. **Surface Slack**
is the free radius about the endpoint. Outside it, **Stiffness** (N/m) acts on
horizontal extension and **Damping** (N s/m) on signed radial stretching speed.
Force is applied at the fitting's X/Z coordinates and centre-of-mass height,
retaining yaw leverage while leaving vertical support to buoyancy. Inward
speed reduces tension; tangential speed adds no damping. There is no heading
lock or direct position correction.

**Catch Response Time** supplies a prediction window for the first accepted
outward pull. Later slack-to-taut motion does not rearm it.
Impulses and virtual-anchor movement still use the actual physics step.

Depth does not enlarge Surface Slack. Loaded elastic extension adds travel
outside it; anchor dragging moves its centre. The radius constrains the fitting,
so the stern or helm can travel farther as the hull pivots. Measure fitting
extension, hull translation/yaw and endpoint movement separately. Stiffness and
Damping change response, not seabed capacity.

A consumer can call `SetGrounded` on its operated assemblies from its hull
contact system. Grounded Auto Terrain lines stay attached but exert no force;
the server pays out slack as the fittings move. On refloating they hold beyond
that paid-out radius, avoiding a stretched spring at reconnection. Retrieval
and a new deployment restore the authored Surface Slack. Grounding and paid-out
slack replicate to owner prediction and cable presentation. Manual lines,
fasteners and reset winches retain their own behavior. Collision-only bodies
receive no scripted mooring impulses, including reaction forces from another body.

Healthy animated Auto Terrain cable length uses live displayed vertical depth:

```text
wire length = sqrt(displayed vertical span^2 + Surface Slack^2)
```

Operation progress scales this length. The wire adds no force and does not alter
recorded physical payout. Manual, resetting and broken lines use recorded or
reset-paid length scaled by displayed/physical span. **Cable Slack** is ignored
for the operated Auto Terrain force path. Permanent dock cables retain angled
traces, three-dimensional forces and Cable Slack.

For a level datum, enable **Use Water Level Reference** and set **Reference Height
Above Water** to the hull's model-origin floating height. Each deployment samples
still water and the current physics pose without moving the boat or clearing
velocity. Permanent root moorings have different startup placement; see
[cables](cables.md).

### Cable material, anchor model and operation audio

**Cable Material** overrides segment/filler materials. Hardware keeps its own.
Clear **Rope Anchor Prefab** to hide cable without removing restraint. A replacement
renderer must support the material override; animated anchors require
PM_LocalRopeComponent. The small boat rope uses Thickness
Scale 0.12 (about 12 mm), Visual Segment Length 0.305 m and Node Spacing 0.61 m.
Keep Mesh Length at the actual 2.44 m source length. The default dock/large rope
uses its whole/filler layout. All are Workbench settings; see [cable visuals](cables.md#sockets-and-cable-visuals).

On DeploymentPoint, set **Anchor Model** in `PM_AnchorPresentationComponent`.
**Show Stowed**, **Stowed Offset**, **Stowed Angles** and **Anchor Model Scale** sit on
the anchor, not on the point: a client resolves every deployment point of one boat from
the first point's data, so per-point settings reach only the server. The offset and angle
gizmos use the first point's axes at its cable mouth; the scale is uniform. The preview
is not saved as a prefab child. Runtime deployed offsets
and angles use world axes. The model has no collision or rigid body, hides on
destruction and returns after reset.

**Animate Anchor Visuals** moves the local model and cable through Deploy/Weigh
times using replicated server timestamps. Lowering previews with the moving
boat until the physical endpoint is committed; weighing raises the display
while restraint remains. A broken rope releases from its last displayed curve.
**Visual Depth Scale** compresses depth below still water only. Physics Moorings
defaults to animation off/full depth; CBM uses animation and scale 0.5. Physical
endpoints, payout and strength are unaffected.

Keep the model's shackle eye at the endpoint and check both poses. **Water Entry
Splash** plays the contacted ocean material's collision particle once on an
observed lowering crossing. Initial underwater samples, late join and retrieval
do not replay it; a material without an entry particle produces none.

For winch audio, add `.acp` projects to **SoundComponent > Filenames** and set
**Deploy Sound** / **Weigh Sound** event names. Supply `SignalsManagerComponent`
and connect **Volume Signal** to dynamic linear gain. Keep native attenuation
flat across the supported 1000 m range. Named spatial events repeat while the
operation runs. Missing gain input suppresses playback and logs a warning.

**Sound Range** scales the distance falloff; **Sound Volume** scales gain. Zero
for either mutes. Falloff X is distance/range and Y is linear amplitude. Preserve
the inherited curve ID when overriding. Sound Offset follows the boat; Sound
Fade Out ends voices on completion/interruption. Hold and Start Lowered are silent.

**Effects > Snap Effect** supplies an independent one-shot particle and sound
at the mouth. Clear individual resources or the object to disable them. Offset
uses world axes; Water Clearance lifts the cue above local water. Rendering
peers play new breaks once; late join and normal weighing do not replay them.

## Hold a heading

One bow attachment allows stern swing. Separate bow/stern or port/starboard
attachments provide yaw lever arms but still permit motion. For a floating dock,
use Manual points targeting uniquely named `PM_MooringAnchorComponent` children
on the dock. Breast lines restrain separation/yaw; fore/aft spring lines restrain
sliding. Dynamic endpoints receive equal opposite forces. A missing marker
delays setup. [Adelaide](https://github.com/ShelbyJenkins/mil-slop/blob/main/ArmaAssets/Adelaide/README.md) provides
four-anchor integration; use the [boat checks](validation.md#pm-p09-boat-anchors-use-the-dock-runtime).
