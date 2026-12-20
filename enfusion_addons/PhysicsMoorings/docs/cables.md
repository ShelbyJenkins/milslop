# Authoring cable moorings

The server applies restraint and decides breaks. Rendering peers draw local
cables with no collision or force. For Lower/Weigh controls, use
[boat anchors](anchors.md).

## Configure a moored body

1. Add `PM_MooringComponent` to a dynamic body with positive mass. The consumer
   supplies physics, buoyancy and movement replication, such as RplComponent
   plus NwkPhysicsMovementComponent. The server keeps the body awake.
2. Add direct `PM_MooringPointComponent` children at mounting eyes. At most 32
   points are read. `PM_MooringPoint.et` is bare; `PM_AnchorPoint.et` adds
   fitting health, query geometry, wrench actions, anchor model and winch
   presentation through its shared `PM_CableFitting.et` base.
3. Choose **Auto Terrain**, **Manual** or **Fastener**. Auto Terrain traces once
   at Anchor Angle below horizontal, up to Anchor Distance; Lead gives its bearing.
   A miss fixes the endpoint at maximum reach. Manual binds a uniquely named
   `PM_MooringAnchor.et`; parent it to another dynamic body for a moving endpoint.
   The marker's fitting holds the line too, and the marker offers no tie-off.
   Missing markers delay setup; a marker on the moored body is invalid.
4. Set **Mouth Distance** along the socket's local +X, or Lead without a socket.
   **Use Socket Lead** uses the socket's initial +X for trace bearing; swivel
   does not move an automatic endpoint. Fasteners use the point/Lead mouth.

Configure in Workbench and preserve inherited component/object IDs.
`PM_MooringSettingsComponent` holds shared settings but starts no simulation
alone. Consumer configurators resolve their own per-property overrides.

## Operated mooring points

Use `PM_MooringAnchor.et` at both ends: on a pier or as a native child of a boat
or floating dock prefab at its cleat. Each point has one `LinePoint` fitting.
The main point is the rope attachment and interaction location. Configure its
**Mooring** group for pairing and rope length; `LinePoint` holds fitting health
and reset settings.

Moorings expose tie range/speed, capture and pairing. Cable forces, breaking,
maintenance, owner prediction and **Command Hold Time** are shared with anchors.
Seabed drag, surface slack, winch timing and anchor presentation belong to
`PM_BoatAnchor.et` only.

Use the generic `PM_MooringAnchor.et` on docks and
`PM_MooringAnchor_BrownRope.et` or `PM_MooringAnchor_BlackCable.et` on boats.
The variants set **Visuals > Cable Material**, also available on visible fittings.
An empty material accepts the mate's explicit material; two generic points keep
the default cable. Conflicting materials use the **Tie off** initiator's choice.
**Start Tied** prefers the moving end, then the first replicated component ID in
lexical order if both ends move. The choice is shared with joining clients;
untie and retie choose afresh. Physics and hardware materials are unaffected.

`PM_MooringAnchor_Cleat.et` supplies the two-horn cleat,
`PM_MooringAnchor_PadEye.et` the small metal mounting plate and eye, and
`PM_MooringAnchor_VineGrip.et` the organic sucker-foot fitting. All three
inherit this same base, including pairing, capture and maintenance. The base
has an empty **MeshObject** on `LinePoint` for fittings already built into a
boat model. New visual variants override that inherited MeshObject's **Object**
and fit both **Anchor Hit Box** components to their mesh. Keep the inherited IDs.
The model origin is the rope attachment: place the cleat about 4.8 cm, the
padeye about 8.2 cm, or VineGrip about 36.1 cm above its mounting surface. These
are attached fixtures with interaction geometry, not independent rigid bodies.

The Cleat and PadEye prefabs enable **Visuals > Tie Off Wrap**: a static tie-off
using the connected cable's mesh, diameter and material. **Shape** chooses it:
Figure Eight for a cleat's horns, Round Turn for a pad eye's bail, where the
line reeves twice through the bail and a half hitch taken back over the turns
locks them. The cable meets the bearing turn; wraps render within 40 m and
clear on untie, break or deletion.
For built-in cleats, enable the wrap and fit its **Offset**, **Angles** and **Scale**
in Workbench. Scale affects layout only. Montique's six cleats have fitted presets.

