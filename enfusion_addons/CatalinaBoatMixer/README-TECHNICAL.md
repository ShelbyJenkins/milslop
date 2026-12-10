# Catalina Boat Mixer development

Inherit `Prefabs/Vehicles/Boats/CBM_Boat_Base.et` for a new hull. Configure buoyancy, flooding and effects on the boat prefab. Add an inboard, outboard or pod from `Prefabs/Vehicles/Boats/Core/` and tune it in Workbench.

Use `Prefabs/Components/Mooring/` for anchors, `Prefabs/Components/Helm/` for the depth sounder, and `Prefabs/Components/Sequence/` for timed ship movement. `Worlds/Shared/CBM_TestOcean/CBM_TestOcean.ent` supplies a shared test ocean.

## Projects

Each project has its own `.gproj` and launchers:

- **Core** contains shared boat handling, flight-deck
  carry, flooding, effects, anchor presets, the reusable
  [depth sounder](docs/authoring.md#depth-sounder) and trial components. Its
  shared ocean and sea trials use [Nobody's Sea](../NobodysSea/README-TECHNICAL.md).
  Anchors use [Physics Moorings](../PhysicsMoorings/README.md).
- [Montique](../Montique/README.md) contains the fishing boat and the **Try Montique** scenario. Its [model sources and export tools](../Montique/docs/model-authoring.md) live with Montique.
- [Adelaide](../Adelaide/README-TECHNICAL.md) contains the landing ship, its playable worlds and [check launchers](../Adelaide/tools). It depends on Core and its Workshop source mod.
- Catalina79 owns its boat content under `ArmaAssets/Catalina79` in the
  private repository and depends on Core.
- Each boat owns its free-drive, flooding, effects and tuning worlds. Adelaide
  also includes a playable **Demo Deck** with base-game vehicles and helicopters.
- [Development](Trials/README.md)
  owns shared regression checks, the Montique helm and sequence worlds,
  Adelaide's recorded deck and sinking worlds, and global instrumentation.

Boat configs name their fixtures and live in [`tools/boats`](tools/boats) and
`ArmaAssets/tools/boats` in the private repository. The
[trial launchers](Trials/tools) load the boats their worlds place.
The Linux headless runner uses the shared tools in the private repository.

Core requires VoroDeploy for ship spawning. Standalone demos and Mil Slop share its
placement service and CBM's deck handover; see [spawn authoring](docs/boat-runtime.md#crew-and-deck-behavior).

## Development

- [Trials and tuning](docs/trials.md): solve, survey, run, compare and apply a tune.
- [Handling issues](docs/handling-outstanding-issues.md): unresolved behavior and required checks.
- [Adding a boat](docs/authoring.md): model import, collision, configuration and initial setup.
- [Boat runtime](docs/boat-runtime.md): component behavior, handling settings, helm scripting
  and integration with seats, characters and effects.
- [Flight deck](docs/flight-deck.md): how deck carry works and why, what has been tried,
  open problems, and setup for any ship.
- [Deck velocity matching](docs/deck-velocity-matching.md): the separate deck-load
  measurement experiment.
- [Engine checks](docs/checks.md): exercise boat features in the engine.
- [Vehicle navigation](../MotorPool/docs/systems/vehicle-navigation/README.md):
  MotorPool owns shared route following.
  Core depends on MotorPool and adapts navigation to CBM helm and vessel physics.
- [Boat navigation authoring](../MotorPool/docs/systems/vehicle-sequence/README.md):
  one prefab beneath the ship owns its waypoint entities, position actions and timers.
- [Compartment flooding](docs/compartments.md), [sound](docs/sound.md) and
  [propeller spin](docs/propeller_spin.md): feature-specific authoring.
- [Hull effects validation](docs/hull-effects-validation.md) and
  [foam validation](docs/foam-validation.md): visual acceptance procedures.

Use the private repository's `docs/development/setup.md`, `validation.md` and
`publishing.md` for shared procedures.
Open Workbench through the owning project's `tools/Open-*.cmd` launcher.

The bundled trial components run only on their authored entities. Recording and
regression hooks load only with the development projects. The recorded deck tests
inherit the same ocean and fleet as the playable Demo Deck; timing and disturbance
settings are authored in Workbench. See [engine checks](docs/checks.md#cbm-deck-view---what-a-client-draws-of-the-deck).

## Provenance

The public add-ons use the Community Code License for original work. Asset sources and existing licence
records live with [Core](PROVENANCE.md),
[Montique](../Montique/PROVENANCE.md),
[Adelaide](../Adelaide/PROVENANCE.md) and
Catalina79 (`ArmaAssets/Catalina79/PROVENANCE.md` in the private repository).

## Release gate

Build `addon/CatalinaBoatMixer.gproj` for the Workshop. The development worlds
belong to `Trials/CatalinaBoatMixerPublicTrials.gproj`, which depends on the
shipping project and Montique; its launchers also load Adelaide.

`tools/Run-MultiplayerValidation.cmd` runs the Montique Helm Hold check with a
remote captain and a late client. The other [engine checks](docs/checks.md)
cover flooding, decks and effects.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project Name | Catalina Boat Mixer |
| Preview Image | [catalina-boat-mixer-workshop-1920x1080.jpg](docs/art/workshop/catalina-boat-mixer-workshop-1920x1080.jpg) |
| Screenshots | None |
| Contributors | None |
| Summary | The shared runtime for driveable boats, for boat makers: a helm that holds its settings, outboard and pod motors, compartment flooding and sinking, water effects, anchors, and decks that carry crew and vehicles (requires Nobody's Sea, Physics Moorings, Motor Pool and VoroDeploy). |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | boat boats ship vehicle water naval flooding anchor framework modding |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with the boat helm and propulsion, compartment flooding and sinking, flight decks, anchors, fittings and water effects. |

Follow the shared publishing procedure (`docs/development/publishing.md`).
