# Reforger game data

The optional `enfusion_logistics::game_data` capability owns
Reforger-specific source selection and derived artifacts over the structural
PAK mechanics specified in [PAK.md](PAK.md). It includes the central searchable
source corpus and the packed-content index. The script API reference is
deferred.

## Role

`enfusion_logistics::pak` discovers, enumerates, verifies, and extracts
archives without assigning game meaning. The game-data module decides which
Reforger entries are searchable, combines them with Bohemia's tracked script
repository, and owns the identity and lifecycle of that derived corpus.

The corpus exists as ordinary files so same-host agents, editors, ripgrep, and
language tools can operate on it directly. The module prepares the files and
returns the two provider roots; it does not rank results, proxy reads, or run
an LLM.

## Boundaries

- The installed game, PAK files, and Bohemia repository history are read-only
  inputs.
- Writes are confined below an explicit, validated caller-supplied corpus
  directory.
- The module has no application-data policy, Workbench dependency, live process
  management, MCP transport, or Fleet admission behavior.
- No dependency performs a migration. A mismatched `FORMAT` revision is a
  deliberate development-time panic that preserves the directory for manual
  inspection or deletion.

The host layer selects `<application-data>/source-corpus` as the production
directory. `GameBinary::game_data` rereads and binds the installed Steam
content signal before preparation begins.

## Central corpus layout

```text
source-corpus/
  .lock
  FORMAT
  sources/
    repository/
      .git/
      scripts/
      README.md
      LICENSE
    generation/
      .git/
      corpus-manifest.json
      core/
      data/
```

There is one permanent `sources/` path and one current checkout of each tree.
`repository/` is Bohemia Interactive's
`Arma-Reforger-Script-Diff` repository. `generation/` is initialized and
maintained by Duct Tale and contains selected PAK files not supplied at the
same virtual path by the upstream repository.

`SourceCorpus::bohemia_repository_root()` returns `sources/repository`, and
`SourceCorpus::extracted_pak_repository_root()` returns `sources/generation`.
History lives in those two Git object databases instead of parallel working
directories. Separate roots make provider ownership explicit without asking a
caller to infer it from a shared parent path.

## Identity and freshness

The checked-out Bohemia commit message must be exactly a four-component numeric
game version such as `1.8.0.10`. That version is the public identity returned
by `SourceCorpus::identity()` and the sole generated-corpus freshness key.

`generation/corpus-manifest.json` records:

```json
{
  "game_version": "1.8.0.10",
  "repository_commit": "b46bdd8f4932f3a256c765f93a44417996a6da73",
  "steam_signal": "appid=1874880;buildid=24548213;...",
  "file_count": 36469,
  "total_bytes": 120725137
}
```

The repository commit and Steam signal retain exact provenance. They do not
create directory identities and do not override the game-version freshness
decision. A clean generated repository whose validated manifest already names
the upstream game version returns `Reused`; a version difference produces and
commits a replacement and returns `Built`.

## Refresh and exclusion

Preparation holds `.lock` across both repositories and the generated
worktree. The first run clones Bohemia's repository and initializes the
generated repository. Later runs require clean worktrees, validate the
upstream remote, fetch it, and fast-forward the checked-out branch to its
configured upstream.

The exclusion set comes only from:

```text
git -C sources/repository ls-files -z -- scripts
```

Every tracked path is required to be UTF-8, has separators converted to `/`,
loses at most one leading `/`, and is validated as a safe host extraction
path. Case is unchanged. The resulting strings form an ordinal
`HashSet<String>`.

PAK selection evaluates the virtual path before `ArchiveScoped` adds the
archive namespace:

```text
selected extension + exact tracked path match -> skip
selected extension + no exact tracked match   -> extract
unselected extension                          -> skip
```

There is no content comparison, case folding, prefix rule, or equivalence
guess. Equal virtual paths from different PAK archives remain separate beneath
their archive-scoped destinations.

A refresh extracts a complete candidate tree into temporary staging. It then
re-reads the PAK path/length/modified-time snapshot and asserts that no emitted
virtual path belongs to the upstream exclusion set. Only a completed candidate
is mirrored into `generation/`; `.git` is preserved and every old working file
absent from staging is removed. This deletion is required when a path moves
from PAK ownership to the upstream repository.

Publication moves the staged tree into its permanent checkout, writes its
manifest, and records a
pending-finalization marker inside generated `.git`. At that point both
permanent provider roots are complete and safe for filesystem search. The
same lock-holding preparation then runs `git add -A`, commits as `Import
Reforger <version> corpus`, and creates a lightweight `<version>` tag. Git
finalization changes only generated repository metadata, not the published
working files.

A tag is never moved. Failure before the pending marker restores the prior
generated index and worktree. Failure after that marker leaves the searchable
working files intact and keeps the marker so the next preparation can resume
Git finalization without extracting again. The marker is removed only after a
clean commit and tag are verified. Temporary staging is never historical
storage.

## Historical diffs

Generated resource changes are ordinary version-tag diffs:

```text
git -C sources/generation diff 1.7.0.54..1.8.0.10
```

The matching script change comes from the upstream commit range:

```text
git -C sources/repository diff <older-commit>..<newer-commit>
```

The division is intentional: Bohemia's repository owns tracked script history;
the generated repository owns prefab, configuration, layout, material,
particle, audio-definition, and other selected PAK-resource history.

## Selected source formats

The sorted, case-insensitive extension filter is `.acp`, `.ae`, `.aex`, `.afm`,
`.agf`, `.agr`, `.asi`, `.ast`, `.asy`, `.aw`, `.bt`, `.c`, `.conf`, `.ct`,
`.emat`, `.et`, `.gamemat`, `.imageset`, `.json`, `.layout`, `.pap`,
`.physmat`, `.ptc`, `.ragdoll`, `.sig`, `.siga`, `.styles`, `.txt`, and
`.vhcsurf`. Known binary formats remain excluded.

## Qualification

[LIVE] Reforger `1.8.0.10`, Steam build `24548213`, produced 6,568 tracked
upstream script files and 36,469 generated PAK files totaling 120,725,137
bytes. An ordinal virtual-path audit found zero duplicates. The two `.conf`
files below PAK `scripts/` paths remained generated because Bohemia does not
track them. Both repositories were clean, the generated commit message was
`Import Reforger 1.8.0.10 corpus`, and its HEAD carried tag `1.8.0.10`.

[LIVE] A second release preparation fetched the upstream repository, matched
the manifest version, and returned `Reused` without PAK discovery or
extraction. Searchable-handoff qualification is recorded in
[`CORPUS_REFRESH.md`](CORPUS_REFRESH.md).

## Design decision to make

- **G1 — API index provenance.** Decide whether a separate prepared script API
  artifact is useful beside the two-repository source corpus and, if so, what
  generates and versions it.
