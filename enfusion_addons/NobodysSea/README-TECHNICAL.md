# Nobody's Sea

Nobody's Sea moves a world's native ocean between WMO sea states 0-9 and adds scripted
current to native ocean and river water. It depends on Arma Reforger only, and overrides
`Terrains/Common/Water/Ocean/Simulation/oceanSimIsland.emat` (same GUID; State 1,
256x256 grid, patch size 1111) so presets can transition from it, changing every world that uses it.

## Ocean controller

The shared controller starts at State 1. Place one controller per ocean. Each prefab
presets the **Weather Coupling Mode** dropdown; no mode writes global weather:

- [Weather Drives Sea](addon/Prefabs/NS_SeaState_WeatherDrivesSea.et) maps global wind to the
  sea state and, by default, to wave direction. The schedule is inactive.
- [Independent, Weather Direction](addon/Prefabs/NS_SeaState_IndependentWeatherDirection.et)
  runs the schedule while wave direction follows global wind direction.
- [Independent](addon/Prefabs/NS_SeaState_Independent.et) runs the schedule alone.

All three inherit the [shared controller](addon/Prefabs/NS_SeaStateController.et). Point its
**Simulation Material** and **Surface Material** at the world's ocean materials.
Retail builds read an ocean's waves only when they build it, so whenever the sea changes
every machine rebuilds its ocean by spawning two copies of the world's world entity from
[NS_OceanRebuild](addon/Prefabs/NS_OceanRebuild.et): one without an ocean, then one with the
controller's materials. Each copy re-applies the world entity's prefab settings. Only the
latest copy stays, and `GetGame().GetWorldEntity()` returns it.
[Sea-state tuning](docs/sea-state-tuning.md) covers the per-state materials, transitions
and the **Plugins > Nobody's Sea** actions.

On the authority, `NS_SeaStateComponent.SetSeaState(code, seconds)` starts a transition
(negative seconds use the template's time; rejected while weather drives the sea),
`CanSetSeaState(code)` validates one before a match, and `SetWeatherDriven(enabled,
followWeatherDirection, oceanWindAngle)` hands control between schedule and weather,
cancelling **Auto Cycle** and any unfinished transition. `SetIndependentCurrent(x, z)`
is rejected while **Wind Drives Current** or **Live Material Tuning** is on.

Invalid authored values on a sea, current or river component stop the game at load: a
FATAL log line names them and the game closes. A beach ball or generator with invalid
values logs an error and stays off.

## Current

The engine has no ocean-current API, so `NS_CurrentComponent` pushes dynamic buoyant
bodies touching `WST_OCEAN` water with scripted impulses on each body's simulation
owner; vehicles keep their native prediction. The shared controller turns on **Wind
Drives Current**, which runs the current along the global wind at **Current Per Wind**
(2%) of its speed in every weather mode; turn it off to use **Independent Current X/Z**
at any speed, or uncheck the current component's **Enabled** for none. **Affect
Swimming Characters**, also on, pushes actively swimming local owners.
`BuoyancyComponent` cannot be modded globally, so bodies are found by a
bounded census of loaded dynamic bodies. Contact uses `IsInWater()` because a floating
body's centre of mass can sit above the surface. For native rivers, place one [river
controller](addon/Prefabs/NS_RiverCurrentController.et) per `RiverEntity`; see [river
current](docs/river-current.md).

Vehicles receive current every physics step so turns do not expose individual batched
impulses. **Push Period** controls loose bodies only; water-source queries still share
the controller's bounded budget.

How quickly a body takes up the current depends on its `BuoyancyComponent`
**Hydrodynamic Scale Linear** and **Buoyancy Depth Offset**, and its `RigidBody`
**Linear Damping**. If the controller cannot read these settings or Linear
Damping is 1 or more, the body gets no current and a warning names it once.

## River bank fit

Raising a river's spline pushes its waterline outward while the generated mesh keeps its
authored width, leaving the mesh edges hanging over the channel. `NS_RiverBankFitEntity` lays the
water out along a guide instead: nest it in the polyline shape that carries the `RiverEntity`,
beside a spline that guides the river, nested there too, and tick **Lay Out**. The fit never moves
the guide, and writes the water shape's points, one every 4 m along it, each midway between the two
shores its water meets and as wide as from one to the other. The engine draws one width centred on
each point, so the point moves instead of the spline having to run down the middle of the channel.
A rock or a wall standing on the terrain counts as a shore, and a tree, a bush or a bridge deck with
the water's room under it does not.

