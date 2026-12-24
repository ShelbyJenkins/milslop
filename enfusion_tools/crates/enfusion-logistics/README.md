# enfusion-logistics

Resolve and launch the Arma Reforger software installed on a machine, and
manage its Workshop add-ons, structural PAK archives, and derived game data
without driving the game client's UI.

Add the library with `cargo add enfusion-logistics`. To install all three
command-line tools, run `cargo install enfusion-logistics --locked --features cli`.

## Capabilities

- Structural PAK discovery, enumeration, verification, extraction, and
  writing with physical archive provenance and exact virtual paths. The
  module assigns no game-specific selection or precedence meaning.
- Reforger-specific packed-content lookup and a Git-backed searchable source
  corpus combining Bohemia's tracked scripts with selected PAK resources.
- Remote metadata for any published add-on (name, author, recent
  revisions, direct dependencies, sizes) with no download required, for
  the current revision or an exact published one. Metadata is remote
  truth only, which is what makes it cacheable; join it against the
  inventory to learn what is also on this disk.
- Search of the published catalog by free text, tags, and ordering.
  There is no query language: `AND`, `-`, `+`, and quotation marks are
  matched as literal text, not operators.
- Inventory of add-ons under caller-supplied add-on roots. Entries carry
  the mod ID, the human-readable name, the installed and target game
  versions, declared dependencies, and paths — enough to locate and
  identify an add-on with no follow-up metadata call.
- Download of an add-on and its transitive dependencies into any
  directory, defaulting to the game client's Workshop download
  directory. Downloads are driven by the Arma Reforger dedicated-server
  binary, the one sanctioned Workshop downloader that runs headless.
- Removal from one root or from every known root, with a warning when
  another installed add-on depends on the removed one.
- Resolution of the Reforger binaries: game client, dedicated server,
  and Enfusion Workbench, each with its installation directory, its
  product version, its Steam build identity, and — for the game — the
  validated base-game add-ons directory.
- Validated launch plans and supervised sessions for the game client,
  dedicated server, and Workbench, with typed arguments, role-specific
  log milestones, and retained-child liveness evidence. Workbench protocol
  callability belongs to `enfusion-workbench-client`.
- Native Linux hosting of the dedicated server: an explicit server
  executable and an acquired add-on folder in place of discovery, a
  SIGTERM-first stop, and a foreground mode that runs as a service's main
  process.

Product version and Steam build identity answer different questions.
The build identity changes whenever Steam updates that one app, but
build IDs are per-app counters and cannot be compared between roles.
The product version is what the executable advertises, is the same
across all three roles when they are in step, and is the format
installed add-ons record as the game version they target.

Add-on capabilities key on `ModId`, the sixteen-digit hexadecimal
identifier the Workshop assigns to a published add-on.

## Feature-oriented layout

The library tree follows the capabilities callers use:

- `installation` resolves the three installed products and exposes their
  Steam evidence and well-known client paths.
- `addons` owns add-on identity, local inventory, project dependency
  resolution, the vendored store, and the optional `workshop` catalog and
  acquisition surface.
- `pak` owns structural archive discovery, reading, extraction, and writing.
- `game_data` binds one validated game installation and Steam content signal
  to packed-content lookup and source-corpus preparation.
- `launch` owns validated plans and arguments, the `game`, `dedicated`, and
  `workbench` launch families, and their shared `runtime` inspection and
  supervision machinery.
- `testkit` owns reusable fixtures and opt-in live-test support.

The crate root keeps the commonly used types and functions re-exported for
concise callers; the modules above are the canonical paths for feature-level
navigation.

The three binaries are three separate Steam apps: game client
`1874880`, dedicated server `1874900`, Tools/Workbench `1874910`. The
server is not a component of the game app.

## Command-line examples

```
game-data-pak list content.pak
reforger-quartermaster binaries
reforger-quartermaster search --text helicopter
reforger-launcher ps
```

## Library features

Structural archive support sits behind the default `pak` feature, which
carries the PAK parser, memory mapping, and hashing stack. Keep Steam and
other programs from updating archives while `PakFiles` has them mapped.
Reopen the catalog after an update.

The default `workshop` feature uses HTTP for metadata and the dedicated
server for downloads. Reforger-specific source derivation sits behind the non-default
`game-data` feature, which implies `pak`. Consumers that only need executable
roles, local add-on inventory, or client directories take the crate with
`default-features = false`. Consumers that need archives without Workshop use
`default-features = false, features = ["pak"]`. `cli` is off by default and
implies the default capability features because the binaries expose both
surfaces.

Core APIs accept explicit evidence: paths and executables in, no ambient
discovery. Convenience constructors resolve executables through
[`steamapps-scan`](https://crates.io/crates/steamapps-scan), whose public
types are re-exported as `enfusion_logistics::steam` so consumers need no
direct dependency on it.

[`DESIGN.md`](DESIGN.md) is the crate charter.
[`docs/PAK.md`](docs/PAK.md) specifies the structural PAK boundary.
[`docs/GAME_DATA.md`](docs/GAME_DATA.md) specifies Reforger-specific game-data
selection and source-corpus ownership.
[`docs/LAUNCH_DESIGN.md`](docs/LAUNCH_DESIGN.md) specifies the launch and
supervision side in detail. [`docs/README.md`](docs/README.md) lists every
reference page.

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
