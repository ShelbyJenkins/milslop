# Source-corpus refresh

Evidence level: [LIVE] against Arma Reforger `1.8.0.10`, Steam build
`24548213`.

The `enfusion_logistics::game_data` source corpus combines Bohemia's tracked
script repository with selected files from the installed PAKs. Its history is
retained by Git, while one
working checkout of each repository remains below the permanent `sources/`
root.

Run the release driver to prepare the application corpus and report its phase
transitions:

```text
cargo run --release -p duct-ops-enfusion --bin corpus_refresh
```

`--corpus-dir <absolute-path>` selects a scratch corpus instead. Use a release
build when qualifying extraction, publication, or Git-finalization behavior.

## Qualified corpus

The installed content signal was:

```text
appid=1874880;buildid=24548213;depots=1874881:752542635602627588,1874882:1650233779375073015
```

The upstream repository resolved to commit
`b46bdd8f4932f3a256c765f93a44417996a6da73`, whose complete commit message is
`1.8.0.10`.

| checkout | qualified state |
| --- | ---: |
| upstream tracked paths below `scripts/` | 6,568 |
| upstream tracked `.c` files | 6,568 |
| generated PAK files | 36,469 |
| generated PAK bytes | 120,725,137 |
| exact upstream/generated virtual-path overlaps | 0 |

Both worktrees were clean. Generated HEAD was commit
`f65c4df64795a218deff4cac929164c415317eda` with message `Import Reforger
1.8.0.10 corpus` and tag `1.8.0.10`.

The two generated files whose PAK virtual paths remain below `scripts/` with a
non-`.c` extension are:

```text
scripts/Game/Building/CampaignBuildingCompositionOutline.conf
scripts/Game/UI/Menu/ValidateRepair/AddonLineValidateStates.conf
```

They remain because neither exact path is tracked by Bohemia's repository.

## Searchable handoff

A cold build extracts into temporary staging and does not expose partial
files. Publication then replaces the generated checkout by moving the
completed top-level staged entries within the corpus directory, preserving
generated `.git`. It writes the manifest and a pending-finalization marker
inside `.git` before reporting `Searchable`.

At `Searchable`, the host operation returns `ready` with two absolute paths:

```text
source_roots.bohemia_repository
source_roots.extracted_pak_repository
```

Its nested `extracted_pak_git.status` is `finalizing`. Both roots are stable
for filesystem search and reads; generated Git diffs, commits, and tags are
not promised until that state becomes `complete`. The same background worker
retains the corpus lock, stages the generated checkout, commits it, creates
the game-version tag, verifies a clean worktree, and removes the marker.
Synchronous preparation and the release driver continue waiting for those Git
steps and preserve their strict `Built` or `Reused` result.

[LIVE] During a cold preparation, the pending marker was present at the
`Searchable` observation. A concurrent `rg` read a class from the returned
Bohemia root and an extracted configuration from the returned PAK root while
Git finalization was still running. Completion removed the marker, left the
generated checkout clean, and produced the expected commit and `1.8.0.10`
tag.

[LIVE] A subsequent release preparation fetched and fast-forwarded the
upstream repository, matched the generated manifest version, and returned
`Reused` without PAK discovery or extraction.

## Identity guarantee

The public identity is the validated upstream game version, not a content
hash. `repository_commit` and `steam_signal` remain in the manifest for exact
provenance. Generated history is addressed by its Git commits and version
tags; script history remains addressed by commits in Bohemia's repository.

During a build, the PAK path, length, and modified-time snapshot must remain
unchanged between discovery and publication. The builder also audits that no
emitted PAK virtual path belongs to the upstream tracked-path exclusion set.
These checks protect one refresh execution; they do not redefine the public
game-version identity as a byte-level archive digest.

## Not yet qualified

- A real transition from one installed game version to the next, including
  the resulting generated Git diff and pack efficiency.
- Recovery from a process termination during worktree replacement, commit, or
  tag creation.
- Concurrent first-time clone and first generated commit from independent
  processes, beyond the central lock's static contract.
