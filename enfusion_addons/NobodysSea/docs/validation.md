# Nobody's Sea validation

Rules: validation (`docs/development/validation.md`). Worlds and settings: [test
configuration](testing.md).

## NS-SEA-001 — Template transitions

In NS_OceanTest, run **Transition** and inspect both directions of a calm-to-rough
transition. Each flash step must show the numeric simulation and surface values
interpolated at its state, including patch size. Auto Cycle must honor hold and
timing scale; a direct `SetSeaState(code)` request must reach its target. Include all
adjacent states in both directions and a return to State 0, reaching its saved amplitude,
wind and normal power. Shore switches must reach each preset's authored values.
Interrupted transitions and failed writes must restore the last acknowledged material
state.

Preview 0 to 5 over 50 seconds and then 5 to 0. The ocean must jump at each flash step
the transition panel predicts, through the adjacent-preset interpolation of States 1, 2,
3, 4, 5 (or 4, 3, 2, 1, 0), with no intermediate holds. Repeat with runtime
`SetSeaState(5, 50)` from State 0. Reverse between flash steps and check that the new
transition starts from the last step shown, its intermediate presets, and the new
deadline. A missing or incompatible intermediate preset must reject the request while
preserving the existing transition. Zero-duration runtime requests must still apply the
destination in one flash.

Use **Set Ocean Wind Direction** before and during an editor transition. The chosen
angle must remain fixed through every state, without changing world wind or material
files. Restore, switch presets, and start Play in separate runs; each must discard the
direction override. Repeat with 0, 137 and 360 degrees and an otherwise custom sea.

Give a target a different **OceanPatchSize**, including a small difference. Both editor
preview and runtime requests must reach it, interpolating patch size at each flash step.

Sample `GetOceanHeight` at fixed positions every frame around flash steps, at the
shortest durations the host uses: no sample may be nonfinite or an unavailable-query
sentinel.

## NS-SEA-002 — Height and appearance

Use the [tuning procedure](sea-state-tuning.md) to compare one saved material pair at
a time with current disabled and independent weather coupling. Compare each state's
measured height, spacing and period with its intended scene. State 0 has gentle motion,
not zero amplitude. Inspect faces, troughs, foam, scattering and authored shore wash
from the beach and a boat; reject folds, dark slits or broad flat gaps.
A numeric height alone does not approve appearance.

## NS-SEA-003 — Dedicated server and clients

Run **Multiplayer** with a dedicated server and connected client. A client that joins
after a sea change must show it at once, without a flash, with the server's wave height
within 10%. Each renders the selected world materials locally. Check a floating body and
boat for consistent motion rather than relying only on replicated numbers.

## NS-SEA-004 — Independent weather and current

Run **WeatherModeIndependent**, transitioning sea states while changing world weather
wind. The sea schedule must continue, world wind must remain under its original owner,
and the independent current must retain its authored vector. Check the same behavior on both peers.

## NS-SEA-005 — Material selection and cleanup

In a world with a different ocean simulation or surface material, set both material
references on the controller. Only the selected material should change. After controller
removal, unrelated weather overrides and authored materials must remain under their
proper owners. In Playground with **Live Material Tuning** ([test
configuration](testing.md)), the selected independent `.emat` pair must remain under
Material Editor control; the configurator must not reset its authored values. Disable
live tuning when checking scheduled material writes and removal restoration. A
missing or mismatched material must fail visibly without crashing. Recheck wave
calibration for a changed material. Removal must restore the world's authored ocean
materials. After each game update, Play a sea controller and check the log for
`NS_SEA unhandled material property`: a new engine material property disables every
controller until `NS_SeaStateValues` handles it.

## NS-SEA-006 — Weather Drives Sea

Run **WeatherModeWeatherDrivesSea** with a connected client. Sweep world wind across the
authored mapping points and between them; the sea must follow through fractional states
in flash steps. Once the wind has held still for a second, it must flash to the exact
values for that wind. A steady wind changes nothing.
The authored schedule and direct state requests must not take over. World weather wind
remains controlled by the weather system. **Weather Drives Wave Direction** is enabled
by default: global direction must reach ocean direction through the configured angle
mapping on both peers, including wraparound. Millidegree and smaller target changes must
reach the sea once the wind has held still for a second. Direction changes can
regenerate the spectrum; inspect rendered Play and native height samples separately from
height-only transitions. Disable the switch and repeat: weather direction changes must
then leave the authored ocean direction fixed.

## NS-SEA-007 — Independent, Weather Direction

