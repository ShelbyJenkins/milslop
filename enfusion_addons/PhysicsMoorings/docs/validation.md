# Physics Moorings validation

Follow the [repository validation rule](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/validation.md).
Compilation checks loading; live rendered sessions establish behavior.
[Integration suites](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/PhysicsMoorings/tools/tests/README.md) cover line
state, teardown, operated anchors and cost. Use Workbench to change fixture settings.

Fixtures:

- PM light body: `Worlds/Testing/PM_MooringTest/PM_MooringTest.ent`.
- Dock/fittings: BaiaeBridge's `Worlds/Testing/BB_MooringDemo`.
- Boat anchors: CatalinaBoatMixer Trials' `Worlds/Testing/CBM_HMASAdelaide_Anchored`.
  Substitute normal Adelaide for raised-start cases.

Host with a connected observer. Controls also need a living seated driver;
use native held actions to check menu discovery and transport. Test server and
connected-owner pilots, owner transfer, late join during break/reset/operation,
and stream-out/in. State must recover without duplicate presentation or replayed
break cues. Deployment, dragging, damage and breaks remain authoritative.

## PM-P01: reusable package boundary

PhysicsMoorings must compile and resolve resources with only its declared base
game and PhysicsRope dependencies. Compile it without consumers, then compile
consumers against it. Check missing resources, unknown members, duplicate GUIDs
and inherited component/object IDs. No BaiaeBridge or Localized Low Gravity
resource may be required.

## PM-P02: cable runtime and visual extraction

In a rendered light-body/dock session, cable endpoints must meet fittings and
pieces/fillers must join without gaps or duplicates. Compare slack/taut states,
the short-piece boat preset and dock whole/filler layout. Move/turn the source
and inspect a socket whose live pose differs from its reference. On break the
tail must fall from the displayed curve. Emptying the rope resource or deleting
the owner must remove local ropes.

## PM-P03: anchor modes and proportional breaking

Auto Terrain hits bind terrain and misses use maximum reach. Move/rotate the
source without recapturing endpoint or rest length. Manual fixed and moving
markers must retain their binding; place a moving marker under rotated ancestors
and check equal opposite pulls. Missing markers defer setup.

At equal fractional extension, compare short/long cables and test strain and
tension limits separately, together and disabled. A mechanical cable break must
transfer one strength-bounded final pull, then no force. Damage, fatigue,
fastener failure, endpoint loss and weighing must add no final breaking impulse.
Stream/delete one bound body while another line survives; the survivor continues
and an unresolved moving binding waits for the body without remeasuring length.

## PM-P04: attachment health and wrench release

Use projectiles/explosions on exposed boat/dock fittings. Hits must route into
fitting health while the default Structure zone survives. Hull shielding is
allowed. Destroy a slack fitting and confirm release, including DESTROYED zones
with residual health. Independently managed points must not also follow hull
health; unmanaged points retain proportional hull-health release.

Compare healthy, slack and partially damaged loaded points over elapsed time.
Only the loaded partial damage adds fatigue. Check damage agreement on host,
observer and late join. Wrench procedures are in PM-P07.

## PM-P05: spring on a light body

Observe the unchanged light-body fixture for at least three minutes. Four
fallback cables must hold without corner jitter, alternating zero/spike loads
or unexpected snaps. Effective corner masses must be positive and comparable.
Record drift, speed, wave conditions and loads; fixture loading alone is not a pass.

## PM-P06: configured consumers

Compile BaiaeBridge and load its dock/bolt/clevis/socket settings without unknown
members. Bolts must be rope-free fasteners, hide on destruction and return on
successful reset. P/N sockets must follow lift/clearance settings without clipping.

Break a cable and bolt: each rendering peer plays its respective particle/sound
once; dedicated servers create no local effects and late join replays none.
Override Snap Effect through its inherited ID, then clear fields/object and
confirm only the selected presentation disappears.

## PM-P07: fittings are dismantled, repaired and reset

Use native held wrench actions. Dismantle releases intact restraints once;
repair advances damaged surviving health by the authored step; destroyed fittings
offer reset. Nonpositive repair steps offer no work.

Cancel, drop/switch wrench, leave reach, die, become unconscious or delete the
target during a hold. Ineligible work must be rejected and animation must stop.

Reset cables, fasteners and hinges inside/outside their snap distances. Successful
pulls seat before healing; failures remain destroyed/retryable. Mechanically
overload a reset and reset several fasteners together. Rope/socket state, restored
health and body seating must agree across peers and late join.

## PM-P08: pinned, sliding and unfastened fasteners

Pin two dynamic bodies, pitch/roll them, then break/reset the pin. They must
move together while pinned, suppress mutual collision, collide again after the
last pin breaks, and regain the joint after reset. Unpinned Slide Travel permits
local-Z travel and applies force/breaking beyond it.