A river is laid out only once: **Lay Out** leaves one whose points already carry fixed widths as
it is, and changing the spline or a setting never lays one out, so edits made to it by hand stay.

**Fit Heights** additionally moves each point so the water sits at the highest level its banks
hold, held running downhill the way the spline already falls. A point in the sea keeps the sea's
level, so the river meets the sea level with it. **Spline Offset Up** then lifts the water above
that level while the widths stay fitted to what the banks hold, so raising it raises the river for
a deeper channel.

**Target Depth** changes what Fit Heights aims at: rather than filling the channel to its banks
it carries that much water over the bed, which is all a boat needs and is what keeps a river
inside its banks. Spline Offset Up does not add to it. Water may not run uphill to cover a rising
bed. A river with no water to start in comes up out of the ground at its head, just over the bed,
and deepens downstream only as its bed falls away.

A river that runs into another river carrying a bank fit meets that water's surface: the surface
is the least its water may stand at there, and backs up the river until its own level rises above
it. Everon's own rivers carry no fit and are not read.

**Min Width** raises the water wherever less than that width of it runs unbroken across the spline,
a rock in the channel or a narrow slot, until it does or the banks hold no more. The rise is carried
upstream, so the river still runs downhill.

The bed is the lowest terrain within 4 m of the guide, so a stone in the channel stands in the water
rather than lifting it. **Target Depth** stops **Bank Margin** below the lip of a flat beside the
channel, a road or a field, so asking for depth never floods one; **Min Width** may still raise the
water over it. A section that reaches along the river at a hairpin rather than across it takes its
neighbours' edge, and each edge is eased out to the furthest of its neighbours' within 8 m, since
the straight edge drawn from point to point would otherwise cut inside a bending shore and stand in
the air. Inside the sea the water is as wide as where it leaves it. Once the water is laid out, the
guide is hidden in the editor each time the world opens, so its points are not in the way of
editing the water's by hand; undoing the layout brings it back. Being nested in the water rather
than holding it, the guide hides and moves on its own.

After the layout, once when a world opens, and whenever the river's own settings move its water,
it measures the surface the generator actually built rather than working out a second time what
it ought to have built: the ribbon's real world-space edges and the strip between them, against
the ground beneath. Water left standing above the ground is the fault, along the side edges and
across the river's two ends, where the whole strip faces open air; the air it stands in is filled
with a red wall down to the ground, so it is visible from anywhere the river is.
**Show Faults** off hides a water's walls.

## River mask

A river laid over one the world already has draws two surfaces, and the lower one reads
through the upper wherever it is within the water's visibility, which for river water is a
metre. A sub-scene cannot delete an entity it inherits, so [NS_RiverMask](addon/Prefabs/NS_RiverMask.et)
removes the covered river a frame into the running world, which is the earliest one inherited
from the parent is there to remove. World Editor would not save that removal, so there the mask hides
what it covers instead, and shows it again once the mask is deleted.

A river the world came with has no name and cannot be given one in World Editor, and the only
thing that tells it apart there is its **GUID**, which no script can read while the game runs.
So set **River GUID** to the GUID shown on that river and the mask resolves it, in the editor,
to a point on the river and keeps that point; the point is what finds the river later. Retype
the GUID if the mask ever reports it was never found. The removed river's surface still answers
water queries at its own height, so this hides it rather than taking its water away.

A lake carries a name instead, and keeps it into the running world, so **Lake Name** is the whole
handle and needs no GUID. What the name finds is the outline; by then the generator that draws the
water stands on its own inside the outline's bounds, so that is what the mask looks for there and
removes. Its water answers queries afterwards the same way a removed river's does.

## Experimental vehicle reconciliation

`NS_VehicleReconciliationComponent` is an opt-in replacement for native car movement
corrections on a buoyant, client-driven vehicle. Add it in Workbench to a vehicle with
`NwkCarMovementComponent` and `RplComponent`. It leaves input replication and both
peers' physics running, sends precise server states to the driver, and corrects physical
linear and angular velocity from errors at matching timestamps. It does not change
the camera or play back hull poses. Workbench exposes the two acceleration limits.

