# Mooring validation

These checks exercise the sandbox's `LLG_` restraint with the
`LocalizedLowGravityTestContent` fixtures. Physics Moorings supplies PadEye and VineGrip
art and owns the separate `PM_` runtime. The sandbox's project-boundary gate is
[LLG-R06](#llg-r06-restraint-package-boundary).

LLG-R03 and LLG-R05 currently fail. Read them before running anything occupied.

## LLG-R01: moored motion and load release

Outcome: a slack tether never pushes, a loaded tether restrains its attachment,
and an enabled overload release requires sustained demanded load above its
threshold. Disabling load breaking must preserve restraint regardless of that
threshold. There must be no unexplained twitching before an impact.

Method: open `LLG_MooringImpactTest` with both launchers disabled. Observe
the undamaged hull and four lines from a fresh Workbench Play session.
Check the no-load-break control, then deliberately collide with the hull.
Repeat at different frame rates. Separately use the existing stress world for
its clearly labelled direct-impulse overload; do not call it a vehicle crash.

The quiet-boat regression runs `LLG_FloatingBoatTest` with its stress impulse
disabled, no client, and a 60 FPS dedicated host. All four lines stay intact and
their sampled extensions and applied loads stay bounded across successive
samples - around 0.55 m and 3 kN per pair on this scene - with no script
exception. The scene has an authored spatial field and explicit wind, not
simulated buoyancy. A bounded log is not a visible review: the COM coordinates,
shared force budget, and handoff blend need watching in Workbench.

The no-impact diagnostic isolated an alternating velocity from render-timed
counter-gravity and fixed-frame restraint. The corrected boat uses native
simulation callbacks for both forces and physical rather than interpolated
attachment coordinates. Dedicated samples at 60 FPS (`6bdf0f20`) and 20 FPS
(`6c218b18`) matched over consecutive 1/60-second physical steps. The
no-load-break control remained intact carrying several thousand Newtons,
despite its authored 1 N threshold. The user's attended confirmation above
establishes the quiet visible-motion result; these measurements supplement it.

Overload baseline: before the native-step correction, the 20 FPS stress run
(`827d412e`) released the user's first and third lines at approximately
43.30 kN and 26.90 kN against 35 kN and 25 kN limits. The saved high-threshold
second line did not release. This was the existing scripted hull impulse,
not a cut or native collision. The native-step change still needs overload
requalification. That legacy scene also reached below-floor coordinates;
its collision fixture is not accepted.

Limits: real vehicle impact stability, extreme stiffness,
rotational effective mass, ground contact and destruction transitions require
review. Do not tune an intact hull using a run that has already destroyed it.
Bullet cuts, manual release and anchor-damage actions are deliberately deferred.
Native endpoint deletion still cannot retain its restraint.

## LLG-R02: Workbench and dependency resources

Method: reopen the rope project, compile, load each authoring prefab and inspect
the rope appearance in Play. Check the dependency separately from the adapter.

Limits: the final editor preview/rope rendering has not been visually reviewed.
The installed dependency still emits its own demo-resource/material warnings,
including `Simple_Weave_UV.emat` and `FireGeo_Material.gamemat`. No dependency
assets were copied or patched to hide these. Native base-game
`SlidingTrackMaterial` and minimal-world manager/HUD warnings also remain.
The local multiplayer client logged a native `SCR_ChatPanel.HandlerAttached`
null-pointer exception; the user nevertheless spawned, entered and drove the
test vehicles. Chat itself has not been qualified or patched.

## LLG-R03: authority, replication and join-in-progress

Low-gravity vehicle motion is deferred and belongs to core validation, not this
case.

Outcome: authority captures one rest length and attachment, and release state
replicates. Loose props receive impulses on one physics owner; native vehicles
receive corresponding authority and owner-prediction forces, with no impulses
on an ordinary remote client proxy. Restraint must remain continuous through
ownership changes without ejecting or killing the driver. Joining must not
recapture a stretched distance as the rest length.

Method: use the self-contained `LLG_VehicleHandoffTest` with a real client.
Compare its free jeep with its grounded tethered jeep under normal native
vehicle gravity and prediction. There are no gravity zones, contact
experiments or projectile launchers; both vehicle gravity handlers are
disabled. The tether retains the attended fixture's original attachment and
3 m slack, giving a 13 m rest length. Load breaking is disabled.

Use `Run-LLG_RopeDriveTest.ps1` from the rope test project's tools and the
[documented sequence](authoring.md#scripted-native-driving-reproduction).
The initial diagnostic character is placed in the driver seat using the
native seat-teleport option. Forward pedal input starts the engine/selects
drive under the parking brake. After forward gear is confirmed, the script
ramps to full throttle, loads the tether for 12 seconds, stops with the
parking brake, requests animated exit, waits ten seconds outside, and
requests animated re-entry. Repeat for three cycles. Do not enable the old
empty-vehicle force probes in this run.

Actual throttle/gear, motion, driver life/occupancy, load and replication
ownership are observed on the live peers. The server only observes; the
script does not call GiveExt, inject driving impulses, set vehicle velocity
or teleport the vehicle. The native character and vehicle controllers
remain responsible for driving and seat transitions. Native damage,
gravity and prediction are enabled. Second-client, latency and
late-join-after-release checks are separate.

This check currently fails, and the failure is the reason the case exists.

The original attended run ended in severe visible snap-back, driver ejection
and death: the loaded return to server ownership sampled 22.7 m extension
against a 13 m rest length and roughly 118.8 kN applied force, then a collision
death and a native access violation in replication processing about 1.3 seconds
after handoff. That stack carries no resolved engine symbols and identifies no
script cause. Target binding by replicated ID worked; streamed clients must not
depend on authored scene names.

The scripted harness reproduces the motion half of that without low gravity, an
artificial impulse, or synthetic ownership transfer: repeated backward client
position corrections during the second drive, after the first loaded exit and
re-entry, with rope extensions around 19 m against the retained 13 m rest
length and client velocity-prediction residual peaks around 1 m. The server's
own peak residual in the same runs stays near 0.1 m or below, so the
discontinuity is a client/server difference rather than a solver output. The
full ejection and death chain has not been reproduced.

The harness's failure criterion is qualified driving and load, at least three
residuals above 0.25 m, and a peak above 0.5 m. Residuals compare COM movement
with trapezoidal velocity prediction over elapsed world time; they are
estimates, not engine reconciliation notifications, and gaps of 0.25 s or more
are excluded. Smaller residuals do not establish visually smooth behavior. The
continuous anchor observer samples even while remote vehicle callbacks are
suspended, and its handoff record - position, velocity, retained rest length,
last sampled load - may already reflect the transition blend. A run that fails
and then cannot complete a later drive cycle stays failed; do not read the
incomplete cycle as the result.

Sampled applied restraint saturates at 9,432 N for this jeep, consistent with
its body-wide 8 m/s^2 limit, while demand at large extension is far higher.
This is an elastic force-limited tether, not a native inextensible cable: the
acceleration cap is not a cap on extension, collision force, or occupant
acceleration.

Two controls worth keeping straight. With rope forces off, both peers record
720 native simulation callbacks per 12-second drive and zero submitted impulses
- but the server still records first-drive residuals above 0.25 m, so zero
client jumps must not be reported as zero residuals on both peers. And an
empty-body impulse and handoff comparison does not reproduce the large loaded
snap at all; it is a force-timing diagnostic and cannot qualify occupied
driving.

Limits: telemetry is not a screen recording. The ejection, death, and
native-crash chain, disconnect and reconnect under load, two simultaneous
clients, latency, helicopters, and late join after release are all unqualified.
The known native chat-panel exception still occurs on HUD startup. Mid-rope
contact belongs to LLG-R05.

Direct-world server mode binds port 2001 on all interfaces even though the test
client connects locally, and configured-server bind overrides do not change
that. The launcher refuses an occupied port and never stops another server, so
a live run needs an uninterrupted window rather than a workaround.

## LLG-R04: prefab authoring

Outcome: authors can place a fixed or no-load-break anchor, identify a body
and a named attachment, preview the link, choose automatic or explicit rest
length, and save independent settings. There is one unambiguous load-break
control on the adapter.

Method: follow [authoring](authoring.md). Move and rename a marker, duplicate
an anchor, edit only the copy, then save/reload and restart Play. Try a missing
target and a non-dynamic target and verify the diagnostics. Confirm the
no-load-break preset does not overload-release even with a very low threshold.

Limits: preview appearance, inspector ergonomics, manual duplication,
save/reload, scaled targets and author-controlled rest-length changes need
attended review. Restart Play after modifying an initialized attachment.

## LLG-R05: experimental mid-rope rigid-body contact

Deferred while LLG-R03 isolates endpoint restraint. Its contact scenes are
preserved but are not part of the active rope-only test. An attended crossing
produced no perceptible vehicle reaction, though contact detection and sampled
RPC delivery both worked.

Outcome: a body crossing the middle of an enabled line receives a reaction,
the line responds, and its deformed path affects the attachment load. Normal
boat moorings remain unaffected when this experiment is absent.

Method: cross the dedicated multiplayer scene's contact rope with its free
jeep. Observe vehicle deflection/deceleration and rope deformation together,
and correlate server requests with client receive/apply IDs. Repeat at a
controlled crawl, oblique angles, lower FPS and with multiple lines. Do not
infer usable collision from rope bending or an impulse API call alone.

The experiment integrates its force cap over frame duration. It still uses
the dependency's public particle API and bounded segment traces, not native
cable constraints. No contact-strength increase was made during this pass.
The current relay now applies native-vehicle contact impulses on the server
as well as routing them to the predicting owner, with a per-peer request-ID
duplicate guard. The earlier owner-only route omitted the authority force.
This correction has not yet been requalified by a controlled crossing; do not
infer a perceptible or stable barrier response from the revised route alone.

Limits: the contact-deformed path currently remains server-local, so matching
its attachment-force prediction on a client-owned target is still unfinished.
Sustained wrapping, momentum fidelity, tunnelling, solver ordering,
performance and reliable force continuity across ownership changes remain acceptance
items. PhysicsRope's inspected particle collision routine does not apply
reaction impulses to contacted bodies. Its `LayerMask` alone does not prove
that dynamic geometry is excluded by the response matrix. Rope environmental
gravity/wind matching and additional destruction actions are outside this pass.

## LLG-R06: restraint package boundary

Outcome: the `LLG_` restraint and placement prefabs load from this sandbox.
VineGrip's mesh, material and textures load from Physics Moorings; its two
`LLG_` placement prefabs stay here. Physics Moorings carries no `LLG_` script
or prefab and loads neither a test project nor Localized Low Gravity.
Localized Low Gravity loads no test project.

Method: compile Localized Low Gravity, Physics Moorings,
`LocalizedLowGravityTestContent` and this project against their declared
dependencies. This project declares Arma Reforger, PhysicsRope, Physics Moorings
and `LocalizedLowGravityTestContent`, and reaches Localized Low Gravity through
the last. Each must reach `Game successfully created.`
Confirm every world here resolves the restraint prefabs by their unchanged
GUIDs, that no local resource GUID is duplicated, and that no other project
references a restraint prefab.

The restraint uses Localized Low Gravity's `LLG_PhysicsAuthority` check.
Test-only force suppression and step logging are installed by the explicitly
enabled sandbox controller through `LLG_MooringSimulationExtension`; the
restraint installs no extension and knows no diagnostic command-line flags.

Limits: these are startup Game-module compilations, not full cross-platform
Script Editor validation. They establish nothing about gameplay, rope
appearance, multiplayer compatibility or prediction stability. The art-preview
world names four fitting prefabs that exist nowhere; this gate does not cover
them.
