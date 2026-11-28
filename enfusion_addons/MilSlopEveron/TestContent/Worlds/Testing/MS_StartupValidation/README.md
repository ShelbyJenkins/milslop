# Mil Slop startup validation

The release gate checks three worlds at dedicated-server startup and with
**Validate Server Startup**. `MS_RaceVehicles` must accept both the S105 and
sports coupe on an elevated fixed start, a polygon respawn with a 1 ms live
search budget, and a checkpoint that uses that polygon's slot for late joins.
`MS_RaceVehiclesBlocked` must reject a roadblock at the fixed pad's ground
position and a solid obstruction covering the respawn polygon.

`MS_StartupValidation` inherits the control course and adds these errors.
The gate compares individual diagnostics and verifies that the server exits.

| Entry or object | Broken setting |
| --- | --- |
| `StartupValidationArena` | Authored props with no Arena Content component |
| `InactiveArenaWithDisabledContent` | Authored props with Arena Content disabled on an unused arena |
| `sv-al-leap-day` | Fixed date February 29 in a non-leap world year |
| `UnreplicatedPlacement` | Arena content prefab without an RplComponent |
| `sv-al-unknown-team` | Team prefab whose faction the configurator does not enable |
| `sv-al-replacement-overflow` | More replacement bots than the team's seats |
| `sv-al-boarding` | Boarding marker has no arena vehicle. The server also checks its position against the active boundary. |
| `sv-survivor-contenders` | Survivor teams ending at as many contenders as teams |
| `sv-race-pool-ok` | Roadblock at the checkpoint where a late joiner uses the preceding polygon's slot |
| `sv-race` | Missing aircraft route, S105 without flight controls, non-vehicle second choice and the only pad beneath the finish |
| `sv-race-vehicles` | Undersized start slot, countdown-only access and autonomous stock. The coupe and jeep cannot use the amphibious checkpoint. The jeep lacks Direct navigation. The coupe and Duckmobile lack a helm for the boat sequence. |