Players on foot within 3 m hold **Tie off** or **Untie** for one second. Tie off
shows and selects the nearest free point on another body within both points'
**Maximum Tie Distance**. Either end can start or release the connection. Each
point accepts one mate; same-body and fixed-to-fixed connections are excluded.
The server rechecks range, relative horizontal speed, fitting health and
availability when the hold completes. A static end delegates the one cable
solve to its moving mate. Untying immediately releases both points and permits
another nearby mate; it does not repair damaged fittings. A pair whose lines
have all snapped holds neither point: a new tie, including Start Tied, may
claim either end and releases the broken pair.

To start tied, select the main boat point and dock point (not their `LinePoint`
children), enter the same **Spawn Pair** on both, and enable **Start Tied** on
at least one end. Use a different pair label for each rope. Both points must
be within **Maximum Tie Distance**. Empty labels only auto-pair a moving body
with a fixed point. Two moving bodies, including a boat in a ship's wet dock,
require an explicit matching pair label. A spawner that creates boats at runtime
names the pair in code instead: `StartTiedWith` on the dock point starts the
boat's nearest free point tied to it, as MotorPool's **Tie Off Slot** does.
**Spawn Pair** only affects startup; subsequent player ties remain generic. The Workbench
entity menu **Mate with nearest mooring point on spawn** sets the pair and
starting state on both points. **Snap In Workbench** assists point and vehicle
dragging within **Workbench Snap Distance**, retaining heading and the desired
rope gap. The editor's undo restores placement. Cyan crosses mark points;
green lines show a nearby mate at holding length and amber shows a capture gap.

Set **Moored Length** in **Mooring** on the main point, beside **Start Tied**
and **Spawn Pair**. A connection uses the larger of the two Moored Lengths
plus the larger **Slack**, so using either end gives
the same holding length. **Capture Time** on the end running the cable controls
its smooth take-up from the current separation. It uses the dock capture ramp;
zero Moored Length closes the fittings to their Slack. Untie cancels capture.
Multiple independent points on a boat can hold separate lines to limit swing.

The moving end running the cable supplies **Stiffness**, **Damping** and break
limits. The three-dimensional cable applies opposite forces to moving mates.
The boat owner's client can predict pulls against fixed endpoints. Only
the server applies pulls against moving endpoints. We accept that the
captain may see a position correction as the line tightens.

Fitting damage, cable breaks and rope presentation use the shared mooring
system. Anchor counts and group commands exclude these mooring points.

In Mil Slop, put boat points in the boat prefab so arena snapshots preserve
native ancestry. Spawn Pair does not depend on scene entity names, including
points captured inside arena content.

## Fasteners

Fastener traces the full Lead from 0.5 m behind the mouth up to Anchor Distance,
skipping the moored body, fittings, vehicles and characters. Dynamic hits carry
the endpoint; static/terrain hits fix it. A miss holds nothing and retries from
the live mouth. Fasteners draw no cable and retain hardware after breaking.

**Fastener Break Stretch** limits extension in metres; zero disables it. **Pin**
adds a joint with per-axis **Pin Play** and free rotation. Dynamic-body pins
suppress mutual collisions while any pin holds. Negative **Pin Break Impulse**
disables the native joint limit; damage/stretch limits still apply. A failed
joint falls back to line force. Unpinned **Slide Travel** permits movement along
the point's local Z before extension adds force or breaks it.

Two fixed fasteners with zero Pin Play and negative Pin Break Impulse share a
native hinge along their connecting axis. This holds both ground points against
loads from moving attachments. After each physics step, solver drift is removed
from the fixed hinge pose and velocity while retaining rotation about its axis.
Losing either fastener removes the hinge and leaves the surviving fastener as
an independent point joint, held at its ground point the same way with every
rotation free; resetting the second restores the hinge.

Any nonnegative **Seat Height** enables startup seating by height, pitch and roll,
preserving horizontal position/heading. Placement searches 3 m either way along
leads, holding the body still for up to 2 s. After that the body falls and seats
once a lead finds a surface; nothing fastens before seating. The seated pose then rises until the
body's mesh and solid support shapes clear terrain and the static objects under
it that stop characters. Solid shapes clear them by 0.12 m, room for physics
contact margins, so fixing the pose does not trap a penetrating collider against
its joints. The mesh never touches them, so it clears them by only 0.02 m.
It pitches about fasteners on a moving body, or lifts when
every fastener meets fixed ground, while those fasteners' leads still reach their
surface. An obstacle it cannot clear is logged as an error. Keep all seat heights
negative to retain the authored pose.

## Sockets and cable visuals

