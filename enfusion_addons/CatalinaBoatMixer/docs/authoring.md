# Adding a boat

Create an independent add-on with its own `.gproj`, resource catalog, assets and
launchers. Depend on the base game, CBM Core and the source asset's add-ons.
Core supplies Physics Moorings transitively. Set `addon` and `prefab` in
a [boat config](../README-TECHNICAL.md#projects) to the owning add-on and production prefab.
Run `tools/Sync-EnfusionWorldLaunchers.ps1` from the private repository after adding worlds to either repository.
See setup and the
asset pipeline for shared procedures.

Commands below run from the CatalinaBoatMixer add-on directory; `<boat-config>` is the
path to the boat's config. Asset exports need
Workbench open on the owning project with its Net API enabled.
For rebuild recipes that import shared Python modules, see the
Python setup.

## Source model and collision

Author the collision geometry in the source model.

For bought models, configure `visual` and `collision.source_colliders`, then
follow `docs/bought-models.md` in the shared authoring workspace to import the
model and derive its source colliders.

A collider's `passages` can clear narrow walkways. Inspect the resulting visual
overlap; collider clearance alone does not establish that players fit through
the visible hull.

Use the hull and part collision data in JSON to measure the model before
building its convex colliders:

```powershell
python tools/measure_hull.py <Boat> <colliders.json> [<part-colliders.json> ...]
python tools/measure_hull.py <Boat> <colliders.json> --at=x,z
python tools/build_collision_scene.py <boat-config> <colliders.json> --check
```

Use `collision` to name source colliders and set levelling. The convex colliders
carry the boat on terrain and against rocks and other vehicles, so they follow
the hull like any vehicle's: a `shell` covers it from the keel to the sheer in
convex pieces and leaves the cockpit open. A seam pushes the boat along its
pieces' cut faces, so shell pieces overlap and every cut that reaches the skin
runs level or along the hull; a cut across it would brake the boat on whatever
it scrapes. Boats without a shell divide the keel
into stretches, each up to its `top_y`. An awake boat aground pays for every
terrain and object triangle under a convex collider's bounding box about eight
times what a capsule or a box costs there, so a ship keeps one convex stretch,
the bow whose ramp rides it up a shore, and traces the rest of its hull with
`keel_lines` and `keel_boxes`. The engine reports a capsule's ground contacts out to
about its own radius beyond its surface and keeps four per capsule, so a fat capsule on
uneven ground loses the contact that carries it to ground that is merely near, and the
boat sinks in and is pushed out again. Give a line that meets the ground an `arc`, the
part of its surface the hull shows: it is then built from capsules of `keel_part_radius`
no longer than `keel_part_length` along that arc. Its `keel_preset` meets terrain and Static
objects only, as CharNoCollide does, and its lines and boxes stay clear of
everything placed aboard: a Static collider overlapping one pushes the boat
without end. VehicleSimple excludes characters, so a
convex collider may extend above the walkable floor. Only these colliders meet
the world: a walkable trimesh uses VehicleComplex, which carries characters and
dynamic props but touches no terrain, Static object, vehicle or falling debris,
and a FireView copy of it takes bullets, AI sight and the helm's deck traces.
Bodies and dropped weapons fall through VehicleComplex, so the shell's `floor`
slab holds them under a raised floor. Negative `--at` coordinates need the `=`
form.

List a detailed source trimesh in `collision.simplify` to build it with fewer
triangles. A connected piece becomes its convex hull when the hull stays within
0.25 m of the collider: a girder becomes a box, and no gap a person fits through
closes. Every other piece, such as a deck shell, propeller or railing, stays
within 1 cm: only faces already in one plane merge.

Build, export and verify the collision model:

```powershell
blender --background --python tools/build_collision_scene.py -- <boat-config> <colliders.json> <add-on>/Assets/Vehicles/Boats/<Boat>/CBM_<Boat>_Collision.fbx <scene.blend> --export --port 5775
blender --background <scene.blend> --python tools/render_collision_views.py -- <Boat> <out-dir>
```

Author `.xob.meta` before the first export to fix resource identity and material.
Add `--model <model.fbx>` when the config's helm needs parts from the source model.
The exporter retains existing `GeometryParam` entries. Remove the relevant entry
when changing a collider preset or material. After import, use Workbench's Model
Editor to check geometry, bounds, layer presets and materials. For a config with
`keel_lines`, run `blender --background --python tools/update_keel_colliders.py -- <boat-config> <collision.fbx>`
on the exported FBX and reimport it.

## Boat prefab and registrations

Inherit `Core/Prefabs/Vehicles/Boats/CBM_Boat_Base.et`. Patch inherited blocks
under their existing IDs. Author the physics model, mass and centre of mass,
buoyancy, propulsion, part slots, helm compartment and door, camera, repair
contexts and Game Master name. Keep Trials probes and movement markers out of
the production prefab.

Supply the helm's `m_TurnRadiusBySpeed` curve in the production boat prefab,
patching the block inherited from `CBM_Boat_Base.et`. Its X axis is speed in km/h
and Y is native full-steering radius in metres. Ship integration owns this data;
placed boats and variants inherit it without route-level authoring. Existing
Measured Turn Radius can seed a constant curve. That full-ahead measurement is
anchored to a turning speed inferred from thrust, drag and keel resistance,
rather than assumed to have been measured at every speed. Keep pivoting separate from the
underway curve, and validate the estimate against the boat's movement.
Montique and Catalina start with constant curves from their existing measured
radii; Adelaide starts with a coarse speed-dependent estimate. Navigation and preview combine the curve with the existing outboard, rudder
and damping data to distinguish powered turns, coasting and differential thrust.

For a levelled source, transform slots and interaction positions consistently:

```powershell
python tools/measure_hull.py <Boat> level --prefab <source.et>
```

The input must still be unlevelled. Slots rotate with the hull; character
positions retain upright orientation.

Add sparse overrides of `Character_Base.et` for character linking and
`EditorModeEdit.et` for Game Master placement. Reuse every inherited block ID;
create new IDs only for the boat's added linking and registry entries. Include
each separately colliding walkable part in character linking. Use distinct
resource paths for boat-specific registry configs, since identical paths in
later add-ons override earlier resources. Validate the owning project in
Workbench before server use so new resources enter its catalog.

## Native AI boarding

On each usable `CompartmentDoorInfo`, author **AI Entry Position Info** on
the pier-facing side of the hull. Native **Get In** orders path to that point;
**Get In Teleport** then allows transfer to an interior seat. Keep **Entry
Position Info** and **Exit Position Info** on the deck for player use. Attached
seats need the AI point expressed in their own entity's coordinates, including
the slot's rotation. Montique's bunk and searchlights provide examples.

The dock must connect to the infantry navmesh and reach the AI entry point.
A local rebuild can include pier collision; it cannot bridge open water.
Keep the vehicle at the physical world root so native AI recognizes the same
vehicle before and after entry. Use logical editor groups for organization.
Use the boarding waypoint's driver, gunner and cargo allowances to select roles.

## Visual parts, water eraser and lights

A cockpit below the waterline needs an inward-facing water-erasing mesh carried
in a separate part slot. Configure `water_erase`, then build it from the hull skin:

```powershell
blender --background --python tools/build_water_erase.py -- <boat-config> <model.fbx> --export --port 5775
```

Inspect its fit at the highest expected water level. An eraser outside the hull
cuts visible holes in the surrounding sea.

Separate moving or independently glowing parts from the hull visual. Configure
`helm.motor` and `part_models`, and remove those parts from the main visual:

```powershell
blender --background --python tools/build_motor_model.py -- <boat-config> <model.fbx> --export --port 5775
blender --background --python tools/build_part_model.py -- <boat-config> <model.fbx> <name> --export --port 5775
```

Place an outboard as a direct child slot at its propeller; the helm does not
search nested parts. A steering motor needs a pivot bone in the collision model
and a matching steering clip. A configured propeller is exported into its own
bone frame and excluded from both hull and motor visuals.

Use the inherited light manager for navigation lights and emissive surfaces.
Place light contexts at their switches and check selection from the seated view.
Keep shared emissive material colour white so each part retains its texture
colours; use per-surface tint for individual changes. Dashboard emissive parts
need a Dashboard light slot even when that slot emits negligible light.

## Paint

`CBM_PaintComponent` paints the boat in its **Paint Color**, or in the vehicle
colour MotorPool assigns while one is set. A paint material reads it through
Refs, `"Color_N" "CBM_PaintComponent.m_vPaintColor"`, and Refs read only the
entity that draws the mesh. The painted faces therefore belong in the boat's own
collision model, not in a slotted visual part, and inside its bounds anchors.
A colourway is a prefab that sets only **Paint Color**. Montique and the
'79 Catalina are examples; the Catalina's worn paint also fades toward **Chalk
Color** by **Fade** through `m_vFadedColor`.

## Fuel and RPM needles

Add `CBM_GaugeNeedleComponent` to a needle part slotted onto the boat. Model the
needle at its spindle, pointing along local +Z, with local +Y normal to the dial.
The slot supplies the placement and face tilt. Select **Reading** (fuel or RPM),
set the minimum/maximum angles to match the face, and set **Maximum RPM** to the
printed tachometer scale. Fuel uses the fraction of total tank capacity remaining.
For uneven printed tick spacing, **Scale Angles** supplies the angle at each
equally spaced reading, including both endpoints; leave it empty for a linear sweep.
**Settling Seconds** controls damping; the needle follows the marked sweep without
crossing the gap between the endpoints. RPM returns to zero with the engine off.
Each client reads the boat's existing fuel and simulation state. Montique's
`Montique_FuelNeedle.et` and `Montique_RpmNeedle.et` are configured examples.

## Depth sounder

Core supplies `CBM_DepthSounderComponent` and the configured component preset
`Prefabs/Components/Helm/CBM_DepthSounder.et`. Copy its component onto the boat
root in Workbench; it needs the boat's simulation, replication and slot manager.
The preset is a component donor, not an instrument to attach as a child.
It includes the twelve materials in digit 0–9, dash, blank order.

Add three slots named `DepthDigit0`, `DepthDigit1` and `DepthDigit2`, each using
Core's `Prefabs/Components/Helm/CBM_DepthDigit.et`. Position and rotate them on
the screen from left to right, with a fixed decimal point between the second
and third digits and a metre label. The digit quad is 32 mm wide and 50 mm tall;
the boat owns its housing, decimal point and units. The slot prefix and materials
can be changed on the component in Workbench.

Place the transducer below the operating waterline using **Sensor** on the
component. Defaults are a 99.9 m range, 0.25 s sample interval, 0.75 s smoothing
and power while the engine runs. The server traces downward, ignoring vehicles
and characters, and replicates waterline-to-bottom depth. Invalid or out-of-range
returns show dashes; engine off blanks the digits. This measures water depth,
not clearance beneath the keel. Montique is the configured example.

Shared source FBX, materials and compiled textures live in Core's
`Assets/Vehicles/Boats/Common/DepthSounder/`. Core's
`tools/generate_depth_digits.py` regenerates the ten glyph TIFFs and dash TIFF;
reimport them in Workbench to rebuild their textures. Montique's model export
does not rebuild these shared assets.

## Anchors

Place a Core `Prefabs/Components/Mooring/CBM_BoatAnchor*.et` preset as a child or
slot. Give each assembly a unique boat-local Anchor Id and label. Position
DeploymentPoint at the outlet and Controls at the interaction location. Configure
hull reference height and operation settings in Workbench.

Physics Moorings owns [anchor authoring and seated controls](../../PhysicsMoorings/docs/anchors.md),
[force calibration](../../PhysicsMoorings/docs/anchor-calibration.md) and fitting
maintenance. Core supplies boat presets and [anchor audio](sound.md#anchor-operation-sounds).
Use Core's action configs on the boat's manager when seated controls are needed;
bind each individual action to the matching Anchor Id and authored context.
Whole-boat actions require no Anchor Id.

Adjust model placement on DeploymentPoint's Anchor Presentation component.
Inspect stowed clearance, cable joins, lowering, retrieval and water entry on the
actual hull. Visual depth does not change physical holding or breaking behavior.
Use [anchor checks](checks.md#cbm-anchor-model---shared-anchor-models-and-water-entry)
for hosted acceptance and the boat record for hull-specific decisions.

## Reference data, buoyancy and trials

Record sourced vessel particulars in the boat config. Generate candidate bands
without replacing published measurements:

```powershell
python tools/estimate_real_ship.py <Boat> --out <draft.json>
```

Copy appropriate estimates into `real_ship`; the tool flags formulas outside
their applicable hull range. Follow [trials and tuning](trials.md) for the initial
solve, propulsion calibration and wave comparisons.

Tune native reserve before adding scripted assistance. Use the config's
`native_buoyancy` recipe to screen lift at finite depth and recovery while moving;
see [native tuning](trials.md#solve-the-initial-tune). A boat without such a recipe
keeps its existing assisted workflow until one is authored.

### Native buoyancy in Workbench

Open the boat in World Editor's Prefab Edit mode and select the hull. Edit lift,
depth offset, sampling geometry, force application and drag on its native buoyancy
component, and centre of mass on its rigid-body component. Save normally.

For a native-only trial, uncheck **Enabled** on `CBM_ReserveBuoyancyComponent`.
This retains its settings for an explicit assisted comparison. Confirm the
effective state in the next trial's readbacks.

### Optional assistance and probes

If native trials establish a need for assistance, fit reserve stations to the
full hull, including the stern:

```powershell
python tools/fit_reserve_stations.py <Boat> <colliders.json> --waterline <y>
```

Use the boat's measured in-engine waterline. `--spacing`, `--aft`, `--from` and
`--to` control coverage. Give added stations their own IDs, then tune reserve
response in waves. Enable assistance deliberately in Workbench. See
[boat runtime](boat-runtime.md) for water-motion and waterplane configuration.

In the boat's addon or its TestContent project, create a Trials prefab inheriting the production boat. Add a probe with measured
waterplane corners, hull-end and forward-keel points, keel/deck heights and the
same deck-edge lever used for the reference heel band. On a ship with a launch
dock, measure the aft flight deck separately from the stern-gate sill. `measure_hull.py` with
`--com-y` and `--at` supplies the geometry. Keep its sea and driving trial worlds in one project.
Keep comparison candidates in trial worlds. Add a [movement layout](checks.md#the-movement-test-layout)
for boats that carry people, and run the relevant [checks](checks.md).

## Water effects

Measure bow/stern sources and beam at the boat's actual waterline. Use
`measure_hull.py --waterline`, `--bow-aft`, `--spray-cone` and `--spray-out` to
place emitters outside the hull. Patch the inherited component and give added
points their own IDs. Inspect sources during turns and in waves through the
[foam](foam-validation.md) and [hull effects](hull-effects-validation.md) procedures.

The calm solve prints phantom-wheel patches for effects contact. Reuse inherited
simulation/axle IDs and wheel names. Place outboard and pod anchors at their
propellers' hubs, where the thrust pushes and where it and the propeller's effects
test the water. A separate propeller part shows the hub turning with the motor. Set
propeller diameter in Workbench and use [propeller checks](propeller_spin.md) for
verification.
