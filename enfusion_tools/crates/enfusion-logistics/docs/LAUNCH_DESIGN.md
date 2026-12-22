# enfusion-logistics — launch and supervision design

The runtime half of `enfusion-logistics` launches the game client, dedicated server,
and Enfusion Workbench. It turns the crate's validated `LaunchPlan` into a
spawned, supervised process and a verdict read back from that process's own
log. The planning layer owns filesystem resolution and dependency proof; the
runtime layer owns argument vocabulary, spawn, readiness, and outcome. The
launch-domain evidence base lives beside this document in
[`README.md`](README.md).

## The trust boundary with the planning layer

The planning layer's launch plan hands over canonicalized,
emittability-checked values: the executable, the working directory, the
ordered `-addonsDir` roots, the target `.gproj`, and per-GUID name,
revision, and provenance. Their spelling, graph, and provenance are
trusted and are not re-derived here. Immediately before spawn, the
launcher does re-read filesystem metadata for every plan path: the
machine may have changed since preparation, and missing, wrong-kind, and
unreadable paths are different preflight findings.

This crate's own lexical validation exists for the other direction:
operator-supplied input that is not part of the plan — explicit mission
references, script targets, every
raw string a command line can carry. Those parse once at the API
boundary into the typed parameter vocabulary, and the launch
configurations are built only from parsed values. The path types are
deliberately lexical: they validate spelling, not existence, so a launch
can be composed for a platform other than the one composing it.
Existence checks happen in preflight, which is a statement about this
machine rather than about the configuration.

The module dependency points one way: execution consumes `LaunchPlan`, while
planning imports no runtime type. Consumers that only need planning and
execution can disable the existing `workshop` feature and avoid the HTTP
stack; the internal boundary is independent of that build choice.

## Invalid launch states are unrepresentable, not validated away

The launch-configuration surface is built so a contradiction cannot be
spelled; validation happens once, where a parameter parses, and never
again downstream.

- **Modes are an enum.** The game executable's three modes — standalone
  client, listen server, join — are `GameMode`'s variants, so `-world`,
  `-server`, and `-client` cannot appear together, and the options only
  a host has (binding, replication, player limits) or only a joiner has
  (identity, connection validation) live inside their variants. Putting
  a binding on a join is a type error, not a runtime refusal.
- **Plan-owned values have no option fields.** No option group carries
  an executable, `-addonsDir`, `-addons`, `-gproj`, or `-profile` —
  those are the plan's, and fields that could contradict the plan do
  not exist. The old copied configurations that carried them were
  deleted for exactly this.
- **The profile travels on the plan.** The planning layer resolves the
  add-on space `<profile>/addons` implies, records the profile on the
  plan, and sessions read the `-profile` decision back off it — so
  "resolved against one profile, launched into another" cannot be
  written. Roles that demand an explicit profile (the dedicated server,
  the headless jobs) refuse an engine-default plan at construction.
  Interactive roles create the selected profile before canonical
  occupancy checks, because the planning layer's known-folder answer is
  intentionally prospective on a machine where the product has never run.
- **Dedicated hosting follows the plan.** A checkout uses `-server`,
  `-addons` and `-addr`. Only the bind address and port can be customized
  there. Published content uses `-config` with pinned revisions. The
  generated configuration lives under the explicit profile and contains
  any join and admin passwords in plaintext. The launcher's JSON report
  has a null `config` for checkout runs.
- **Interactive and headless Workbench launches are different types.**
  A session settles on a log line and may hold a window; a job settles
  on an exit code and is headless by construction. The old combined
  configuration that could carry a project, a module job, and packaging
  flags at once was retired.
- **A module open declares what its load is.** The interactive
  `-wbModule … -run` block's `-load` is typed as world-or-file because
  the two have different provable readiness: a world leaves the World
  Editor's own `Entities load` line — in the session's `error.log` or
  `console.log`, varying run to run (live 2026-08-16), so the rung
  scans both — and the session climbs onto it as an extra rung after
  startup; any other file leaves no captured marker and settles on
  startup alone. The session cannot guess this
  from a path, so the caller states it in the type. The block is
  serialized after every general argument — the engine hands everything
  behind the selector to that module.
