# Source Access and Future Search Enhancement

Tantivy, BM25 ranking, persistent full-text indexing, and index-backed source
storage are not part of this design.

## Purpose

The source system exists to make selected game files available as one central
corpus composed of two ordinary working trees whose history is retained by
Git.

The crate does not search that tree on behalf of callers. Its source-corpus API
prepares or reuses the current checkouts and exposes separate permanent roots
for Bohemia's repository and extracted PAK files. The `duct-ops-enfusion`
`search` tool reports the background preparation state and hands both paths to
same-host callers when ready.

A later enhancement may add deterministic grep operations and a small local
LLM agent that uses those operations to identify useful source excerpts. The
LLM is a search coordinator and relevance judge, not the source of truth.

## Capability boundaries

| Capability | Availability | Behavior |
|---|---|---|
| Source-corpus mechanics | Available | Fetch the upstream scripts, prepare or reuse generated PAK resources, and expose both provider roots and the game-version identity. |
| Host source-path handoff | Available | Compose install discovery and background corpus preparation, then return both paths, identity, and extracted-PAK Git state through `search`. |
| Typed grep and bounded reads | Deferred | Search the corpus through a narrow Rust API and return exact matching lines with source provenance. |
| LLM-assisted search | Future | Let a local model issue searches, inspect candidates, request selected source ranges, refine queries, and return the most useful evidence. |

The source preparation and same-host path handoff exist. Typed searching and
model-assisted ranking remain deferred.

## Ownership

The responsibilities remain deliberately separated.

### PAK module (`enfusion_logistics::pak`)

The PAK module owns archive mechanics:

- discovering, opening, reading, and writing PAK archives;
- enumerating exact virtual paths;
- returning decompressed readers or bytes;
- retaining physical archive provenance;
- optional generic extraction that does not assign game-specific meaning.

It does not select searchable extensions, build a corpus, search source text,
or run an LLM.

### Game-data module (`enfusion_logistics::game_data`)

The game-data module owns deterministic source preparation:

- selecting the configured source formats;
- maintaining the upstream and generated Git working trees below an explicit
  output root;
- materializing archive-scoped PAK files absent from the upstream tracked-path
  set;
- preserving the source archive and exact virtual path for every emitted file;
- committing and version-tagging complete generated replacements;
- publishing a provenance manifest and game-version corpus identity;
- returning the two completed provider roots, file count, and byte count.

It does not rank results, summarize source, or decide which files answer a
question.

### Host operation layer

The host operation layer owns the background path-handoff operation. It
prepares or reuses the corpus and returns the information needed by a same-host
caller:

```text
source_roots.bohemia_repository
source_roots.extracted_pak_repository
extracted_pak_git
corpus_identity
file_count
total_bytes
```

The operation does not proxy searches or reads. Returning an absolute path is
useful only to an agent that shares the host filesystem; it does not grant a
remote or sandboxed agent access to that path.

The host operation layer may later own typed grep and bounded-read
operations. It remains transport-neutral. MCP and CLI layers only map their
transports onto those operations.

### LLM runtime

Any LLM-assisted search belongs in a separate host/runtime layer above the
deterministic source mechanics.

That layer owns:

- the local model and inference backend;
- the search-and-read workflow;
- tool-call validation and execution limits;
- context-window management;
- relevance decisions;
- deciding when enough evidence has been collected.

The PAK and game-data modules must remain usable without a model runtime.

## Current path-handoff behavior

The intended workflow is intentionally small:

```text
caller
  -> prepare or reuse source corpus
  -> receive the Bohemia and extracted-PAK roots plus corpus identity
  -> search and read either provider with caller-owned tools
```

A typical external agent can use:

- `rg` for literal or regular-expression searches;
- filesystem reads for surrounding context;
- an editor or language tool for navigation;
- its own context and relevance logic.