Run **WeatherModeIndependentWeatherDirection** with a connected client. The schedule
must advance sea state while wave direction follows global wind direction. Change
weather wind speed and direction: height and ocean FFT wind speed must retain their
scheduled values, while direction follows the configured angle mapping. Repeat during a
transition, during a hold, and across angle wraparound. Manual
sea-state requests must remain available. Global weather values and override ownership
must remain unchanged by the controller, including after its removal.

## NS-SEA-008 — Wave surface and buoyancy agreement

At calm, moderate, and rough states, compare visible crests, script water-height
queries, a native buoyant float, and a boat. They must describe the same moving surface
within the limits of the selected material; a flat sea is not sufficient evidence.
Repeat after changing FFT patch/grid, amplitude, or choppiness. Drive through
neighboring transitions and inspect both endpoints and intermediate values before
compensating with hull forces.

## NS-SEA-009 — Live wave-height measurement

Enable the HUD's **Log Measurements** and hold a fixed sea for five minutes. Audit
`samples.csv`, the latest `waves.csv`, and `summary.csv` outside the repository.
Independently reconstruct mean-level crossings and each cycle's crest/trough from
raw timestamps and elevations; compare the pooled highest-third mean with the HUD.
Compare the first 180 seconds, the full 300 seconds, and nonoverlapping early/late
records. Target differences below 10%; inspect the four probe groups, upward versus
downward crossing results, and half-rate replay separately. Repeat representative
calm, moderate and rough seas; numerical agreement does not establish rendered shore
geometry or prove universal accuracy across untested spectra.

Verify that the grid covers one actual simulation patch without duplicate endpoints.
Material saves must clear the old result and gaps above 0.5 seconds must restart
capture. **Stable sample** must appear only with at least 180 seconds and 100 complete
waves, no sampling gap above 0.25 seconds, time-half, probe-group and downward-crossing
heights within 10% of the pooled height, and a half-rate height within 5%. In Play,
check each HUD status (waiting, collecting, stable, still variable) and that **Log
Measurements** adds no readouts.

## NS-SEA-010 — Flash Steps

Run **FlashSteps** with a connected client. A transition must change the ocean only on
its planned steps: one per **Flash Height Step** of the
templates' **Wave Height** it covers, in equal shares and at least one, the last exactly
on its target. A weather-driven sea must step when its wave height has moved **Flash
Height Step**, and once more after the wind has held still for a second, while the
current follows the wind between steps. Each step must reach the server's and the
client's materials at the shared flash time, with the client's screen white, and the
client's lightning and thunder must come 0.6 s before it. A step planned before the
pending flash joins that flash without moving it or repeating its thunder. A client that
joins sees the current sea at once, without a flash. In Play, watch and listen to a step
from a boat and from shore by day and at night; the change must not show through the
flash, and the other sounds must keep playing through the thunder.

## NS-CURRENT-001 — Ocean eligibility and cadence

Run **CurrentIntegration** and **CurrentWetRoster** in their assigned worlds. A dynamic
buoyant body touching native ocean water must enter the current roster; dry, static, and
inland-water bodies must receive no ocean impulse. A known dry body must join after
entering water, leave after exit, and a late wet spawn must be discovered by the bounded
inventory. Current-off phases must apply no impulses. Inspect a water-type boundary
after its bounded cache refresh.

## NS-CURRENT-002 — Shipped loose-prop synchronization

Run **CurrentNetwork** with a dedicated server and connected client. The heavy sphere
remains server-owned. During forward, off, reverse, and final off phases, only the
server applies current impulses; both peers must show the same direction, stopping
behavior, and close positions without sustained divergence. The client proxy applies no
extra current. Repeat visual observation after a late join. For vehicles with native
owner prediction, confirm both authority and locally predicted paths without a permanent
split.

## NS-RIVER-001 — River selection and network motion

Run **RiverNetwork** with both peers on NS_RiverTest. Referenced native rivers must
follow their own speed and spline direction through bends; runtime speed and reversal
changes must replicate. An invalid reference and an unselected river must apply no
current. A server-owned heavy sphere must move and reverse on both peers while only the
server applies impulses. Ocean, pond, and lake water must receive no river impulse; the
ocean controller must remain independent. Check confluences and river mouths in the
target world.

## NS-RIVER-002 — Manual river playground

Open NS_RiverTest in **Playground** with the bank spawn. The player must have free
control, beach balls and the heavy sphere must float or roll normally, and current must
remain active beyond a minute. Wading keeps native movement; actively swimming players
drift on their simulation owner. Compare movement with, across, and against the flow.
**RiverMotion** records a focused trace, but the human feel check remains required.