The component suppresses native corrections on both peers for the vehicle's lifetime,
including on land. Disable it before starting the world to use native corrections;
it cannot restore undocumented native allowance defaults during play. Do not combine
it with another component that controls network poses, such as large-ship playback.
Feedback pauses when its last matched state is over half a second old and resumes
when fresh states arrive. Large separations recover gradually at the acceleration
limit. Validate collisions, ownership changes and interrupted updates before deployment;
see [vehicle reconciliation checks](docs/validation.md#ns-vehicle-reconciliation).

## Floating props

[NS_BeachBall](addon/Prefabs/Props/NS_BeachBall.et) and
[NS_HeavyFloatSphere](addon/Prefabs/Props/NS_HeavyFloatSphere.et) are 0.8 m server-simulated
floats listed in Game Master. `tools/source-assets/floating-props/build_floating_props.py`
regenerates `NS_FloatingSpheres.blend` in background Blender and exports both props
through Enfusion Blender Tools to the Workbench started by
`tools/Open-NS-AssetWorkbench.ps1`. Keep the existing resource GUIDs.

A beach ball at rest on land sleeps until it is hit, a character comes within 6 m or water
reaches it; a floating ball stays awake.

A client's copy of either sphere collides with characters but not vehicles, because a
vehicle driven from that client would stop dead against a copy only the server moves.
The server resolves the hit. For beach balls, the driver sees a local mesh bounce
away at contact and blend back to the replicated position over 0.3 seconds.

[NS_BeachBallGenerator](addon/Prefabs/Props/NS_BeachBallGenerator.et) launches
[NS_GeneratedBeachBall](addon/Prefabs/Props/NS_GeneratedBeachBall.et) from its origin like a
particle emitter, aimed relative to its own rotation. Only the authority spawns them;
each ball replicates itself. That prefab adds an empty `InventoryItemComponent`, so the
generator can hand each ball to the garbage system under its stock item rule (Lifetime 300).

Native movement replication sends a copy's height in 2 cm steps, so a client draws a
slowly rising or sinking float as a pulse of steps. `NS_ProxyHeightSmoothingComponent`,
on both spheres, draws the copy's height smoothly through those steps while it is at the
water's surface. Client copies of every vehicle with `SCR_VehicleBuoyancyComponent`, from
any add-on, are smoothed the same way, except on the driver's own client, which simulates
the vehicle. A prop from another add-on with a plain `BuoyancyComponent` needs the
component added.

The smoothing and the experimental reconciliation run as added update points of
`MotorExhaustSystem`, a base-game script system. A mod that overrides that system's
`InitInfo` or `OnUpdatePoint` without calling `super` stops both.

## Development

Use the project and world launchers in [tools](tools). Workbench refreshes the resource database
after checkout or resource GUID changes. See [test worlds and suites](docs/testing.md),
[validation](docs/validation.md), and the [Everon trials](Trials/README.md). The automated
suites live in the unpublished [test content project](TestContent/NobodysSeaTestContent.gproj).

## Release gate

`tools/Run-MultiplayerValidation.cmd` must end with `outcome: COMPLETE`. Then complete the
[validation](docs/validation.md) checks for what changed.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project Name | Nobodys Sea |
| Preview Image | [nobodys-sea-workshop-1920x1080.jpg](docs/art/workshop/nobodys-sea-workshop-1920x1080.jpg) |
| Screenshots | [nobodys-sea-montique-into-waves.jpg](docs/art/workshop/screenshots/nobodys-sea-montique-into-waves.jpg), [nobodys-sea-beach-balls-river.jpg](docs/art/workshop/screenshots/nobodys-sea-beach-balls-river.jpg) |
| Contributors | None |
| Summary | Sea states 0 to 9 for the native ocean driven by a schedule, by script or by the world's wind. Adds ocean and river current that carries boats, floating props and swimmers, and a beach ball. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | ocean sea waves weather current river boats water scenario gamemaster |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with ten sea states, ocean and river current, floating props, and scenario authoring tools. |
