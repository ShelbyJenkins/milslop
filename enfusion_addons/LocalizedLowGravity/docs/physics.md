# Gravity, spatial variation and wind

This page describes the gravity-only spheres in `Prefabs/GravityAreas`.
They affect loose dynamic bodies and vehicles; characters and their attached
equipment are excluded. Native character gravity is a separate
[research topic](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/player-gravity-research.md), not an authored zone option.

For a free rigid body, uniform gravity produces the same observable result as
a force through its centre of mass: translation without a turning moment.
A rigid body can contain many collision shapes, but those are not independent
hull sections with separate gravity. Separate bodies joined by constraints are
a different case. The [live hull comparison](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md#llg-02-gravity-distribution)
checks this distinction in Enfusion.

The public engine API exposes a global gravity vector, a per-body gravity
enable switch, ordinary body impulses, and impulses at a specified world-space
point. Our field leaves native gravity enabled and adds a mass-scaled correction
impulse at the centre. Uniform correction therefore does not directly create
roll or pitch. Off-centre rope forces and collisions can.

Reforger's water buoyancy is a separate component. The vanilla BRDM2 prefab
configures buoyancy depth, a scaled/offset bounding volume, and separate linear
and angular hydrodynamic resistance in `SCR_VehicleBuoyancyComponent`.
The wooden shipwreck used here does not acquire that component by changing its
rigid body from static to dynamic. The public scripts do not expose the native
water solver's exact sample/integration scheme; this project makes no claim
that it samples every hull triangle.

## What this field does

The base gravity multiplier is modulated by a smooth, static X/Z pattern
relative to the volume origin. Variation is measured against normal world
gravity: base zero and variation 0.05 gives patches from -0.05 g through +0.05 g.
The centre patch accelerates upward. There is no time-varying wave, hull-point
sampling, buoyancy force, target altitude, or leveling torque.

A body samples the pattern at its centre of mass. Crossing into another patch
changes its acceleration, not its position or existing velocity. The sphere's
edge blends back into normal gravity. Consequently this is not an indefinite
hover guarantee: a body can rise, fall, drift, hit something, or leave. A rope
can restrain the motion and apply a turning moment at its attachment.

## Zone discovery

Use the [area placement prefabs](authoring.md) for new spheres; existing
`LLG_LowGravityVolume.et` instances do not need to be replaced. Each volume
creates an internal, non-blocking scripted
trigger at runtime. It has no rigid body, TouchComponent or tornado dependency.
Entry adds eligible roots to the affected list. Exit removes them; several
overlapping children still represent one vehicle or loose body.

The native trigger performs periodic discovery. The force loop no longer
searches the world; it updates only registered bodies. Engine callbacks maintain
membership; they are not polled. Position-dependent gravity is still evaluated
during motion, not frozen at entry. The two intervals under
`05 Performance` can be tuned independently; fallback force timing is frame-quantized.
This is an event-driven interface over native queries, not query-free physics.

After each completed query, cached occupants reconcile the list without another
spatial search. This covers deletion without exit events and attachment changes.
Invalid or newly attached bodies are also rejected before force application.
Disabling or deleting a zone clears membership; enabling it seeds discovery
again, including objects already inside. Body gravity was never disabled, so
ending the effect stops the correction impulses rather than restoring a guessed
gravity value.

An exact centre-of-mass boundary check prevents continued
effect outside the sphere while an exit callback is pending. One eligible
geometric winner prevents overlapping zones from applying duplicate impulses.
This does not eliminate discovery latency on entry: an entire fast crossing
between queries can still be missed, and teleports are discovered on a subsequent
query. No swept-crossing or CCD policy is added by this change.

Ordinary affected objects need no new prefab component. Membership is local
runtime state; the existing per-target physics-authority check still determines
which peer may apply forces. Remote-client discovery, authority changes and
runtime networked-zone lifecycle require the [hosted review](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md#llg-06-trigger-driven-gravity)
before multiplayer acceptance. No CPU-performance improvement is claimed from
query counts alone.

## Optional native physics-step updates

Authored dynamic bodies can carry `LLG_GravityBodyComponent`. It evaluates the
same registered field at the body's physical centre of mass on each native
simulation step. Enabled handlers are skipped by the area's ordinary force
loop, so the two paths do not stack. Entry wakes a sleeping body so its native
simulation callbacks can start. A handler also checks its cached membership
when asleep, so an ownership change cannot leave it waiting forever for a
simulation callback. An unchanged normal-gravity field does not repeatedly
wake it. The trigger, exact boundary check, overlap
selection, authority check and character exclusions are shared.

This addresses temporal jitter: rendering and fixed-frame callbacks need not
run at the body's physics frequency. Cancelling several gravity steps with
one larger impulse can produce an alternating velocity even though the average
acceleration is correct. The handler still uses centre counter-impulses and
leaves native/world gravity unchanged; it is not a buoyancy implementation.
Unmodified objects retain the generic path and are not silently converted.
See [physics-step validation](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md#llg-11-authored-body-physics-step).

The direct physics transform is centred on the rigid body's centre of mass,
not its model pivot. Sampling that transform's translation avoids adding the
centre-of-mass offset twice. Hull-local rope markers require the inverse
conversion; this does not introduce distributed hull buoyancy.

Native vehicles are different from loose replicated props in multiplayer.
Vehicle forces must run on the authoritative server as well as the owning
client's prediction. Applying a force only on the owning client was observed
to be reconciled away by native car movement. The shared force gate now follows
that distinction; it does not take ownership, modify player controls or change
the vehicle's prediction settings. This correction still needs attended
driver/pilot and latency validation. The installed game's
`SCR_PushVehicleAction` uses the authority-or-owner-proxy simulation rule too.

## Wind is explicit

This component does not assume that native weather wind pushes arbitrary
loose props. It explicitly applies horizontal drag toward an authored
world-space wind velocity to affected bodies. A free body can consequently
drift out of the area; moorings oppose drift while they remain intact.
This does not affect characters.

This is independent of the world's weather. Set coupling to zero to disable
both breeze and drag. Setting the wind vector to zero while leaving coupling
positive still damps horizontal movement. Water resistance, sail aerodynamics
and wind-induced hull torque are not implemented.

Primary references: the installed engine's `Physics` / `PhysicsWorld`
interfaces and `Prefabs/Vehicles/Wheeled/BRDM2/BRDM2_base.et`.
The public [Physics API](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysics.html)
documents the body/point impulse distinction.
