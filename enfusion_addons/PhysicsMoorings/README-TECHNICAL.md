# Physics Moorings

Cable restraints for dynamic bodies. The server owns endpoints, forces and
breaks; rendering peers draw local cables. Operated boat anchors and fixed pier
moorings can predict their cable forces on the client that owns the boat.

## Add it to another project

Add `PhysicsMoorings.gproj` (GUID `DFEBE2D19F584025`) to the consumer's
dependencies. It requires Arma Reforger and
[PhysicsRope](https://reforger.armaplatform.com/workshop/69156B5B321244C9-PhysicsRope).
Make all three projects available through the add-on search directories.

Physics Moorings owns the `PM_` restraint, cable, socket and fitting code.
Consumers supply physics, buoyancy, movement replication and boat presets.
It has no dependency on Baiae Bridge, Catalina Boat Mixer or Localized Low Gravity.

## Author a moored body

- Place `PM_MooringAnchor.et` on each boat cleat, dock or pier for **Tie off /
  Untie** controls at either end. Free points find nearby mates without entity
  names. **Start Tied** and **Spawn Pair** author initial connections;
  a pair label is required between moving bodies.
  **Snap In Workbench** assists placement. See [mooring points](docs/cables.md#operated-mooring-points).
  Use `PM_MooringAnchor_Cleat.et`, `PM_MooringAnchor_PadEye.et` or
  `PM_MooringAnchor_VineGrip.et` for a visible placeable fitting; the base leaves existing boat cleat geometry visible.
  The generic point accepts its mate's cable appearance; use
  `PM_MooringAnchor_BrownRope.et` or `PM_MooringAnchor_BlackCable.et` to supply it.
  The Cleat and PadEye variants include a static tie-off; **Visuals > Tie Off Wrap**
  fits the same cable appearance to hardware built into boat models.
- Add `PM_BoatAnchor.et` as a boat child or slot prefab for Lower/Weigh controls.
  Place DeploymentPoint at the cable exit and Controls at the interaction point.
  See [boat anchoring](docs/anchors.md) and [calibration](docs/anchor-calibration.md).
- Add `PM_MooringComponent` to a dynamic root and direct point children for
  permanent cables or fasteners. Auto Terrain traces once, Manual binds a named
  marker, and Fastener traces a fixing. Clients keep their copy of the body
  collision-only, so it draws the replicated pose. See [cable authoring](docs/cables.md).

Configure settings in Workbench. Preserve inherited nested block IDs when
overriding prefabs. [Asset sources](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/PhysicsMoorings/tools/source-assets/README.md)
contains the Blender masters; [NOTICE](NOTICE.md) records attribution and permissions.
Boat-mounted fittings must first be selected in the hierarchy before they can be
selected in the scene. Their placement and settings remain editable on the placed boat.

## Validation and limits

The solver is an elastic, tension-only restraint. It does not simulate chain
links, cable collision or seabed contact along the cable. Cable visuals can
pass through terrain. Operated Auto Terrain anchors use a horizontal rode and
virtual seabed grip; dragging retains its initial depth. Models and winch audio
are local presentation. See the [force rules](docs/anchors.md#surface-slack-and-the-planar-rode).

`Worlds/Testing/PM_MooringTest` contains a buoyant container with four automatic
cables. Operated anchors need a consuming boat fixture. Use the
[validation checklist](docs/validation.md), including server and connected-owner
pilots for occupied boats. Ship the declared dependencies.

## Release gate

Open the project or test world with the launchers under
[Mil Slop's Physics Moorings tools](https://github.com/ShelbyJenkins/mil-slop/tree/main/EnfusionMods/PhysicsMoorings/tools).

`Run-MultiplayerValidation.cmd` runs the Physics Moorings integration suite.
Its success marker is `PM result=PASS`. See the
[validation checklist](docs/validation.md) for release and regression checks.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Physics Moorings |
| Summary | Elastic mooring cables, tie-off points and operated boat anchors for boats, floating docks and other physics bodies. Lines stretch and break under load, fittings can be shot away, and a wrench dismantles, repairs and resets them. For scenario makers and modders; requires PhysicsRope. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | mooring rope cable anchor boats docks physics scenario |
| Visibility | Public |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](license.txt)) |
| Change notes | Initial release with cable restraints, operated boat anchors and repairable mooring fittings. |

Follow the shared [publishing procedure](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/publishing.md).
