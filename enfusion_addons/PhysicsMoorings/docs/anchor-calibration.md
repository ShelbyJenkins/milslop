# Calibrating an operated boat anchor

Choose grip from delivered boat thrust, response from sustained holds and
moving catches, then strength from the measured safe/break interval. Configure
in Workbench. [Authoring](anchors.md) owns placement, controls and presentation;
[validation](validation.md) owns the live checks. Keep temporary sources,
profiles and captures outside the checkout under the
[repository validation rule](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/validation.md).

## 1. Establish geometry and physics authority

Use the intended hull, loading, sea state and production placement. Inspect
effective inherited settings and world overrides in Workbench. Start with
healthy fittings; disable Break Strain while isolating tension strength, then
restore strain and fatigue for separate checks.

Place the mouth at the hull outlet. Operated Auto Terrain drops vertically.
Measure speed at engagement after Deploy Time and Settle Time, when the endpoint
is captured, rather than at the command press. A stale body pose can produce
initial extension and a false catch load. Water reference height is the hull's
model-origin floating height, not the outlet height.

Use the intended Surface Slack. Separate free fitting travel from loaded
extension and anchor movement. If the pilot owns the rigid body, enable Predict
On Owner and verify actual ownership. Test server and connected-owner pilots,
including transfer. Owner prediction does not decide authoritative breaks.

## 2. Set the seabed budget from thrust

Measure delivered horizontal thrust with the normal engine/helm operating.
Confirm RPM, gear, clutch, brakes and startup/spin-up; full throttle input alone
is not evidence of full propulsion. Include effective handling/world overrides.
A starting estimate is hull mass times effective full-ahead acceleration, then
verify the force the owning pilot receives.

For one positive-mass Auto Terrain anchor:

```text
F_grip = Anchor Mass * 9.81 * Seabed Drag Multiplier
multiplier = desired F_grip / (Anchor Mass * 9.81)
```

Choose plausible virtual mass first. Increasing mass and reducing multiplier
can preserve grip while changing drag response. Zero mass fixes the endpoint.
Positive mass with zero multiplier retains inertia without resistance. Drag
keeps its initial depth even on maximum-reach trace misses.

