# Arena Lifecycle Test

A standalone live-engine experiment for rebuilding an arena and disposing of
its contents. It compares the editor's logical hierarchy with physical
parenting, then checks whether a retained ownership registry can clean up
objects after deaths, group changes, inventory drops, and vehicle use.

This is a diagnostic concept with only the vanilla game as a dependency. It is
not integrated with Mil Slop's match flow. Follow the shared
[setup](../../../../../docs/development/setup.md) and
[validation rules](../../../../../docs/development/validation.md); this module's
[validation procedure](docs/validation.md) describes the live review.

## Run the experiment

Open `ArenaLifecycleTest.gproj` in Workbench and load
`Worlds/ALT_Lifecycle.ent`. Let the resource scan finish, then close Workbench
normally before launching the standalone processes. Repeat this preparation
after adding or changing resource metadata: a resource that resolves inside
Workbench can still be absent from the index used by a new game process.

With Steam running, launch from the repository root:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\milslop\enfusion_addons\MilSlopCore\Tests\ArenaLifecycleTest\tools\Run-ALT_Lifecycle.ps1 -ShowClient
```

The runner starts one dedicated server and two clients. The second client joins
after the first arena has been built. The game may show a window for each
client. Workbench play mode is not part of this configuration. Use `-Clients 1`
for a single-client inspection; that omits the join-in-progress check.

The runner requires the installed game and dedicated-server diagnostic
executables. Override their installation folders with `-GameDirectory` and
`-ServerDirectory` when needed. Run it in the normal desktop session so that
the clients can reach Steam. UDP port 2001 must be free; the runner refuses to
take it from an existing server. The local session disables backend access.

Logs go into a new temporary directory printed at launch, or a new directory
supplied through `-SessionDirectory`. The runner stops only its own processes
when it completes, times out, or fails. It also reads the server and both client
logs for missing objects, cleanup records, and runtime errors. A successful
telemetry result still requires the live observations in the validation page.

To read an existing session again:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\milslop\enfusion_addons\MilSlopCore\Tests\ArenaLifecycleTest\tools\Read-ALT_Result.ps1 -SessionDirectory "C:\path\to\session"
```

## What the experiment distinguishes

A logical layer expresses membership without attaching characters or vehicles
to a physical transform parent. The test prefabs author their hierarchy flags
for both server and clients. Changing those flags only on the server is not a
substitute for shared prefab configuration.

A dynamic rigid body also needs native networked physics movement. The test
barrel adds that component explicitly; enabling physics on a static scenery
prefab alone does not provide ongoing movement updates to connected clients.

The native group interaction policy does not accept a generic layer parent.
The test group uses a small interaction extension that permits that parent and
retains the native group and vehicle interactions. Native group membership can
still detach a character from the logical tree during gameplay.

The ownership registry retains spawned objects and their captured inventory
independently of subsequent parenting. The first cycle measures logical-root
deletion before disposing the registry. Later cycles combine both operations.
Repeated disposal and adoption after closure exercise the teardown boundary.

The probe is armed only by `-altLifecycleTest` outside editor mode. Movement
comes from native character-controller input applied to two test actors. It
does not establish AI navigation or combat behavior. Vehicle entry uses
teleport placement into the seat; exit uses the native animation.

The registry captures known spawn results, descendants, and inventory. It is
not a general detector for new debris, projectiles, or other objects created
later by the engine. Production integration needs ownership at each relevant
creation boundary, a policy for equipment transferred to persistent players,
and cancellation of outstanding producers before teardown.
