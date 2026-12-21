# enfusion-logistics PAK module

## Role

The `enfusion_logistics::pak` module owns structural Enfusion PAK operations.
It discovers, opens, enumerates, verifies, extracts, and writes archives while
retaining physical archive provenance and exact virtual paths.

The module does not assign game meaning to an archive or entry. Extension
selection, text validation, load order, override policy, search documents, and
derived-cache identity belong to the sibling `game_data` module or external
consumers.

The default `pak` feature gates this module and its parser, memory-mapping, and
hashing dependencies. The `cli` feature implies `pak`; the retained
`game-data-pak` executable is the command-line presentation of this module.

## Archive identity

Archives remain separate. Equal virtual paths in different archives remain
distinct and retain their physical source.

Discovered archives use their path relative to the discovery root as an
extraction namespace. Callers opening arbitrary archives may provide explicit
namespaces. A multi-archive extraction may derive namespaces from unique
archive filenames, but ambiguity is an error.

## Extraction

The natural single-archive layout places each entry at its virtual path below
the output root. Multi-archive extraction scopes each entry below its archive
namespace. Consumers may require archive scoping for a single archive when a
stable multi-archive-compatible layout is needed.

Extraction validates the complete output plan before writing. Virtual paths
must remain relative after their leading archive slash, every host component
must be representable without modification on Windows, destinations must
remain below the new output root, and case-insensitive file or directory
collisions are errors. Applying the Windows boundary on every host keeps a
strict extraction tree portable across supported development machines.
Windows component legality is shared with launch-path validation at the crate's
host boundary. PAK virtual paths and launch paths remain distinct domain types.

Unsafe names are rejected with their archive and exact virtual path. They are
never sanitized. Reversible escaping may be added as a separate extraction
mode without changing archive reads.

Files are created without replacement and their copied byte counts must match
the advertised decompressed lengths. Deterministic path order makes repeated
extractions reproducible. Staged publication is available when a caller needs
the completed tree to appear through one rename.

Public extraction totals use the crate's `ByteSize`; presentation layers choose
SI or IEC rendering explicitly. An optional manifest records archive namespace,
exact virtual path, extracted relative path, exact integer decompressed length,
and an optional decompressed SHA-256 digest. The manifest describes
representation and provenance, not game policy, and retains format revision 1.

## Writing

The core writer accepts explicit virtual paths, declared lengths, and entry
readers. It writes deterministic uncompressed archives and rejects duplicate
paths, file-directory conflicts, length mismatches, format overflows, and
existing outputs.

Directory packing is a convenience for trees whose relative paths directly
represent one archive. It rejects links, reparse points, unrepresentable PAK
names, source changes during writing, and destinations inside the source tree.

The writer does not infer archive precedence, content type, or semantic
metadata from a directory.

## Consistency

Opened archives are snapshots over memory-mapped files. Verification compares
physical length and modified time before and after a batch operation. Callers
must keep archives quiescent because those checks cannot prevent every
concurrent rewrite.

## Qualification

The PAK format is not ours and is not documented to us, so every structural
claim this module makes is qualified against the archives Bohemia actually
ships. `tests/live_pak.rs` runs against an installed game's addons directory
for that reason, and a reader change is proven by reading real archives before
it is committed.

Archives this module writes itself are the exception: round-tripping our own
output proves the writer is self-consistent, which is worth having and is not
evidence about the format. Suites built on synthesized archives are the
regression net over the plan validation, path rules, and error taxonomy above,
written after the live read established what the format does.