## NS-RIVER-003 — River speed from elevation

Run **RiverElevation** with both peers on NS_RiverTest; its controller has **Scale With
Elevation** on. On the server, the current at the midpoint of every creek span must
equal River Speed times the square root of that span's fall multiple, within 0.002 m/s,
over at least 90% of the creek's length. It must still match with River Speed halved
and be zero at River Speed 0. Reversing the flow must keep every speed and reverse every
direction. A range of 0.75 to 1.25 times River Speed must hold spans at both limits. A
heavy sphere and a beach ball then drift through a slow stretch (about 0.45 m/s) and a
fast one (about 1 m/s). Each prop must drift within 15% of the current along its path,
and each kind must cross the fast stretch at least 1.5 times as fast as the slow one.
The client joins
after that, must sample the same speeds, and its player, placed in a slow stretch, must
swim with the current within 15%. Sites, timings and tolerances are attributes on
`NS_RiverElevationTrialComponent`.

## NS-CURRENT-003 — Motion and cost

Run [current performance checks](current-performance-world.md) with current off and on,
keeping population, graphics, streaming, and settling controls fixed. Before reading
frame times, the report must show the expected server and client body counts, actual
streaming, water contact, simulation ownership, current recipients and continuing
movement. Watch a free floater, a powered boat, and a moored object for startup holds,
visible jerks, unexpected braking, or increased tension. At the intended population,
compare server and client frame times, network traffic, and actual drift. Do not accept
a timing improvement when controls drift, streamed bodies differ, or the client is
VSync-bound.

## NS-CURRENT-004 — Swimming players and AI

With **Affect Swimming Characters** on in an ocean and a sufficiently deep river, the
locally controlled player and server-owned AI should drift while actively swimming, stop
receiving current on dry ground or during wading, and show no duplicate force on remote
proxies. Run **SwimmerParity** and **RiverSwimmerParity** with a connected client;
compare player, AI, beach ball, and heavy sphere drift without collisions. Review motion
from both players' views and measure cost at the intended swimmer count.

## NS-CURRENT-005 — Linked sea and current

Run **CurrentOnly** and **WindCoupling**, then review all three weather-mode prefabs.
With **Wind Drives Current** on, the current runs along the global wind at 2% of its
speed on both peers, in every weather mode. With it off, independent current stays fixed
through sea transitions. Check zero wind, high wind, angle offsets, reversal, and return to
fixed current. The link must not change roster size or per-body cadence.

## NS-CURRENT-006 — Client population and streaming

Use **Population** and **Streaming** in the [performance
runner](current-performance-world.md). Hold 999 moving server bodies while comparing 0,
111, and 333 actual client replicas. Zero means absent replication nodes. Move the real
client/camera toward and away from the groups; record where bodies enter and leave, and
verify remote server bodies continue drifting. Native streaming must be measured for the
installed build, not inferred from a radius setting.

## NS-CURRENT-007 — Drift through the body's own drag

In the same current, a beach ball and a heavy sphere must settle at the current's speed,
the ball sooner, as their own `BuoyancyComponent` drag and `RigidBody` **Linear Damping**
give them. Turn current off and on and change a vehicle's native owner: motion must
restart from existing drift without a speed snap. A body whose drag cannot be read must
get no current and a warning naming it. In an isolated test, a deliberately invalid
setting must stop the game at load with a FATAL log naming it.

## NS-CURRENT-008 — Turning on a line

In a world that also loads Baiae Bridge and Catalina Boat Mixer, turn the sea state
controller's **Wind Drives Current** off, set **Independent Current X/Z** to a
0.5 m/s current and keep the wind at 6 m/s or less. Moor a `BB_FloatingDock` by one line
and lower an empty Catalina 79's bow anchor, each across the current. Each must turn
until its line leads into the current and the hull lies downstream of it, then settle
there.

## NS-CURRENT-009 — Entry, collisions and changing current

With a dedicated server and connected client, repeat at **Push Period** 4 and 16.
Launch a heavy sphere into water at 10 and 36 m/s, collide two floating spheres
head-on, and restart a 0.2 m/s current while a submerged sphere is moving at 10 m/s.
Measure the current's impulse separately from native collision and water forces:
its horizontal velocity correction must not exceed twice the local current speed,
and it must not add vertical velocity. Bodies must remain finite and settle back
to the current's speed. Turning current off must stop its impulses.