- **A session's settings source is one value.** Engine registry, a
  caller's `-forcesettings` file, or the managed endpoint file this
  crate generates — one field holds the choice, so two `-forcesettings`
  on one argv cannot be spelled. The endpoint pair itself is
  constructed, never assembled: `WorkbenchEndpoints::new` refuses two
  features resolving to one port, so everything downstream trusts the
  pair.
- **Finite jobs replace mutually exclusive selections.** Publish's
  pack-first and pre-packed-directory inputs replace one another, as do
  direct and file-backed change notes; localization build accepts a
  dedicated `.st` type rather than any lexical load path. The last
  library builder call is the deliberate selection, while the CLI
  rejects contradictory flags.
- **Unspellable flags stay unspelled.** Vocabulary whose argv spelling
  was never recorded (the join `reconnect` behaviour, the dedicated
  add-on integrity switches) was dropped rather than guessed; each
  returns with evidence or not at all.

Every option group serializes itself (`push_args`), with the flag
spelling beside the typed field that carries its value, and each group's
default serializes to nothing — the proven per-role baselines live in
the role options' `Default` impls and are pinned by tests.

## Launch qualification is policy, not resolution

The planning layer proves a role's binary is installed; it deliberately
does not promise the binary may be launched and reported on. This crate
holds that policy, per platform: on Windows exactly one image per role is
launch-qualified — the diag executables named in the process module —
and on Linux the dedicated server's release and diag builds both are,
because only those have live launch, log-layout, and termination evidence
behind them. A plan whose executable resolves to a non-qualified sibling
is refused before anything spawns. Widening the qualified set requires a
live pass for the new image, not an edit to a constant.

## Readiness is read from the run's own evidence

