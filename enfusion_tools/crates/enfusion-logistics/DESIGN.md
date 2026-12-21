# enfusion-logistics — crate charter

One crate owns the Reforger-specific mechanics installed software and content
need in common: structural PAK operations, installation discovery, remote
Workshop metadata, local inventory, acquisition and removal, Reforger-specific
source derivation, validated launch planning, typed engine arguments, host
inspection, process supervision, and attributed readiness.
Keeping those mechanics together ensures content resolution and runtime
execution use the same executable, project, profile, and add-on evidence.

## Role

The public surface is organized around `ModId`, `EngineRole`, and
`LaunchPlan`. A Workshop add-on is
identified by its sixteen-digit hexadecimal mod ID; the add-on
capabilities key on it, search being the one that exists to find it.
Executable roles key on their Steam app ID.

- Metadata: fetch what the Workshop knows about an add-on — name,
  author, revisions, direct dependencies, sizes — without downloading
  it, for the current revision or for an exact published one. Metadata
  is remote truth only: whether a copy is also on this disk is the
  inventory's question, and a caller that wants both joins them. That
  separation is what lets a lookup be cached at all, since a cached
  answer can never carry a stale view of somebody's filesystem.
- Search: read a page of the published catalog by free text, tags, and
  ordering. Results are deliberately smaller than metadata — enough to
  recognize an add-on and decide whether to look it up — and are never
  cached.
- Inventory: enumerate the add-ons present under a set of add-on roots,
  with their versions and paths. Roots are caller-supplied; the game
  client's Workshop download directory is offered as a well-known
  default, never assumed.
- Acquisition: download an add-on and its transitive dependencies into
  any target root. The default target is the game client's Workshop
  download directory, which makes the add-on available to the game
  exactly as a client-side subscription would.
- Removal: delete an add-on from one root or from every root the
  inventory can see, warning when another installed add-on depends on
  it. Warnings inform; they never block. Callers own policy.
- PAK archives: discover, enumerate, verify, extract, and write structural
  archives while retaining physical provenance and exact virtual paths.
  Game-specific selection, precedence, and interpretation remain outside this
  module.
- Game data: bind one validated game add-ons root to one freshly read Steam
  content signal, answer whether Workbench addresses are packed, and prepare
  the two-repository searchable source corpus.
- Executable roles: resolve the game client, the dedicated server, and
  the Enfusion Workbench to validated executable paths, together with
  the installation directories and Steam evidence behind them. The game
  role also validates the base-game add-ons directory, which supplies
  the add-on GUIDs dependency resolution must treat as satisfied.
- Dependency resolution: given a project's declared `Dependencies` and
  an inventory scan, prove every direct and transitive GUID resolves to
  exactly one location and that the project's own GUID has exactly one
  provider. See "`.gproj` dependency resolution" below.
- Launch planning: resolve one engine role, project, profile, and complete
  dependency graph into an immutable `LaunchPlan` whose fields cannot be
  fabricated by callers.
- Execution: consume that plan in a role-specific game, dedicated-server, or
  Workbench session; recheck mutable host state immediately before spawn,
  retain the child handle, and report startup only from attributed role-specific
  log evidence plus the retained child's state.

The three roles are three distinct Steam apps: the game client
(1874880), the dedicated server (1874900), and Tools/Workbench
(1874910). The server is not a component of the game app. Consumers
that assume otherwise fail to find a server that is installed.

## Feature split

Structural archive operations live behind the default `pak` feature, which
uses the archive parser, memory mapping, and content hashing. Workshop
revision storage uses the same hash dependency for filesystem-safe keys.
Reforger-specific source selection and derived artifacts live behind the
non-default `game-data` feature, which implies `pak` but adds no dependency.
The crate's MSRV is Rust 1.89 because corpus preparation uses the standard
library's cross-process file lock to serialize publication.
Remote metadata and acquisition live behind the default `workshop` feature;
they are the only capabilities that need an HTTP client. Planning and runtime
consumers may disable both. `enfusion-workbench-client` therefore depends on
`enfusion-logistics` with default features disabled and inherits neither the
PAK stack nor reqwest, rustls, or hyper into a crate that speaks a TCP wire
protocol. `duct-ops-enfusion` enables `game-data` for its source-corpus worker.