Place `PM_MooringSocketComponent` under a cable point. The S3 P/N socket prefabs
use local +X for the exit and enable Swivel. Set Mouth Distance to the model's
exit and restrict yaw/elevation for nearby structure. **Pitch Bearing** and
ascending **Lift Keys** define seating: each row is elevation degrees, outboard
metres and vertical metres. Offsets interpolate, stay zero below the first row
and hold the last above it. Socket geometry has no independent rigid body.

The default renderer is `Prefabs/Rope/PM_MooringRopeAnchor.et`. Replacements need
PhysicsRopeComponent and no RplComponent; an empty resource hides cable only.
`PM_LocalRopeComponent` draws the assigned length while pinned and uses PhysicsRope
after release. Keep **Mesh Length** at the source length and supply a matching
short **Filler Prefab**. Cable Material overrides segments/fillers, not hardware.

**Thickness Scale** changes transverse mesh diameter. Positive **Visual Segment
Length** fits short pieces, including the last span; zero retains whole/filler
layout. **Node Spacing** controls curve/released-rope nodes independently of mesh
length, capped at 63 by PhysicsRope; zero uses Mesh Length. The small anchor rope
uses 0.305 m pieces, 0.61 m node spacing and a 2.44 m source. These settings do not
change force or strength.

Pinned curves bow when assigned length exceeds separation and straighten as
slack is consumed. Cables hide beyond 300 m, update less often with distance
and draw straight beyond 200 m. **Snapped Rope Linger** zero disables timed
deletion. Dedicated servers create no ropes. Unavailable moving endpoints hide
their cable; intact cable returns when the replicated body streams in.

**Snap Effect** plays an optional particle/sound once at the mouth. Empty fields
skip their part; late join does not replay it. Boat model, animation and audio
settings are in [anchor presentation](anchors.md#cable-material-anchor-model-and-operation-audio).

## Fittings: health, dismantle, repair and reset

A damage manager on the point gives independent fitting health. Destruction
releases the line, including while slack; line failure also destroys fitting
health. Without independent health, equal shares of hull-health loss release
lines, most stretched first.

For resettable health, use `PM_FittingDamageManagerComponent` with a non-default
**Fitting Hit Zone**. Default/unnamed hits redirect there; explicitly named hits
keep their target. The engine cannot heal a destroyed default zone. Keep its
explosive multiplier positive for blast targeting. `PM_CableFitting.et` supplies
this layout; consumers supply hit geometry and damage multipliers.

Loaded partial damage accumulates fatigue with rate:

```text
Damaged Mount Snap Rate * (1 - health)^2 * clamp(tension / Damage Reference Tension, 0, 4)
```

The random budget consumes elapsed physics time. Healthy/slack fittings add no
fatigue. Zero snap rate disables fatigue but retains destruction/mechanical limits.
Operated moorings add both fittings' fatigue to the shared cable's budget, using
the controlling moving end's rate and reference tension.

Add `PM_DismantleFittingAction`, `PM_RepairFittingAction` and `PM_ResetFittingAction`
to a fitting/descendant ActionsManagerComponent. Provide a reachable context,
set Use Offset/Range, and use NOT_IN_VEHICLE for on-foot work. Enable **Perform
Per Frame** with negative **Duration**; its magnitude is seconds per work loop.
The user must remain alive, conscious, in reach and holding the repair wrench.
The server rechecks at completion. Wrench Animation Command controls tool animation.

Dismantle destroys intact health. Repair advances surviving damaged health to
the next Repair Step multiple. Reset reconnects a destroyed fitting and restores
health only on successful seating. Failed/overloaded pulls remain destroyed.

Reset eligibility updates once a second and is rechecked at start. A line whose
other end is a destroyed mooring point fitting waits for that fitting's reset.
A cable mouth must be within rest length + breaking extension + Snap Distance of
its endpoint; a fastener must be within Snap Distance of its seat. Reconnected
lines winch from current span to rest length over **Pull Time** with mechanical
limits active. Pins return afterward. A fastener already within its rest length
pins on the next step. Unfastened fasteners reset immediately and resume tracing.

Custom fittings extend `PM_FittingComponent`, update SetWithinSnapDistance,
implement StartReset and call FinishReset on success/failure. `PM_GuidedPull`
supplies body/world seating; `PM_WrenchAction` supplies held tool work.

## Diagnostics and validation

At `-logLevel debug`, **Log Lines** prints stretch/tension once a second and can miss catch peaks.
Use the [validation checklist](validation.md) on the consuming bodies, including
moving endpoints, streaming and late join. Occupied boats need server and
connected-owner pilots; [owner prediction](anchors.md#operation-and-authority)
covers operated fixed Auto Terrain anchors and operated fixed pier moorings.
