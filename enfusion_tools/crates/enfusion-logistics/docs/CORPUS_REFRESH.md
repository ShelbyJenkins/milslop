# Source-corpus refresh

The `enfusion_logistics::game_data` source corpus combines Bohemia's tracked
script repository with selected files from the installed PAKs. Its history is
retained by Git, while one
working checkout of each repository remains below the permanent `sources/`
root.

Run `duct-ops search prepare` to build or reuse the corpus.

A generated file can keep a PAK virtual path below `scripts/` when Bohemia's
repository does not track that exact path. The known cases are `.conf` files.

## Searchable handoff

A cold build extracts into temporary staging and does not expose partial
files. Publication then replaces the generated checkout by moving the
completed top-level staged entries within the corpus directory, preserving
generated `.git`. It writes the manifest and a pending-finalization marker
inside `.git` before reporting `Searchable`.

`Searchable` is a progress phase of the library. Both roots are then stable
for filesystem search and reads; generated Git diffs, commits, and tags are
not promised until preparation returns. Under the same corpus lock, it
stages the generated checkout, commits it, creates the game-version tag,
verifies a clean worktree, and removes the marker.

`duct-ops search prepare` waits for those Git steps. It returns `built` or
`reused` with two absolute paths:

```text
source_roots.bohemia_repository
source_roots.extracted_pak_repository
```

[LIVE] During a cold preparation, the pending marker was present at the
`Searchable` observation. A concurrent `rg` read a class from the returned
Bohemia root and an extracted configuration from the returned PAK root while
Git finalization was still running. Completion removed the marker, left the
generated checkout clean, and produced the expected commit and game-version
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
