# enfusion-logistics

Find and launch Arma Reforger, manage Workshop add-ons and work with PAK
archives from Rust or the command line. Dedicated server hosting works on
Windows and Linux. Workbench and game client automation require Windows.

Add the library with `cargo add enfusion-logistics`. The
[inventory example](https://docs.rs/enfusion-logistics/latest/enfusion_logistics/#list-installed-workshop-add-ons)
lists installed add-ons and reports incomplete scans without starting Reforger.

## Command-line tools

Install all three with `cargo install enfusion-logistics --locked --features cli`.

```
game-data-pak list content.pak
reforger-quartermaster binaries
reforger-quartermaster search --text helicopter
reforger-launcher ps
```

## Capabilities

- Structural PAK discovery, enumeration, verification, extraction, and
  writing with physical archive provenance and exact virtual paths. The
  module assigns no game-specific selection or precedence meaning.
- Reforger-specific packed-content lookup and a Git-backed searchable source
  corpus combining Bohemia's tracked scripts with selected PAK resources.
- Workshop metadata for the current revision or an exact published one,
  including author, dependencies and sizes. Compare it with the local
  inventory to learn which revisions are installed.
- Catalog search by free text, tags and sort order. The Workshop treats
  `AND`, `-`, `+` and quotation marks as literal text.
- Inventory of add-ons under caller-supplied add-on roots. Entries carry
  the mod ID, the human-readable name, the installed and target game
  versions, declared dependencies, and paths — enough to locate and
  identify an add-on with no follow-up metadata call.
- Download of an add-on and its transitive dependencies through the
  dedicated server. Choose a destination or use the game client's
  Workshop directory.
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

Steam installs the game client (`1874880`), dedicated server (`1874900`)
and Tools/Workbench (`1874910`) separately.

## Library features

| Feature | Default | What it enables |
| --- | --- | --- |
| `pak` | Yes | Read, extract and write Enfusion PAK archives. |
| `workshop` | Yes | Query Workshop metadata over HTTP and download add-ons through the dedicated server. |
| `game-data` | No | Look up packed resources and prepare a searchable collection of game sources. Enables `pak`. |
| `cli` | No | Build all three commands. Enables `pak` and `workshop`. |
| `testkit` | No | Use the bundled fixture projects and live test helpers. |

Installation discovery, local inventory and launch planning work with
`default-features = false`. Add `features = ["pak"]` for archive support
without the Workshop client.

Keep Steam and other programs from updating archives while `PakFiles` has
them mapped. Reopen the catalog after an update.

You can pass paths and executables directly or use the convenience
constructors to find executables through
[`steamapps-scan`](https://crates.io/crates/steamapps-scan), whose public
types are re-exported as `enfusion_logistics::steam` so consumers need no
direct dependency on it.

See the [design overview](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-logistics/DESIGN.md)
and the [reference guides](https://github.com/ShelbyJenkins/milslop/tree/main/enfusion_tools/crates/enfusion-logistics/docs)
for archive handling, source selection and process supervision.

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
