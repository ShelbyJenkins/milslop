# Curtain plasma and smoke

Configure the wall's particles on the arena's **Settings** child in
**RV_EnvironmentSettingsComponent**. Each graphical client creates its own
effects. The dedicated server runs the zone without particle entities.

| Editor section | Effect | Particle source |
| --- | --- | --- |
| **RGB Plasma** | Moving puffs with optional collisions, colored lights and glowing trails | `RV_TWSmokeProfile_Master.ptc` and its TastyWax palette |
| **RGB Smoke** | Stationary smoke colored by wall position | `RV_TWRGBSmoke_Master.ptc` and its TastyWax palette |
| **Regular Smoke** | Independently placed particle effects | The PTC on each enabled entry |

**Environment Enabled** gates all three. **Curtain Smoke Enabled** gates RGB
Smoke and Regular Smoke. Plasma has its own switch. `RV_DefaultSettings.et`
enables RGB Smoke and the Sky and Inner regular entries. Plasma starts off.

**General > Wall Particle Range** is the 3D distance from the local camera to
each emitter's fitted position, including its height and offsets. It applies
to RGB smoke, regular smoke, plasma and glints. Zero enables the full layout.
With a positive range the client samples its camera once a second and processes
changes in batches. An active emitter is removed beyond 110% of the range.
Returning restores the nearby emitters. RGB points keep their position in the
color sequence. Removing a plasma emitter also removes its puffs and lights.

## Authoring the rainbow smoke type

Each RGB section selects a **Master Particle Effect** and **Palette Definition**.
Edit the master PTC for particle behavior. Plasma's **Puff Motion** and
**Puff Light** settings control the moving carriers and the optional
`trail_glow` emitter. [TastyWax physics puffs](https://github.com/ShelbyJenkins/milslop/blob/bdeb86f18bb4c4a13156d3ef2858bd22c3f30a11/enfusion_addons/TastyWax/docs/PHYSICS_PUFFS.md)

The palette generator discovers the shipped masters through
`RV_CurtainSmokePaletteSource.et` and `RV_RGBSmokePaletteSource.et` in
`Prefabs/Presentation/`. Register a new master on a TastyWax emitter or
palette source. **Shape Size** controls where particles are born. It is baked
into the palette along with shape type, material, limits, curves and collision
settings. After changing a baked property, run **TastyWax > Generate Chromatic
Smoke Palettes** and track the generated PTCs and metadata. The build hook
refreshes registered palettes when a master is saved. **Size Multiplier**
scales the particles themselves. Restart Play to reload it along with birth
rate, lifetime and velocity.
[TastyWax authoring](https://github.com/ShelbyJenkins/milslop/blob/bdeb86f18bb4c4a13156d3ef2858bd22c3f30a11/enfusion_addons/TastyWax/docs/IMPLEMENTATION_GUIDE.md)

## Placement and fitting

Each effect selects the resolved inner or outer wall path. Regular entries
can also select **Moving Wall** in a path zone. **Bottom of Wall**
uses the higher of terrain and the water surface at the path, with nominal sea
level for oceans. **Top of Wall** uses the resolved solid wall top. RGB offsets
are local X along the tangent, Y up and Z inward. Regular entries have vertical
and inward offsets. On **Moving Wall**, a positive horizontal offset puts the
emitter ahead of the wall and **Bottom of Wall** samples terrain or water at
the emitter position.

Regular entries with the same wall and **Occurrence Distance** share a root.
Each child uses its own offset and activation distance check. Spacing carries
across edges. Qualifying convex corners get an additional inward-bisector
point. A populated arena override list replaces the inherited regular entries.

**Maximum Occurrences** budgets roots across the full fitted wall. Plasma gets
first claim, then RGB Smoke, then regular entries. Culling preserves this
allocation and the fitted spacing. A continuous closed hue ring uses at least
three points. **Occurrence Spawn Batch Size** limits changed smoke roots per
batch. Glints use their own batch size.

## RGB colors and geometry updates

**RGB Colors** sets saturation and brightness for both RGB effects and the
ground line. TastyWax selects one palette tier for the fitted sequence. On a
straight wall, **RGB Cycle Distance** comes from the wall line. On a closed
wall, zero fits one cycle around the perimeter. A positive distance fits a
whole number of cycles so the colors meet at the seam.

**Match Across** pairs colors by walking distance inside a closed zone, so
opposite banks of a winding zone can match. The first point establishes the
mirror line on a round zone. Gaps narrower than the walking grid's cell size
can leak across banks. A failed grid fit falls back to perimeter distance.

**Initial Only** keeps the fitted RGB layout across later geometry publications.
**Live When Geometry Changes** coalesces publications over **Update Interval**
and reconciles changed points and colors in place. Regular smoke refits on
geometry rebuilds. A translating straight wall moves its presentation with it.
The ground line has its own [placement policy](PRESENTATION.md#rgb-ground-line).

## Validation

`RV_GeometryTestSuite` checks fitting, color samples and wall-relative placement.
`RV_CurtainSmokeIntegrationValidation` checks dedicated-server suppression and
client materialization, distance removal and return, geometry changes, failure
isolation and cleanup. [Validation](validation.md)