Each poll uses the same `console.log` contents for attribution and
readiness. The first matching signature classifies each line. A fatal
signal takes precedence over success. See [dedicated hosting](LAUNCH_ARGS.md#91-dedicated-hosting-live).

Every launch carries a unique, canonical UUID launch-id marker in its
argv. The engine echoes argv into its log, which is what re-attaches a
log to the process that wrote it without trusting directory timestamps.
Attribution parses the `CLI Params:` record and compares the marker
exactly; a coincidental token substring elsewhere in a log is not
evidence, and a valueless or repeated live-process marker is not resolved
by selecting one claim. The echo normalizes `-flag=value` to `-flag
value`, so anything reading markers back accepts either separator.

The read-back side is implemented in two deliberately separate grammars.
Argv read out of a live process's PEB is a real Windows command line and
gets the `CommandLineToArgvW` rules; the engine's `CLI Params:` echo is
the engine's own normalized re-print and gets a plain quote-toggling
tokenizer. Unifying them would apply backslash-escape rules to text that
never had them. Both feed the same marker vocabulary, and the session
sweep parses every echoed invocation under a profile with each ambiguity
(a repeated `-profile`, an unterminated quote) preserved as a finding
rather than resolved by a guess.

Command lines can contain `-adminPassword` and `-wbBackendLogin`
credentials. Raw argv and raw echo access therefore require explicit
accessor calls. Derived debug output, CLI inspection JSON, and the normal
argument views redact password positions while retaining the rest of the
evidence; credential parse errors retain only a redaction marker, never
the rejected secret.

Three read-only surfaces exist so an external consumer (the CLI, and
the MCP host through it) never re-implements what a log means. A session's
artifact inventory is the same enumeration preservation copies from —
extracted, not duplicated — with each file's provenance kept explicit,
because a `crash.log` beside the profile is shared by every session
under it and must not read as this launch's evidence. Enumeration is
all-or-error: an unreadable root or directory entry is not an empty or
partial history. `session_findings`
triages a session's `console.log` and sibling `error.log` together; the
live 2026-08-16 world-editor runs proved a signal's file varies run to
run, and that lesson is encoded exactly once — the world-open rung
consumes the same scan. And `read_window` is the bounded way arbitrary
raw log content leaves the crate: a one-based line window whose cursor
holds its place at end-of-file, so polling it is a bounded tail of a
growing log and no consumer ever needs an unbounded read. Line numbers
match `LogFinding` anchors, so a finding drills straight into context.

## Host reads and the stop policy

The host-read surface — the process table, other processes' argv, the
TCP listener table — lives behind `windows-sys` as a `cfg(windows)`
target dependency, with every read failing loudly (`Unsupported` off
Windows, an error for a partial table) because an unreadable table is
not an empty machine. Argv evidence is attribution, never authority:
it labels a run and finds its log; control is decided solely by holding
a handle taken at spawn. A pid-keyed read pins the process first and
re-verifies its image through the pinned handle, so a recycled pid
yields "cannot say" instead of the new occupant's command line.

A settle asks before it kills: the windowed roles post `WM_CLOSE`, wait
a bounded grace for a self-exit, and only then terminate. The evidence
runs both ways — §8.2 measured the client ignoring the request from its
menu, the 2026-08-16 live pass watched the same state close gracefully
in about a second — so the outcome reports what actually happened, and
an exit with no delivered request is never credited as graceful. The
Windows dedicated server is spawned windowless by this crate's own flags,
so its settle is termination by construction. Off Windows the close
request is SIGTERM: the Linux server saves and exits on it, so its settle
is SIGTERM, a ninety-second grace, then SIGKILL, and the outcome says
which of the two ended it. Every failure-path cleanup terminates
outright: a condemned run earns no politeness.
Handle inspection, termination, and reaping are fallible API results;
none is translated into "still running" or "force killed." When
readiness fails, any cleanup failure is retained beside the original
finding because it may leave a live process behind.

Port diagnosis is a library surface for endpoint allocation, dispatch
attribution, and recovery. `diagnose_port` distinguishes a live holder from a
dead owner whose crash reporter inherited the socket. It reads the TCP
listener table rather than attempting a bind: a specific-address bind can
coexist with a wildcard one, so a bind probe can report free exactly the port a
crash reporter has blocked for good. A consumer configuring a Workbench
endpoint may refuse a diagnosed collision before spawn, but that preflight is
not startup readiness.

Dedicated UDP bindings are different: no inherited crash-reporter socket needs
attribution, so preflight reserves the exact configured address and port (or
asks the OS for a port there) until the spawn handoff. The server cannot adopt
that socket, leaving an unavoidable close-to-spawn race; holding it through
every earlier fallible step keeps that race minimal.

Workbench endpoint attribution is relevant immediately around a remote
dispatch. The loopback listener, retained PID, Workbench image, and launch
marker must still agree so the call cannot reach a different process that
acquired the port. That proof does not answer whether the retained child is
running in general; its handle does.

Profile occupancy *is* a preflight: before any spawn, the live engine
processes' own `-profile` claims are read and a launch into a held
profile refuses, naming the holder. "Cannot say" — an unreadable argv,
an ambiguous claim, or a relative path whose other-process working
directory is unknown — also refuses, because it is not permission; two
runs sharing a profile corrupt the very evidence a verdict is read
from.

Crash-artifact preservation is a call the caller makes, never a session
side effect: this crate deletes no profiles, so the caller about to
delete one is the one who must preserve first. The destination session
directory must be new; preservation refuses to merge into or overwrite
an earlier evidence set, and it never follows a file symlink presented
as an artifact.

Since 2026-08-16 this surface is the workspace's single owner of host
truth: `enfusion-workbench-client` deleted its twins — a second
process scanner, listener reader, port classifier, and signature
table — and consumes these modules, so two crates can no longer
disagree about what is running on the machine. Two pieces moved here
with that cut rather than dying with it. `process_creation_time` is
the opaque creation-time identity a spawner captures while its handle
still pins the pid. The crash-reporter sweep
(`sweep_crash_reporters`) ends every reporter a dead parent left
holding an inherited socket: one pinned handle per reporter, the exit
state read **before** any identity conclusion — an exited process
keeps its kernel object and creation time while a handle is open and
its image is no longer queryable, the ordering mistake that cost the
first implementation a misreported dead reporter — and a
creation-time guard that refuses a reporter older than the parent it
is attributed to, because the kernel never revalidates parent links.

## Workbench startup and endpoint callability

Workbench process startup follows the same model as the game and dedicated
roles. The session waits for the role-specific log milestone, optionally waits
for the requested world-load milestone, then queries the retained child handle
and refuses startup if it has exited. A successful held launch returns
`RunningRun`; subsequent running/exited state comes from that handle rather
than a global process-table reconstruction.

That proof intentionally stops before endpoint callability. TCP acceptance,
the native `IsWorkbenchRunning` response, script compilation, loaded-project
state, and helper activation answer whether this particular Workbench can
serve an operation. They belong to `enfusion-workbench-client` after the
caller has retained the process.

Endpoint configuration remains typed and per instance: each feature is
`Disabled | Enabled | EnabledOnPort`, and the pair ships in a generated
`-forcesettings` file rather than machine-global registry mutation. Every
feature is written explicitly, `AutoRebuildScripts=0` rides along, and stale
generated files are swept because a leftover can never be the active
configuration. Explicit ports are chosen by the consumer coordinating
instances; logistics owns their engine argv and filesystem representation.

The engine's settings rewrite and listener table are host evidence about what
configuration took effect. A Workbench client may compose that evidence with a
protocol response when proving callability, but neither becomes general
process liveness. Exact endpoint attribution is refreshed immediately around
each remote dispatch so a recycled port cannot redirect authority to another
process.

The registry is read, never written. The read exists to diagnose unmanaged
Workbenches: a launch without `-forcesettings` binds the registry-configured
ports, so host status can join argv, settings truth, and the listener table
into serving, configured-but-not-serving, disabled, or an honest per-link
"cannot say". Those observations report host state; they do not mint a
retained process handle or remote-call authority. A machine-defaults write was
rejected because it would be this crate's only machine-global mutation and
would recreate global-port contention.

Every launch settles by default. `run_held` is the explicit
alternative: the verdict-settled child comes back as a `RunningRun`
holding the only handle, with graceful-only, escalating, and forceful
stops — the graceful-only stop is the one place `TimedOut` is real.
`find_run` re-attaches to what a dropped handle left behind by the
launch-id token alone: the live process carrying it in its argv, and
the log echoing it across the profile's complete session history. It
returns every exact live match rather than silently choosing one when
duplicated or spoofed argv evidence exists; only the hot readiness loop
uses a bounded newest-session scan.

The emergency by-pid stops (`stop_engine_pid`, `stop_game_pid`, and CLI
`stop <PID>`) are the one deliberate exception to handle-at-spawn authority,
and they earn authority instead of assuming it: a handle is pinned to the pid
and the image is read back **through that handle**, which keeps the pid from
being recycled mid-act. The general form accepts only one of the engine images
or their `CrashReporter.exe`; `stop_game_pid` is narrower and requires the
exact requested client or dedicated-server image. Any mismatch refuses by
name before a close or termination is issued. The game-specific form always
uses the settle policy's bounded close-then-terminate sequence; the general
form retains its explicit graceful/force choice for CLI recovery. Termination
is not reported complete until the pinned handle signals; wait failures and a
bounded post-termination timeout are explicit.

## One launch backend for both executables

The trust-tier decision that moved the Workbench spawn path here
(2026-08-16) settled the game client's the same day:
`enfusion-workbench-client`'s `game` module — `GameLaunch`,
`GameProcess`, and the marker/profile/outcome vocabulary around them —
was deleted rather than kept as a parallel path. `GameSession` and the
held run are the spawn and stop surface; the qualification gate at
construction is what its `GameProcessKind::of_executable` refusal used
to be; `launch/markers.rs` is the canonical reader because the writer
lives here, which is the whole argument of that module's doc; and
`GameOutcome` carries the four live-observed verdicts its
`LaunchOutcome` carried.

Two pieces deliberately did not transfer with the deletion; both were
raised as explicit decisions and landed here the same day as the
re-attachment vocabulary — they serve exactly the runs whose spawn
handles are gone:

- Post-hoc outcome classification is `GameOutcome::classify`: the
  signal→outcome mapping the supervision loop reads
  (`GameOutcome::from_signal`, its one spelling), folded
  last-match-wins over an arbitrary `console.log`, because the four
  outcomes are terminal states of a single run and the most recent
  one is the real verdict. A verdict is not a triage: a run condemned
  by a failure signal settles into no outcome and answers `None`;
  `session_findings` is where those signals surface.
- `-ductLaunchOrigin` emission is a required argument of the sessions'
  constructors, on all three roles. The writer lives in
  `launch/markers.rs` beside the reader it must agree with — the
  module's whole colocation argument. Its disjoint spellings are `cli`,
  `mcp:<session-id>`, and `library:<custom-role>`. The validated MCP session
  and library-role newtypes make empty or control-bearing marker values
  unrepresentable. The marker rides beside the launch id and, on a
  Workbench argv, stays ahead of the module block the engine hands
  everything after.

  It was a `with_origin` option until 2026-08-17. Optional emission
  was never argued for, and it produced two encodings of the same
  fact: this crate's own CLI wrote no marker at all rather than the
  `Cli` one that exists for it, so its runs came back indistinguishable
  from processes this crate never started. A caller is always in a
  position to say who it is, so the constructor asks. Duct Ops constructs
  `LaunchOrigin::mcp` from its Fleet session; a direct library consumer uses
  `LaunchOrigin::library` with its own custom role; the Logistics CLI alone
  writes `LaunchOrigin::Cli`. **The reader stays optional and must**:
  `LaunchMarkers`
  describes any process's argv, including one nothing here launched.
  Finite jobs (`launch/workbench/job.rs`) remain unattributed — they write a launch
  id and no origin, and were left alone rather than folded in
  speculatively.

## The lifecycle contract with the fleet

Settled 2026-08-16 with the fleet design it belongs to: **the fleet
reserves at intent and registers at verdict**, and this crate stays
policy-free in between. Every resource two launches could collide on —
instance identity, profile directory, endpoint ports — is chosen by
the caller before anything spawns, so admission needs nothing from
this crate; the boot window belongs to the sessions, and `run_held`
hands back the only handle once the verdict is proven. A deliberate
omission rides on that: **there is no mid-boot cancellation seam** for
held runs. A stop that arrives during a boot waits for the verdict —
bounded by the readiness budget. The one exception is the Unix
foreground serve, where the launcher is a service's main process and its
supervisor's own stop timeout would kill both long before the budget
ran out: there a stop request ends the readiness wait and stops the
server the settle's way. The `ProfileOccupied`/`PortOccupied` preflights are
not fleet admission and do not become it: they defend the run's own
evidence (two runs in one profile corrupt the log a verdict is read
from) and hold for CLI use where no fleet exists. Fleet admission belongs
to `duct-fleet`; see its [crate documentation](../../duct-fleet/src/lib.rs).

## The Workbench job family and its evidence tiers

Every module job settles on an exit code with a bounded budget, shares
one base argv, and requires an explicit profile (a job writes its
resource-database cache on init; the interactive default profile is not
its scratch space). The jobs differ in what has been proven about them,
and each type's doc states its own tier:

- **Validate and build-data** carry live exit-code evidence; validate's
  `0`/`-1` contract is the only classified exit in the family.
- **Pack and navmesh** are live-driven by the gated suite against the
  fixture; their reports classify the exit no further than zero/nonzero
  because no richer contract has been captured.
- **Localization build** is argv-and-static-tests only until the
  fixture carries a `.st` to build from; the `.st` is required at
  construction because the recorded recipe builds "from an opened
  `.st`" — a build with nothing loaded is not a spellable request.
- **Publish is permanently untested live.** A live publish is a public,
  irreversible Workshop mutation no test may perform, so its argv is
  pinned statically, its doc says exactly this, and its behavior is the
  operator's to observe. It is update-only per the recorded evidence,
  and `-wbBackendLogin` is the one place the CLI carries a credential —
  the `Password` type and every diagnostic command-line view redact it,
  independent of what a particular engine build echoes.

The package is library-first. `reforger-launcher` and
`reforger-quartermaster` expose the same planning and runtime APIs, while
MCP consumers retain process handles and add their own admission and
orchestration above this layer.

## Runtime ownership

- Identity, version, executable-role, and launch-plan types are shared crate
  types. Runtime modules consume them directly; they do not mirror `ModId`,
  `AddonVersion`, `EngineRole`, or `LaunchPlan`.
- Runtime owns invocation vocabulary, launch configurations, outcomes,
  failures, role-specific log milestones, host inspection, and process
  control. Workbench protocol callability is a client concern.
- Multi-process fleet admission and orchestration remain consumer policy. The
  runtime launches and supervises one process at a time.

## Mission selection

Local mission enumeration is the planning layer's mechanism; choosing is
the runtime layer's policy: an explicit reference wins, otherwise auto-select
demands exactly one enumerated mission and refuses on none or several.
A client gets the mission's project-relative path. A dedicated server gets
the resource GUID form, read from the mission's `.conf.meta`. Both are only
meaningful for content the engine reaches through the emitted roots.
Published scenarios are different: their resource GUID is
not derivable locally, so a published scenario reference must arrive as
an explicit argument.

## Command line

`reforger-launcher` and `reforger-quartermaster` sit behind the non-default
`cli` feature with `required-features`, consume only the crate's public API,
and keep parser types local to each binary. The launcher writes structured JSON to standard
output. Quartermaster writes human-readable diagnostic text and deliberately
makes no stable output-format commitment; structured consumers use the
library API. The launcher stops the child after
its verdict unless asked to leave it running, or, for the dedicated
server on Unix, to serve it in the foreground: the launcher then stays
attached as a service's main process, passes the server's console
through, relays SIGTERM and SIGINT as the settle's clean stop, and exits
with the server's own status. A dedicated launch can also skip discovery
entirely, taking an explicit server executable and the folder `acquire`
downloaded into as its only add-on root. The preferred control path
retains the spawn handle,
while the verified emergency stop is the explicit recovery path after
that handle is gone. The `ps` command reads host process evidence but
controls nothing.

## Verification ordering

Static suites cover parameter rejection, qualification refusals,
mission-selection refusals, the needle table against captured log
lines, and the endpoint decisions without a host: the settings file's
byte-exact three states, the collision refusal, the settings→ports
conventions, and the whole attribution table. The live coverage is
this crate's gated `live_launch` suite, which boots the real binaries
against scratch installs of the vendored fixture projects: a dedicated
launch off the vendored store reaching its ready marker with zero
downloads, a client menu boot whose emitted roots are only the
  project's scratch root and the store, a
post-spawn failure that preserves the condemning log, the Workbench
  boot with the emitted base root, and the managed-endpoints driver — a
  Workbench whose generated settings eventually attribute both explicit
  listeners to the retained process, while a second launch on the held port
  refuses with the classified holder. Protocol and script-tier qualification
  lives in `enfusion-workbench-client`'s gated `live_connect` driver. The
suite is where launch coverage extracted from the MCP-era live drivers
now lives; the durable design rules are recorded in the crate's
`DESIGN.md`.

## The testkit and the one fixture tree

The `testkit` feature gates two modules that exist for live suites and
never for shipped builds: `fixtures` (the vendored
`tests/fixture-addons/` projects with their path/GUID constants and
scratch-install guards) and `testkit` (the live gate, the
one-boot-at-a-time lock, and scratch profile naming). They live in this
crate because every piece restates a guarantee the launcher owns — how
a real engine process is put on a machine and cleaned up after — and
because the workspace already ran the experiment of sharing the files
without the surface: the tree was duplicated into this crate with its
bytes intact, but the rule that travels with it (launch scratch copies,
never the checked-in tree — Workbench writes resource databases beside
whatever it opens) did not survive the copy, and the duplicate's suite
launched against its checkout until the engine's droppings needed a
`.gitignore`. Fixtures are files plus operating rules; only a library
surface carries both.

The tree lives here whole, including files whose reason-for-being is a
`enfusion-workbench-client` NET-API probe (the meta-less textures,
materials, and config). One tree with one install rule beats a split or
overlay scheme where two sources compose one addons root; the
off-domain rationale is carried in doc comments that cite the crate
that drives each file. `enfusion-workbench-client` re-exports the
module as its own `fixtures` (its `test-fixtures` feature forwards
here), so the MCP-server suites above it consume the same guards
without a launcher dependency of their own. The only address handed
out for the checked-in tree is `vendored_file` — a single file for
read-only pristine checks, deliberately never a directory anyone could
launch against.

The harness half is primitives, not policy: `live_enabled`,
`live_serial`, `scratch_profile` (which asserts its tag short, because
deep profile paths crash the engine at init). Whether a suite skips or
fails when the gate is off stays the suite's decision. The lock is
honest about its limit — it is in-process, so concurrent test binaries
serialize nothing between them; that protection is deliberately left
to `--test-threads=1`, running one suite at a time, and the
`ProfileOccupied`/`PortOccupied` preflights, which turn the collision
into a loud refusal. A cross-process file lock was rejected as
machinery whose complexity exceeds the misuse the preflights already
catch. A separate testkit crate was rejected for the same
proportionality reason; the feature-gate precedent (wb-client's #92)
already proved out.