The generated PAK tree is archive-scoped. Equal virtual paths from different
PAKs remain separate. The handoff does not guess which archive overrides
another. A ready response may report extracted-PAK Git as `finalizing`: both
working trees are already complete and Git changes only generated repository
metadata from that point. Generated history commands and version tags become
ready when that nested state reaches `complete`.

The central working checkouts may advance during a later locked refresh; their
Git histories retain earlier versions. A version-changing refresh reports
`preparing` until both provider roots form the newly prepared corpus.

The returned corpus identity lets a caller associate its work with the
upstream game version. A long-lived caller must not assume that a path read
under one identity still has the same contents after a later refresh; exact
historical reads use the repositories' commits and tags.

## Current operation boundary

No search-specific public API is required for the first phase. The operation
returns the prepared corpus metadata rather than search results:

```text
search
    -> source_roots.bohemia_repository
    -> source_roots.extracted_pak_repository
    -> extracted_pak_git
    -> corpus_identity
    -> file_count
    -> total_bytes
```

The operation reports `preparing`, `ready`, `failed`, or `unavailable` rather
than blocking an MCP request through a clone or extraction. `ready` remains a
searchable result while its nested `extracted_pak_git` state is `finalizing` or
reports a finalization failure. The source-corpus mechanics expose only the
values needed to construct that result.

## Typed grep and bounded reads

A later phase may add a deterministic search API when external search becomes
inconvenient or when the local LLM needs constrained tools.

This is not a persistent index. It is a typed wrapper around grep-style
source scanning, likely using the reusable ripgrep crates in-process.

### Search request

The initial request should remain narrow:

```text
pattern
literal or regex mode
case behavior
optional archive filter
optional provider (`repository` or `generation`)
optional source-relative path prefix
optional extension filter
maximum returned hits
```

The API should not accept raw command-line flags or a general query language.

### Search result

Search returns one hit per matching line. Each hit carries enough provenance
to locate the exact source again:

```text
corpus identity
provider
working-tree relative path
repository commit, or generated archive-relative and virtual paths
one-based line number
matching line bytes or text
```

Search does not decide whether the file is useful. It reports exact lexical
matches.

A separate bounded-read operation retrieves selected source ranges by source
reference and line range. Search should not automatically return complete
files merely because one line matched.

### Search guarantees

The grep layer should remain deterministic:

- literal searches treat the query literally;
- regex searches use one documented regex syntax;
- filters are applied to validated working-tree paths and provider provenance;
- result and response sizes are bounded;
- duplicate virtual paths in different archives remain distinct;
- an empty result means no selected corpus file matched the executed query;
- no relevance score or semantic claim is attached to a hit.

## Future LLM-assisted search

The local LLM provides the judgment that lexical search intentionally lacks.
Its job is to decide which hits deserve more context and which evidence
should be returned to the caller.

The basic loop is:

```text
question
  -> choose one or more grep queries
  -> inspect matching lines and source references
  -> discard obvious noise
  -> request bounded source ranges from promising files
  -> search newly discovered identifiers or terminology
  -> finish with selected source evidence
```

For example, a question about respawning may begin with broad searches such
as `respawn` or `OnPlayerKilled`. Candidate files may reveal more precise
symbols, which the model then searches directly before reading their
implementations and callers.

### Agent actions

The model should operate through a small constrained action set:

```text
search
read
finish
```

`search` performs deterministic grep over the prepared corpus.

`read` retrieves a bounded line range from an exact source reference.

`finish` returns the selected evidence and, when useful, a concise
explanation of why it was selected.

The model does not receive arbitrary filesystem access through this workflow.
It receives only the typed source operations exposed by the host layer.

### Returned evidence

The useful output is normally a collection of source excerpts, not a list of
whole files and not only an LLM-authored summary:

```text
provider-specific source path
start and end line
source text
```

The local model may include a short explanation, but the original source text
and provenance remain the authoritative result. A downstream model or human
can inspect that evidence directly.

