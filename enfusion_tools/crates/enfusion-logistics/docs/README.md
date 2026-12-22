# enfusion-logistics — reference documentation

Reference material for the mechanics this crate owns. A crate keeps the
reference for the surface it drives.

| Document | Covers | Surface |
|---|---|---|
| [PAK.md](PAK.md) | Structural PAK discovery, identity, extraction, writing, consistency, and qualification boundary | archive filesystem |
| [GAME_DATA.md](GAME_DATA.md) | Reforger-specific packed-content interpretation, source selection, corpus identity, and lifecycle | installed game data |
| [SEARCH_INDEX.md](SEARCH_INDEX.md) | Source access boundaries and deferred deterministic or model-assisted search | source corpus |
| [CORPUS_REFRESH.md](CORPUS_REFRESH.md) | Corpus refresh, searchable handoff, and identity guarantees | source corpus |
| [INSTALLATION.md](INSTALLATION.md) | The Steam apps, their executables, and reading versions | installed game, server and Tools |
| [ON_DISK.md](ON_DISK.md) | Where Workshop add-ons are installed and how they are laid out | add-on directories |
| [METADATA_API.md](METADATA_API.md) | Reading Workshop listings and metadata | Workshop website |
| [SERVER_DOWNLOADER.md](SERVER_DOWNLOADER.md) | Downloading add-ons through the dedicated server | dedicated server |
| [LAUNCH_DESIGN.md](LAUNCH_DESIGN.md) | Launch, readiness, supervision and stop design | process launch |
| [LAUNCH_ARGS.md](LAUNCH_ARGS.md) | Process launch: command-line flags, addon roots, project selection, boot sequencing, readiness evidence for every role | process spawn |
| [LSP.md](LSP.md) | The Workbench's Enforce Script language-server endpoint: port, transport, observed behavior | LSP endpoint |

## Evidence policy

Every claim carries the tag vocabulary defined in the doc set's
[evidence policy](../../enfusion-workbench-client/docs/README.md#evidence-policy)
— `[LIVE]`, `[SRC]`, `[WIKI]`, `[PRIOR]`, `[PRIOR-VERIFIED]`,
`[UNVERIFIED]`. That definition stays canonical in one place; these
documents defer to it rather than restating it.

The NET API conversation these launches enable — stock handlers, the
helper add-on, host state — is documented beside its owner in
[`enfusion-workbench-client/docs/`](../../enfusion-workbench-client/docs/README.md).
