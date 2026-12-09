# Vehicle automation

`MP_VehicleAI` supplies native noncombat driving for a vehicle, AI driver and
dedicated `SCR_AIGroup`. Mil Slop races and
[vehicle navigation](../vehicle-navigation/README.md) use it. Call on
authority after seating crew and assigning their group. Consumers own actors,
waypoints, routes and recovery; native AI owns ground pathfinding and speed.

- `PrepareDriver(vehicle, driver, group, reason)` validates and registers the
  vehicle, retains the group, keeps the driver simulated, holds fire and
  disables the incoming-vehicle side-step that stalls racing drivers. When a
  vehicle move fails, such as a stuck jeep in a crowded start, the crew stays
  seated and the group sends the move again a second later; native AI would get
  out and walk. A navigating vehicle short of the water takes over the move
  instead. At `-logLevel debug`, `MOTORPOOL_AI event=move_retry` reports retries
  at most every 10 seconds.
- `CreateWaypoint(world, position, completionRadius)` creates a terrain-projected
  forced-move waypoint. Radius defaults to 15 metres; the caller owns the entity.
- `PauseDriver(driver, group)` suspends both without braking or clearing orders.
- `FollowWaypoints(driver, group, waypoints, firstWaypoint)` appends the route
  from a zero-based index (default zero), then activates driver and group.
  It does not prepare or seat crew and never activates a player as AI.
- `ClearWaypoints(group)` pauses the group and removes orders without deleting
  waypoint entities. Call before replacing a route or removing its last driver.
- `ResumeVehicle(vehicle)` releases the persistent handbrake and starts the
  engine, including after player-disconnect parking.

Multiple groups can share an array of `AIWaypoint`. Keep those entities alive
until every group has detached. The navigator owns its own waypoints.

Every world that loads MotorPool, Game Master and Conflict sessions included,
keeps its road network as loaded: rebuilds after placement, deletion or
destruction update only the navmeshes. In 1.9, a road network rebuild that
lands between an AI car's route request and its first use of that route can
crash the server.

## Pilot lifecycle

Add `MP_VehiclePilotComponent` to a vehicle with a native pilot compartment.
Workbench settings under **MotorPool / Automation** are **Start On Spawn**,
**Pilot Prefab**, **Boarding Timeout**, **Progress Timeout** and **Minimum
Progress**. Everon's Cessna disables automatic crew creation and stall checks.

Call `Start(driver, group)` to borrow crew, or `Start()` to create the configured
pilot/group in an empty seat. It never replaces an occupant. Subscribe to
`GetOnReady()` first: already seated crew can become ready inside Start.
Start returns whether boarding succeeded or is pending; boarding retries every
quarter second. A dead/unconscious pilot, destroyed vehicle, lost group,
unexpected exit or human takeover stops the lifecycle.

Ready events receive the component; `GetOnStopped()` receives component and
reason. Consumers can instead poll `IsReady()`, `IsStopped()` and
`GetStopReason()`. Subclasses override `OnPilotReady`, `UpdateAutomation` and
`OnPilotStopped`. Stopping pauses native AI; consumers release their guidance.

For stall detection, call `ReportProgress(distance)` with increasing distance.
`ResetProgress(distance, delaySeconds)` resets the baseline with an optional
departure delay. Zero **Progress Timeout** disables detection.
Call `SetSeatRequired(false)` before planned disembarkation; health and human
takeover checks continue. `Stop(reason)` retains actors for consumer recovery.

After stopping, `ReleaseCrew()` deletes only internally created crew.
**Allow Player Takeover** lets a vehicle interaction call
`CanHandOverToPlayer()` and `HandOverToPlayer()` on authority. Only ready,
internally spawned AI crew can be replaced. This stops automation with
`human_takeover` and releases that crew. The interaction owns access checks,
seating the player and retaining any desired controls.
Component deletion stops callbacks and releases that crew. Player-controlled
crew are preserved and detached from the old group. `MP_VehicleCrew` exposes
the same life, seat, player-occupancy and owned-crew cleanup helpers.

`MP_VehicleActivity.AllowSleep(vehicle)` resets native driving controls so idle
vehicles can sleep without changing engine, brake or cleanup policy. Dead-driver
handling uses it, including on peers receiving an already-dead driver. Completed
aircraft landings release the scripted pilot, apply the parking brake, clear flight inputs and stop the engine
before calling `MP_VehicleActivity.Sleep(vehicle)`, which also requests physics
sleep on the owning peer. Call `Sleep` only after settling; contact with an active
physics body can wake it even when the supporting surface appears stationary.
PFC's idle-sleep crew count includes living and unconscious
seat occupants and excludes corpses, with its existing motion and throttle checks.

Known limitation: a parked Cessna on the live Adelaide wakes during native physics,
even with both engines off and deck locks disabled; it stays asleep on static deck
geometry. The native hull wake source and the cost of remaining awake are unresolved.

Use `MP_VehicleNavigationPilotComponent` to connect this lifecycle to an
authored course; see [navigation setup](../vehicle-navigation/README.md).
The BTR test adds replacement policy, and the Cessna race borrows pad crew
while retaining checkpoint retries and deck exit.