Everything outside those capability features retains the core serialization
and error dependencies (`serde`, `serde_json`, and `thiserror`) plus
`steamapps-scan`, but excludes the PAK and HTTP stacks.

The three command lines sit behind the non-default `cli` feature carrying the
argument parser, on the same reasoning pointed the other way: a library
consumer should never build a parser it cannot call. `cli` implies `pak` and
`workshop`, because the command lines expose both capabilities and a partial
frontend that silently omits commands would be worse than one that will not
build. Every binary consumes only the public API, so everything it prints is
available to library callers unchanged.

The parser's own types stay in the binary. Deriving `clap::ValueEnum` on
a public library type — `SortOrder` is the one that invites it — would
make the command-line parser part of this crate's library contract, so
the binary keeps a local mirror and converts.

The gate has one cost worth stating: a plain `cargo test --workspace`
no longer compiles the binary, because its `required-features` are not
default. Nothing reports this as a skip. Use
`cargo clippy -p enfusion-logistics --all-targets --features cli,game-data`
to cover it.

## Module boundaries

The source tree follows features instead of implementation mechanisms.
`installation` owns installed-product discovery and role evidence. `addons`
owns identity, project resolution, inventory, storage, and the feature-gated
Workshop acquisition and catalog. `pak` owns structural archive mechanics and
retains its namespace rather than flattening PAK types at the crate root.
`game_data` owns Reforger-specific packed-content interpretation and the
Git-backed source corpus. `launch` owns plans, typed arguments, the three
role-specific launch families, and their shared `runtime` machinery. `testkit`
owns reusable fixtures and live-test support. The crate root retains the
commonly used logistics re-exports, while these feature modules are the
canonical navigation paths.

## Typed binary roles

Installation discovery exposes distinct `GameBinary`, `ServerBinary`, and
`WorkbenchBinary` values rather than untyped paths. Planning is dynamic, so
`EngineRole` selects one of those values and seals the result inside
`LaunchPlan`. Role-specific session constructors accept only a plan, reject a
different role, and independently enforce the narrower launch-qualified image
policy.

## Installation snapshots

`Installation` is an immutable value. It holds no interior mutability,
no lock, and no refresh method; refreshing is calling `resolve()` again
and replacing the value. Resolution performs blocking filesystem work —
scanning Steam roots, expanding libraries, parsing manifests,
canonicalizing paths — so a lock held across it would block every
reader for its full duration, and a lock is sharing policy that a
mechanics crate has no business imposing on its consumers. A consumer
that shares a snapshot across concurrent tasks owns that caching
decision itself.

A role's executable and its installed build are reported independently.
An executable can resolve while Steam is mid-update on the same app, so
failing to read a build never invalidates a resolved path.

## Placement and dependency policy

A Reforger-specific mechanics crate under the workspace placement rule. It
owns Workbench process mechanics: validated argv, spawn, log-side startup,
the optional requested world-load milestone, retained child handles, and
running/exited state. That proof is deliberately the same shape as game and
dedicated-server startup. It does not establish Workbench endpoint
callability, speak the Workbench TCP protocol, or climb script/helper
readiness, so it never depends on `enfusion-workbench-client`. Its only
workspace dependency is `steamapps-scan`.

Raw process, listener, argv, launch-marker, and log observations are logistics
facts. A consumer may use them to attribute an endpoint immediately around a
remote dispatch, but endpoint attribution is not general liveness and does not
replace the retained child handle.