Start over water and bring a surface under the point: an unfastened point must
attach. Repeat above/below/tilted placement, an embedded mouth and zero settle
time. Seated fasteners must initialize correctly; ocean water reference starts
level at the authored floating height. On a sloping river or bank, automatic
cables must attach from the settled dock pose without snapping on setup,
whether the terrain endpoint is submerged or dry.

## PM-P09: boat anchors use the dock runtime

Use anchored Adelaide with four separate assemblies and normal hull/buoyancy.
Disturb bow/stern with engines off. Intact lines oppose extension; a single bow
line permits more stern swing than several separated lines. Compare Auto Terrain
hit/miss and Manual bindings to a replicated moving dock. Water animation must
not pay out extra cable. Empty Rope Anchor Prefab removes visuals only.

## PM-P10: operated anchors and helm permission

Use raised/anchored Adelaide with driver and observer. Individual commands must
appear in the native pilot menu. Driver Only rejects passengers, on-foot users
and another boat's pilot. Lose seat/reach before confirmation and confirm rejection.

Weigh one anchor: restraint lasts through Weigh Time, then disappears without
snap/healing while other anchors remain down. Cancel a partial hold and submit
competing completions; no partial/duplicate transition may occur. Weigh, move/turn
and lower again: capture fresh endpoints without moving/stopping the hull.
Check excessive-speed lowering rejection/interruption, unrestricted lowering
with Max Lower Speed zero, and weighing under way.

Repeat rotated/offset slots, independent Controls, Driver Only off, missing
Manual marker, broken fitting and rapid weigh/lower. Hidden hit geometry follows
the outlet without physical contact. Weighing preserves damage; stowed destroyed
fittings reset in place before lowering. Deleting/detaching busy or deployed
assemblies removes forces, ropes, hidden geometry and presentation.

## PM-P11: anchor timing, appearance and winch audio

Give Hold/Deploy/Weigh distinct durations. Helm and nested controls use the same
hold. Early release is silent; confirmed operations finish once and show remaining
time. Test zero operation times, interruption, Start Lowered and mid-operation
late join.

Configure model offsets/angles/scale and inspect Workbench stowed preview, both
runtime poses, slot movement, destruction/reset, Show Stowed off and empty model.
Cable Material affects segments/fillers only. Empty rope resource preserves force.
Animated model/cable share the endpoint during lowering/weighing; broken rope
releases from its displayed curve. Visual Depth Scale changes appearance only.
Manual fixed/moving bindings and reset winching must retain correct presentation.

Check ocean Water Entry Splash on an observed lowering crossing, including zero
Deploy Time. It plays once and advances after a rendered frame; late join,
initial underwater samples, Start Lowered and retrieval replay none.

Assign supported Deploy/Weigh audio with the volume signal. Hold is silent;
operation sound follows the boat, loops beyond sample length and ends on completion,
interruption or deletion. Compare volume/range zero, half gain, near/far listener,
re-entry and late join. Missing events/gain input remain silent.

Break while an action context is open on host/client. Individual labels show
(broken) while deployed, weighing and stowed until reset. Group labels count
broken assemblies only in their matching command state.

## PM-P12: whole-boat anchor commands

Use raised-start Adelaide's native group commands. Seat/reach restrictions and
hold cancellation match individual actions. Lower some individually, then Lower
all; only eligible raised anchors start. Weigh all includes broken deployments
without healing. Busy/damaged/speed-limited assemblies neither block peers nor
restart. Carried boats with matching IDs remain untouched.

Give different hold times and let the longest-hold assembly change availability
during confirmation. The group still waits for the longest authored time,
including unavailable/already-satisfied anchors. Individual winch times remain
independent. A satisfied command starts no timer, sound or recapture.

## PM-P13: authored anchor surface slack and moving deployment

Compare Surface Slack 0, 0.15, 1 and 2 m; save/reopen inherited overrides. The
fitting moves freely inside that radius and pulls outside it, with loaded
extension additional. Shallow/deep drops must preserve the horizontal radius.
Healthy display length follows displayed vertical span and unchanged Surface
Slack. Manual, broken and resetting lines retain recorded/reset-paid length
scaling. Permanent cables still use three-dimensional Cable Slack.

Drive/turn during lowering. Preview follows the boat; engagement commits a fixed
vertical endpoint. Grounded movement creates slack, extension or drag without
recapturing it. Compare stationary, slow, cruise and terminal catches, then inward
travel and re-catch. Overload transfers a bounded final pull and releases without
teleporting the hull.

Compare first-contact phases with fixed Catch Response Time, then edit it in
Workbench and repeat. Its first accepted outward pull uses the prediction window;
later slack does not rearm it. Impulse/drag integration retain actual dt. Manual,
Fastener and resetting lines retain their ordinary response.

## PM-P14: authored anchor mass, seabed drag and endpoint replication

Under gradual pull, a positive-mass endpoint holds below resistance and slides
above it. Compare mass and multiplier independently, mass zero, and positive
mass with zero resistance. Slack stops drag; Y and rest length remain fixed on
terrain hits and maximum-reach misses. Other anchor modes do not acquire drag.