Turn and reverse a flowing current, then return to 0.8 m/s and check steady drift.
Run **RiverElevation** to check bodies moving through differing elevation-derived
speeds, including decreasing speed along their path; verify the connected client's
swimmer drift as well. Check both peers for movement discontinuities.

## NS-VEHICLE-RECONCILIATION

Add `NS_VehicleReconciliationComponent` to a stock amphibious vehicle test variant
in NS_OceanTest, then repeat with the Catalina and its normal held throttle controls.
Use a dedicated server and connected pilot. Compare acceleration, sustained turns
in both directions and coasting with current off, following and opposing the boat.
Measure physical poses and velocities on both peers at matching server timestamps;
compare pitch changes between consecutive frames with native corrections enabled.
Confirm both native throttle and held throttle on each peer. Check the driver's view
manually as well as the telemetry.

Apply a disturbance only on the server and verify that the client's physical state
converges. Repeat after interrupted state delivery, seat exit/reentry, ownership
transfer, high-speed water entry and collisions. Corrections must remain bounded,
must stop using stale errors and must not restore pre-collision momentum. Check land
driving too: this opt-in replaces corrections for the entire vehicle lifetime.
Observers must keep their native replication, and deleting a vehicle or restarting
the world must release its reconciliation state. Large positional and rotational
separations require explicit recovery checks before enabling this experimentally
on a production vehicle.

## NS-FLOAT-001 — Original spheres

In the ocean playground and **FloatingProps** suite, inspect both original models,
collisions, native water contact, Game Master names, thumbnails, and LODs. The beach
ball and heavy sphere must float on both peers, respond differently to equal impulses,
and follow server-owned movement without duplicate client simulation. Compare same-time
positions after contact. From a connected client, drive a car into each sphere on dry
ground: the car must not stop at it, and the server must move it. Repeat after
rebuilding from the [editable source](../README-TECHNICAL.md#floating-props).

## NS-FLOAT-002 — Beach ball behavior

In river and ocean playgrounds, verify that the beach ball floats with a shallow
waterline, rolls and bounces differently on soft and hard ground, and can be pushed by a
standing or crouched player on dry ground; both rigs start their balls in the water, so
bring one ashore first. A prone or swimming player must not push or
hit it. With empty hands and the ball in reach, fire must hit it in the aimed direction;
repeat from a connected client. Observe its slow spin and drift in current, its landing
on water, and its replication after a collision.

## NS-FLOAT-003 — Client drawing of floats

Run **RiverRapidMotion** with a connected client. Every beach ball and heavy sphere
drifting in the water must rise and fall with it on the client without 2 cm steps or a
1-4 Hz pulse, and stay within the suite's limits of the server's height at the same
point of its track. Then, with two clients connected, watch an amphibious vehicle such as
a BTR-70 drift in the creek and on an ocean swell before, while and after one client
drives it: the other client must draw it as smoothly.

## NS-HEIGHT-RULER — Visual crest and trough scale

In NS_OceanTest and NS_MontiqueSeaTrial, in Edit mode and Play, move the placed
`NS_OceanHeightRuler` and set lengths of 10, 100 and 1000 m. Change ocean wind through
saved material edits, editor previews and a runtime controller: the long edge must
follow wind while the horizontal center and level zero stay fixed. Waves must pass
through without collision and stay readable behind the translucent fill. Hiding its
layer or disabling it must remove all shapes and labels, and a dedicated server must
create no drawing resources.

## NS-HEIGHT-CALIBRATION — Automatic upper-limit tuning

In an animated ocean in Edit mode, start State 7 from **Calibrate Sea Height** and State
8 through `NS_SeaHeightCalibrationPlugin.Start`, one with a too-high and one with a
too-low starting correction. Early corrections must occur only above 110% or below 45%
of target, after 60 seconds, 100 waves, passing quality checks and three consecutive
five-second readings; brief threshold crossings and moderately low heights must wait.
Each correction must ramp over ten seconds and start a fresh measurement. Success needs
one stable 180-300 second sample within 10% of the upper limit and changes only
`OceanHeightCorrection` in the saved simulation material; a later Play HUD reading must
agree. After a patch-size change the probe grid must follow the actual patch. The
wave-height and calibration panels must stay readable in a narrow viewport and agree
with the result snapshot and logs.

Cancelling mid-ramp, switching state, starting Play, editing a material or closing the
world must restore the saved correction without changing the file. An invalid grid, a
paused or inconsistent ocean, or a run that cannot converge must end without saving.
Every failed state must finish with `m_Saved` false and a useful reason. State 0, State
9 and concurrent starts must be rejected without touching the ocean.