A modest grip surplus above outward thrust is a starting point for holding.
Wind, water, heading and load sharing still require measurement. To let one
anchor drag while several hold, place each budget below maximum thrust and
check the actual distribution. Do not infer capacity from anchor count alone.
The [Adelaide guide](https://github.com/ShelbyJenkins/mil-slop/blob/main/ArmaAssets/Adelaide/README.md#bridge-anchor-controls)
owns that hull's integration.

## 3. Size horizontal extension and settling

Surface Slack is an unloaded circle around the endpoint. Outside it, the rode
pulls radially at outlet X/Z and centre-of-mass height. Depth does not enlarge
the radius. Hull yaw can move the helm/stern farther than the restrained fitting.

Continuous-time estimates under sustained outward load:

```text
elastic extension = outward load / Stiffness
creep speed with Stiffness zero = outward load / Damping
```

Finite step size, fitting leverage and anchor drag change the measured response.
Positive Stiffness permits bounded extension below grip. Damping controls
transients; it cannot increase holding capacity. Hold outward full thrust for
at least 60 s. Record free travel, elastic extension, late drift and grounded
endpoint movement separately. Lower grip temporarily to check dragging, then
restore it. Increasing K/C cannot make an overloaded endpoint hold.

For example, 25 kg with multiplier 110 gives 26.98 kN grip. A 24.37 kN outward
load leaves about 11% surplus; at 150 kN/m, estimated extension is 0.16 m.
With 0.15 m Surface Slack the fitting radius is about 0.31 m. This calculation
is a candidate tune, not a live acceptance result.

## 4. Measure planar catch loads

Catch Response Time supplies the first accepted outward pull's prediction
window. Impulses and virtual-anchor movement still integrate the actual step.
Returning to slack does not rearm the window. A new owner-prediction state uses
the same startup treatment; Manual, Fastener and resetting lines do not.

```text
x = horizontal extension beyond Surface Slack
v = signed outward relative speed at the planar force point
dt = actual physics step
T = Catch Response Time
xCatch = max(0, x - v*dt) + v*T
```

Stiffness responds to extension and Damping to signed radial speed. Inward
speed reduces tension, tangential speed adds no damping, and tension never
pushes outward. Boat speed alone is not radial speed; Anchor Mass is not the
hull's effective mass.

Record first trial peak and final coupled load. Mechanical failure is checked
before accepting anchor movement; grip-capped force and one-second Log Lines
samples can hide the peak that decides failure. Deploy Time also changes the
engagement speed by allowing acceleration or coasting.

1. Hold geometry, sea state, Surface Slack, grip and Catch Response Time fixed.
   Choose Stiffness from tolerable extension.
2. Measure extension, signed speed, actual step and effective mass for slow,
   cruising, near-top and terminal catches. Separate the first pull from later peaks.
3. Adjust Damping for settling and catches, then recheck sustained holding.
4. Repeat sampling phases if changing Catch Response Time. It changes contact
   response, not steady grip or integration time.
5. Re-catch an intact line after inward travel to check ordinary continuing
   response. Re-measure whenever force settings change.

## 5. Choose strength from a measured interval

Across repeated intended conditions, find the maximum checked safe load and
minimum terminal-catch peak that must break:

```text
maximum safe load < Break Tension < minimum terminal-catch peak
terminal overload = terminal-catch peak / Break Tension - 1
```

For maximum allowed overload fraction p:

```text
Break Tension >= maximum terminal-catch peak / (1 + p)
```

If this lower bound reaches the minimum terminal peak, no single threshold
satisfies the interval. Resolve geometry/reference errors first, then revise
K/C, conditions or the required band. Repeat wave phases after native terminal
speed settles. Max Lower Speed must permit deployment at the required speed.
Check the bounded final impulse and immediate release.

## Shared small preset and larger consumers

Inspect the shared operated prefab and the consuming boat's effective values
in Workbench. Large hulls need their own mass, grip, response, strength and
fitting-health tune. Use [Catalina](https://github.com/ShelbyJenkins/mil-slop/blob/main/ArmaAssets/Catalina79/README.md)
and [Adelaide](https://github.com/ShelbyJenkins/mil-slop/blob/main/ArmaAssets/Adelaide/README.md) for hull placement
and controls. A small-boat tune does not validate a ship.

## A short live validation sequence

Use the owning project's launcher and reconnect after source changes.

1. Confirm living/seated ownership, delivered propulsion, mouth placement and controls.
2. Lower at rest, drive outward/inward, steer around the anchor and hold outward
   thrust. Repeat reduced grip and restore it.
3. Run slow, cruising and near-top safe catches with healthy fittings. Remove
   temporary velocity constraints before restraint engages.
4. Reach terminal speed through the native helm and lower normally. Establish
   the safe/break interval from engagement speed and checked peak loads.
5. Inspect break effects, released cable, broken labels, weighing and wrench reset
   on owner/observer. Repeat server-hosted driving, late join and owner transfer;
   see [PM-P15](validation.md#pm-p15-grounded-rode-grip-and-boat-owner-prediction).
6. Save settings in the owning prefab. Restore damage/fatigue and validate them
   independently. Remove temporary instrumentation/worlds.

## Presentation and diagnostic traps

- Immediate slow-drop break: check initial stretch/reference pose, inherited K/C,
  strain limit, units and fitting health.
- Boat escapes: compare outward thrust with grip, check horizontal extension,
  Stiffness, deployed/ready state and actual owner prediction.
- Inward movement or stern swing: measure the restrained fitting before changing
  forces. Free travel and tangential motion are expected.
- Endless outward creep: check Stiffness zero or load above grip.
- Terminal drop never breaks: check speed gate, winch/coast delay, delivered power
  and the pre-drag trial peak. A local force cap can conceal the server's trial.
- Cable gaps or stale shape: inspect parenting, live updates, mesh length and
  piece/node detail. Thickness and depth compression are presentation settings;
  do not retune Surface Slack to hide a rendering defect.
- Model misses the cable: adjust model offsets/angles at its shackle eye rather
  than moving the physical outlet. Test stowed and deployed poses.
- Missing splash: check the contacted ocean material's entry effect and active
  particle simulation after a rendered frame. Initial underwater samples do not replay it.
- Quiet winch: check bank gain, listener distance, normalized falloff and dynamic
  gain input. Avoid applying native attenuation a second time; see
  [CBM audio](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/CatalinaBoatMixer/docs/sound.md#anchor-operation-sounds).
- Missing immediate snap cue: observe several frames and check resource resolution,
  client receipt, moving mouth position and water clearance. A valid audio handle
  alone does not establish playback; IsAudible returns listener distance.
- Instrumentation-only loader failure: preserve BaseContainerProps on temporary
  modded effect classes and inspect loader errors before retuning assets.

Use normal player spawning. Manual possession must finish the local loading
lifecycle; a leftover loading screen can pause SFX. Keep diagnostics outside the
checkout and record actual elapsed time rather than assuming callqueue sampling
matches its requested interval.