Overload a catch and slow/re-stick a dragging anchor. Failed steps reject candidate
movement and clear force/virtual velocity after the bounded final pull. Observer
presentation moves smoothly and converges at rest. Snap between snapshots and
confirm the released rope uses the final endpoint. Late join, streaming and
redeployment clear stale interpolation.

## PM-P15: grounded rode grip and boat-owner prediction

Use the consuming small boat and Core Large/Adelaide presets with server and
connected-owner pilots. Outward force acts horizontally at outlet X/Z and
centre-of-mass height. Inward/tangential travel permits pivot/swing; no heading
lock, outward push or vertical support force is added. Check pitch/heave in waves.

Record free travel, loaded fitting extension, hull translation/yaw, helm/stern
travel and endpoint movement separately. Below grip, positive Stiffness bounds
extension; above grip, the endpoint slides. Damping alone may creep. Both K/C
zero remove rode force while destruction/retrieval still work. Shallow/deep drops
retain the same Surface Slack.

Use the [Catalina anchor check](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/CatalinaBoatMixer/docs/checks.md) for sustained
full-throttle holds and native moving catches. Repeat late join, owner transfer
and rapid redeploy. Incomplete snapshots must not reuse prior deployments.
Dragging, damage and breaks remain server decisions; Manual, Fastener, dynamic
endpoints and resetting fittings retain their force paths.

## PM-P16: generic mooring points

Inspect the base, Cleat, PadEye and VineGrip mooring prefabs in Workbench.
Only boat anchors should expose seabed drag, surface slack, winch and anchor
presentation settings. Both must retain fitting health and wrench actions;
anchor deployment-point overrides must survive the shared fitting ancestry.

Place `PM_MooringAnchor.et` on a boat and a pier, with six native cleat points
on the Montique. In a hosted session with a connected client, use the on-foot
menu at either end to tie and untie. An unnamed free point selects the nearest
available point on another body. Two points own exactly one cable, both ends
show the same connection, and simultaneous holds cannot claim an occupied mate.
Same-body, fixed-to-fixed, out-of-range and excessive relative-speed ties fail.

Start Tied with a shared Spawn Pair must select that mate even when another
free point is closer. Untie, move within range of a different free point and
retie; the initial pair must not restrict the new connection. Repeat between
two moving boats and between a boat and floating dock. Delete either connected
body and confirm its mate becomes free with no orphan cable or force.

Observe capture from a displaced position: the rope takes up over Capture Time
to the larger Moored Length plus the larger Slack, without teleporting either
body. Untie during capture releases immediately. Hold alongside for at least
three minutes in waves with the anchor stowed. Verify multiple lines, fitting
damage, break and reset, client-held actions, boat ownership transfer and late
join. Anchor indicators and group controls exclude all mooring points.

Dismantle the fixed pier fitting while untied, reset it and tie off again. Repeat
after destroying either fitting while tied; untie, reset destroyed fittings and
reuse the pier. The connected client must see reset eligibility and restored
health. Apply partial damage separately to the boat and pier fittings, then load
the cable: either end must consume its fatigue budget and eventually release the
line. Damage both ends to verify their contributions add. Healthy loaded and
damaged slack lines must not consume fatigue. For a short isolated run, increase
Damaged Mount Snap Rate and disable mechanical break limits in the test world.

In Workbench, use the mating context menu, move an enabled point and its boat
within Workbench Snap Distance, and undo. The boat retains heading, the gap
matches holding length, distant/unrelated vehicles are unaffected, and saved
spawn pairing survives Play and a Mil Slop arena snapshot.

## PM-P17: paired cable appearance

Host with a connected client. Tie BrownRope and BlackCable boat points to
generic docks from either end, then test two generic points and matching or
conflicting explicit styles. Explicit beats generic; conflicts use the initiator,
including fixed-end initiation. Segments and fillers match; hardware is unaffected.

Start Tied conflicts use the moving end, then the first replicated component ID
in lexical order when both move, regardless of initiation order. Check late join,
streaming, break/reset and retie to a different style: both peers must show the
current choice without stale material or duplicate rope.

## PM-P18: tie-off wraps

Host with a connected client. Tie brown and black points to rotated Cleat
fittings and Montique's built-in cleats. Both wraps must match the cable's
material/diameter, meet its ends and follow the boat without sliding or clipping.
VineGrip and points with Tie Off Wrap disabled must stay bare. A PadEye draws
the Round Turn shape instead: the line must reeve through the bail and the
tail fall clear of the leg, with no rope inside the bar or the plate.

Check untie/retie, conflicting styles, break/reset, endpoint deletion and late
join for stale colours or leftover pieces. Stream a fixed cleat out and back:
its wrap must disappear and return without moving the recorded cable endpoint.
Cross 40 m and return to check culling.
Workbench Offset, Angles and Scale must fit the wrap without changing cable
diameter, mooring forces or capture length.