Core APIs preserve explicit trust boundaries: installation discovery produces
typed executable evidence; store preparation validates external paths and
dependency data into `LaunchPlan`; runtime sessions consume the plan and
recheck only mutable host state. Convenience constructors may use
`steamapps-scan` and well-known host directories, but raw external values do
not leak past their validation boundary.

`steamapps-scan` is used for exactly one thing: resolving an app ID
and installation-relative executable names to validated paths, plus the
reports and diagnostics that explain a failure to do so. Its
directory-walking and file-lookup primitives are not reused for add-on
inventory, which reads add-on roots with `std::fs` alone.

The `steam` module explicitly re-exports the `steamapps-scan` surface
available through this crate. The list is explicit so an upstream addition
cannot silently expand this crate's public API. Consumers reach installation
evidence, match reports, and scan diagnostics through this crate and declare
no dependency on `steamapps-scan` themselves. Wrapping those types in
crate-local equivalents was considered and rejected: the reports exist to
be rendered verbatim into diagnostics, and a wrapper either reproduces them
field for field or loses the detail that makes them worth carrying.

## Metadata source

The Workshop web service is the metadata source: the same
unauthenticated JSON the Workshop website serves for its own pages.
There is no official public metadata API, so the contract is observed
rather than documented. Captured snapshots pin the observed shape. The
client parses strictly and fails loudly on shape drift — a mismatch is
an error naming what changed, never a guess.