A complete file may be returned when it is small and the model determines
that the entire file is relevant. Whole-file reads are a decision made after
candidate inspection, not the default response to a match.

### Context-window management

Raw grep results and source reads can exhaust a model context window quickly.
The LLM runtime must therefore enforce explicit budgets rather than retaining
an unbounded transcript.

At minimum it should bound:

- search rounds;
- searches per round;
- hits returned by each search;
- matching lines retained per file;
- lines and bytes returned by each read;
- total tool-output bytes or estimated tokens;
- total model turns.

Older raw tool output should be replaced by compact structured research state
once the useful facts and references have been extracted. That state may
retain:

```text
original question
queries already attempted
confirmed useful source references
rejected files or leads
important identifiers discovered
open leads requiring another search or read
```

The runtime may use an agent or memory-management crate to implement the
loop, but no framework is selected by this document. The model backend,
context policy, and workflow framework remain replaceable implementation
details.

### Failure and fallback behavior

LLM enhancement must remain optional.

- If the model is unavailable, the corpus path handoff still works.
- If typed grep exists, callers can use it without the model.
- A model failure must not invalidate or rebuild the source corpus.
- Partial model output must not be presented as verified source evidence
  unless it includes the source references and text actually read.
- The model must not invent archive precedence, source locations, or
  declarations that were not returned by the deterministic tools.

## Corpus and source identity

Bohemia's repository and the installed PAKs remain the source inputs. The two
materialized working trees are replaceable checkouts whose history remains in
Git.

Search and LLM operations work against one prepared game version. Source
references should include or remain associated with that identity so stale
references are not silently resolved against a later checkout.

Every source reference carries provider-specific provenance:

```text
corpus identity
provider (`repository` or `generation`)
working-tree relative path
repository commit, or generated archive-relative and virtual paths
```

No search layer should flatten duplicate virtual paths or silently choose an
override winner.

## Non-goals

The following are not part of the current plan:

- Tantivy or another full-text database;
- BM25 ranking or document relevance scores;
- a persistent inverted, trigram, vector, or embedding index;
- storing a second normalized copy of every source body;
- document schemas, analyzer versions, or index migrations;
- semantic search without exact source verification;
- running model inference inside the PAK or game-data modules;
- allowing an LLM to mutate the prepared source corpus;
- exposing local filesystem paths to callers that cannot access the host;
- automatically resolving game or mod archive precedence;
- replacing returned source evidence with only an LLM summary;
- a general autonomous coding agent.

These can be reconsidered only after the path-handoff and grep-based
workflows are measured against real usage and a concrete limitation is
demonstrated.

## Future planning

The central two-repository corpus and host path handoff are available. Search
and file reads remain the responsibility of the same-host caller.

### Typed grep and bounded reads

- Define a narrow typed search request and result.
- Search only working files below the two returned provider roots, excluding
  both `.git` directories.
- Return exact matching lines with repository- or archive-specific provenance.
- Add bounded source reads using the same source references.
- Enforce result, read, and response-size limits.
- Verify behavior against direct `rg` searches over the same corpus.

### Model-assisted search

- Expose only search, read, and finish actions to the local model.
- Add strict round, byte, line, and token budgets.
- Preserve compact structured research state instead of unlimited raw
  history.
- Return selected source excerpts with provenance.
- Keep the raw grep and read operations usable independently of the model.

## Design decisions to make

The following decisions are intentionally postponed until the grep phase or
LLM phase begins:

- whether grep runs through ripgrep's Rust crates or an `rg` subprocess;
- the exact typed search and bounded-read contracts;
- the local model and whether it runs in-process or through a local service;
- the agent-loop or memory-management crate, if any;
- the context-window estimate and compaction policy for the selected model;
- maximum search rounds and evidence budgets;
- whether the final smart-search result returns excerpts only or excerpts
  plus a short model-authored explanation;
- whether additional prepared source providers, such as generated API
  reference material, participate in the same search workflow.

None of these decisions block the current path-handoff implementation.