Three routes carry it, and which one answers depends on the question:
the detail page describes the current revision, the changelog page adds
paginated history and is what a revision-pinned lookup walks, and the
listing page is search. [METADATA_API.md](docs/METADATA_API.md) records
what each publishes and what it does not — including the fields the
crate deliberately drops (`licenseText`, nested dependency trees) and
the two that would be lies if reported (`minGameVersion`, which is
always the number `1`; a listing row's `dependencyTree.gameVersion`,
which disagrees with the same add-on's detail page).

What the Workshop publishes about a *historical* revision is thinner
than what it publishes about the current one: identities of the
dependencies, but not their names, versions, or sizes. The dependency
type carries those three as optional for exactly that reason. Filling
them in from the current revision would be reporting today's graph as
though it were that revision's.

Search deserves one warning wherever it is exposed: there is no query
language. Operators are matched as literal text, so a caller who writes
one reads zero results as "nothing exists" rather than "that is not how
this works".

## Acquisition mechanism

There is no official public download API. The dedicated server binary
is the one sanctioned downloader that runs without the game client:
given a server configuration listing mod IDs, it downloads those
add-ons and their transitive dependencies before hosting. Acquisition
drives that binary with a throwaway configuration and a download
directory pointed at the target root, reads progress and completion
from the server's console log, and always terminates the process.
Version pinning uses the server configuration's per-mod version field.

Only requested add-ons are pinnable, because only they are written into
the configuration; the server resolves dependencies on its own behalf
and serves revisions the metadata pages do not list. A published
dependency pin is therefore read as an identity prediction: completion
demands a complete manifest for the identity at whatever revision the
server chose, and demands exact revisions only from caller pins,
configuration-written pins, and versions installed manifests declare.
Reading the pin as a minimum was rejected because Workshop versions
carry no promised ordering. The observation that forced this is in
[SERVER_DOWNLOADER.md](docs/SERVER_DOWNLOADER.md).

An acquisition either completes for every requested add-on or reports
exactly which add-ons arrived, which did not, and what remains on disk.

## Qualification

What a live run establishes is recorded as state in the surface doc it
belongs to — [INSTALLATION.md](docs/INSTALLATION.md) for the Steam app layout,
executables, and versions, [ON_DISK.md](docs/ON_DISK.md) for Workshop add-ons
on disk, [METADATA_API.md](docs/METADATA_API.md) for the Workshop service
shape, [SERVER_DOWNLOADER.md](docs/SERVER_DOWNLOADER.md) for acquisition — before
anything above depends on it. A refutation is state too, and is written the
same way: the doc says what is actually the case. The Steam app layout is one
of those facts, and an expensive one: which app ships which executable is the
vendor's arrangement, not ours, and assuming it cost this crate a
dedicated-server path that could never resolve.

Both external contracts this crate depends on are observed rather than
documented, so both are qualified live. The metadata shape is established by
fetching from the Workshop service; the captured snapshots are a regression
net that detects drift from what was observed, and they cannot tell us the
service changed a field they were never captured with. The snapshot tests
drive the same page-decoding functions the client runs, split from the
transport for exactly that purpose, so a passing snapshot is evidence about
the shipping parser rather than about a test-local copy of it. Acquisition is
established by running the dedicated server binary and watching real add-ons
arrive on disk — its console output, its exit behavior, and its dependency
resolution are the vendor's, not ours.

Static tests cover parsing, inventory composition, dependency-aware removal,
acquisition requirement resolution and its rejection paths, and the error
taxonomy, and they follow the live run rather than substituting for it. A parser that passes against a stale snapshot while the service has
moved on is the exact failure the strict-parse rule exists to make loud.

## Public API shape

Three decisions about the metadata and search surface, recorded because
each has a plausible-looking alternative that was considered and rejected.

`WorkshopClient::lookup` takes a `Freshness` rather than a `refresh: bool`.
A lookup already carries an optional revision immediately before it, so
`lookup(id, None, false)` offered the reader two adjacent anonymous
off-switches and needed a comment at the call site to say which was which.
The enum is the crate's answer to the positional-boolean rule; the MCP
tool's JSON keeps a plain `refresh: true`, where the field name already
supplies the meaning, and maps it at the boundary.

`SearchQuery`'s builder methods are infallible and the query is validated
inside `search`. A two-phase split — a builder resolving into a validated
query — was considered and rejected as disproportionate: both points sit
before any network request, the error names the offending field either
way, and the split would buy a compile-time guarantee over a mistake that
is already caught before it can reach the service.

No public type here is `#[non_exhaustive]`, and that is deliberate rather
than an oversight. The attribute protects consumers across a semver
boundary; this crate has none — no registry release, no tags, and three
in-workspace consumers reached through `path` dependencies and versioned
in lockstep. Applying it would force a wildcard arm into
`duct-ops-enfusion`'s match over `MetadataLookup`, which is the one place
that must handle every outcome. A new variant would then fall through
that wildcard silently instead of failing the build. Here the compile
error is the feature. `InstallErr` retains the attribute from the installation
surface;
that is not a precedent to extend without the same reasoning.

## Mutation boundaries

The crate writes only below caller-chosen target roots and its own
scratch directory (throwaway server configurations, profiles, logs),
and deletes only add-on directories the inventory identified. Steam
installations, game and server installations, and game configuration
are never mutated.

## `.gproj` dependency resolution

`GprojIdentity::parse` reads a `.gproj`'s GUID and declared `Dependencies` —
the minimum needed for identity and graph traversal; `WorldFile` and other
Workbench-facing fields have no bearing on add-on identity and stay in
`enfusion-workbench-client`.

`Inventory` resolves more than Workshop downloads: a candidate directory
with no `ServerData.json` is checked for a single bare `.gproj` file
(`GprojLocation`), which is how the base game's own `.gproj` and a sibling
dev project resolve — neither ever carries a completion manifest.
`Inventory::locate_any` returns `AddonLocation`, a thin union over
`InstalledAddon` and `GprojLocation`, so a caller doesn't need to know
which shape answered a GUID lookup. Acquisition and removal deliberately
stay scoped to `InstalledAddon`/`Inventory::locations` — only a
Workshop-managed location is safe to mutate that way.

`addons::project::resolve_dependencies` walks a project's declared
dependencies — direct and transitive — against an already-scanned
`Inventory`, and proves the project's own GUID has exactly one provider
(the "exactly one provider" proof a GUID-only `-addons <GUID>` selection
needs). It performs no filesystem access itself; the caller controls
which roots get scanned, the same separation as everywhere else in this
crate. A GUID that resolves to zero, or to more than one, distinct
location or a target without a usable identity is a typed finding
(`Missing`, `Ambiguous`, `MalformedGuid`, `TargetGuidMissing`,
`TargetCollision`), not a silent drop — with one deliberate tie-break:
when exactly one of several claimants is a bare `.gproj`, the dev copy
wins over Workshop downloads of the same GUID, since a dev working on a
mod they have also published means their working copy.

## Composition into `duct-ops-enfusion`

The standalone library and CLI remain independent of the Workbench core.
Composition lands as separate work.

**Landed.** The dependency resolver has two consumers: the launch
preflight refuses a start whose graph does not resolve, and the
`workshop` tool's `project` action reports the same resolution as a
read. The executable roles moved here, so `REFORGER_APP_ID` and the
`Reforger*` targets are declared once. `documents_folder` and
`documents_candidates` are the workspace's only Documents resolution.
The reads — host inventory, project publish identity, remote metadata —
are registered as the `workshop` tool, which retires the deferred
`workshop_info` spec and gives it the remote backend it never had.

Two shape decisions changed on the way here, and both were deliberate:

- **Not one tool over all four capabilities.** This section previously
  planned a single tool with an internally tagged parameter enum
  covering metadata, inventory, acquisition, and removal. The surface
  rules refuse that: a read-only tool must not hide a mutating action
  behind an enum value. Acquisition fetches over the network and writes
  into a directory the user's own game reads; removal deletes. The three
  reads ship as `workshop`; the two mutations are not reachable from its
  parameter type at all.
- **A flat parameter struct with an `action` field**, not an internally
  tagged enum. It matches `game_launch`, the tool it most resembles, and
  the per-action field ownership it needs is enforced by an explicit
  refusal that names the offending fields — which an untagged enum would
  report as a deserialization failure instead.

**Outstanding.**

- Acquisition and removal endpoints, if they ship, ship as their own
  tools with their own admission rather than as actions on `workshop`.
- Auto-download of unresolved dependencies stays opt-in, never a
  default, with an optional target root defaulting to the game client's
  Workshop download directory. Nothing implements it today, and the
  `workshop` tool deliberately does not: its `project` action names the
  missing GUID and reports whether it is acquirable, which closes the
  caller's retry loop without taking the action unilaterally.
- Install-provided GUIDs must be excluded from any acquisition path.
  Every project declares the base game (`58D0FB3206B6F859`), which is
  not Workshop-downloadable, so a path that treats an unresolved GUID as
  an acquisition target will try to fetch the base game.
- The `workshop` tool is registered but not yet driven live. Its pass is
  host tier — the singleton, the real installed game, and the real
  Workshop endpoint — so it needs no Workbench.

## Two version identifiers, one comparable

A role reports both, and they answer different questions.

- `build()` is the Steam content signal: app, build, and installed-depot
  IDs from the app manifest. It changes on every update to *that* app,
  so it detects that the app changed. Build IDs are per-app counters,
  so comparing one role's against another's is meaningless.
- `version()` is the product version the executable itself advertises,
  read from its Windows version resource without running it. The three
  roles ship the same product version even when their Steam build IDs
  are unrelated, so this is the identifier that detects Workbench/game
  skew. It is also the format installed add-ons record as the game
  version they target, making the two directly comparable.

Verified live 2026-08-12: game, server, and Workbench all report
`1.7.0.54` under build IDs `23758462`, `23728491`, and `23728520`, and
the engine's own startup banner in both the game and Workbench logs
reports `1.7.0.54` — so the statically read value is what the engine
would tell you at runtime.

The workspace-level composition remainder — auto-download policy, the
acquisition and removal endpoints — is separate work.

## The vendored store and launch preflight

If code touches the filesystem to find, prove, or enumerate add-ons, projects,
or binaries, it belongs to planning. Role-specific argument composition,
spawn, readiness, and child-handle supervision belong to runtime. Consumers
retain orchestration and admission policy, not duplicate process mechanics.

### Sources versus roots

The planner scans the client's Workshop folder and operator-supplied
sources. It emits the project's containing directory, the selected
Workshop revision roots and any live checkout that provides a dependency.
Base-game content is satisfied by the engine's implicit roots
(`<exeDir>/addons`, the game profile's `addons`), never vendored, never
emitted, and — the charter's acquisition-exclusion rule, now structural
— never acquirable, because `prepare` derives which GUIDs the install
satisfies rather than asking callers to remember the rule. Emission has
one role-shaped exception, established live 2026-08-15: the Workbench's
engine does not search the game install's `addons` on its own (a
plan-driven boot refused dependency initialization on the base-game
GUID), so the Workbench role emits that directory as a root. Emission
is the only property that changes — its content keeps base-game
classification, is never vendored, and stays unacquirable.

The profile is part of this: the engine searches `<profile>/addons` on
its own, so which profile a launch will use changes the add-on space
resolution must prove. `prepare` resolves for the engine default;
`prepare_in_profile` resolves for an explicit directory (whose `addons`
joins the implicit roots when it exists, and contributes nothing when
the directory is a fresh scratch), and either way the plan records the
profile so a launcher reads the `-profile` decision back off the plan
instead of choosing one — a plan resolved against one profile and
launched into another is thereby unrepresentable downstream.

### The store

Workshop-enabled launches read installed copies from the client, configured
sources and the store under `<state>/duct-tale`. Each selected revision
has a separate root under `addons.revisions`. Its key includes the GUID
and a digest of the exact Workshop version text. An engine keeps the same
paths throughout its run, including while another launch updates or rolls
back. Vendoring verifies the GUID, revision and corruption flag on the
staged copy before renaming it into place.

### Location precedence and the collision proof

An ordinary launch uses a live development checkout when available. For
Workshop content it prefers the client's installed revision, then a configured
source, then cached content. Multiple candidates at the selected priority
require an explicit choice. An update checks each reachable Workshop add-on
and acquires the current release into the client installation. An exact
selection first searches disk for the requested revision and acquires a
missing copy privately. Resolution follows the selected revision's own
dependencies. A conflicting provider in an engine-visible root blocks the launch.

### What `LaunchPlan` carries

The complete invocation contour: executable and working directory for
the role (resolution proves *installed*, not *launch-qualified* — that
stays launch-backend policy), the canonical target `.gproj` and parsed
identity, ordered emitted roots and the comma-joined `-addonsDir`
value (the emittability check moved here from ops, since emission now
lives here), and per-GUID entries with name, exact installed revision,
path, root, and provenance — enough for runtime to build named Workbench
add-on roots or a dedicated configuration with zero further filesystem
access.

The runtime half's additional rules are specified in
[`docs/LAUNCH_DESIGN.md`](docs/LAUNCH_DESIGN.md).

### Missions and scenarios

Live evidence 2026-08-15 refuted the assumption that local manifests
list scenarios: all 124 client-written manifests on the reference
machine and 3 freshly server-written ones record `scenarios: []` on
current builds, and `.gproj` files enumerate nothing. So local mission
enumeration is a bounded `Missions/*.conf` scan
(`enumerate_missions`, mechanism only — choice is caller policy), and
published scenario references come from Workshop metadata
(`AddonMetadata::scenarios`), which is authoritative: a published
scenario's `gameId` carries a resource GUID that is not derivable from
the mod's own identity.

### Qualification state

- [SRC] Store files have identities independent from their source because
  vendoring byte-copies them before the atomic rename.
- [LIVE] A dedicated launch loads a pinned Workshop add-on from the store
  without reacquiring it.
- [LIVE] A game-client launch accepts the checkout and store as its complete
  explicit add-on contour, including canonical extended-length paths.
- [LIVE] Workbench requires the game installation's `addons` directory to be
  emitted; it does not search that root implicitly.
