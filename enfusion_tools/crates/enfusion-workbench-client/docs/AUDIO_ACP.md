# Audio Config Project (ACP) automation — research and plan

`wb_audio`: read and maintain RainbowVeil's `.acp` Bank contents without
manual Audio Editor GUI work. No implementation exists in any repo — this
document is the complete research record, evidence-tagged per the
[doc-set convention](README.md#evidence-policy).

*Original research and plan: 2026-08-05, `reforger-forge-mcp` (the
pre-duct-tale JS/TS server), filed there as
`docs/plans/2026-08-05-wb-audio-acp-tool.md`. Reevaluated: 2026-08-11,
against the full unpacked Enforce Script source (~6,400 `.c` files) and this
crate's current shape. Both passes are folded into one document below rather
than kept as separate dated files, since the second pass revises rather than
replaces the first.*

## Why this matters

RainbowVeil (`enfusion_addons/RainbowVeil` in this repository) is a
play-area-boundary add-on. It bundles 41 compressed OGG recordings under
`Sounds/RainbowVeil/{noise,noise_long,voice,voice_long}` — its own README
calls this "an unwired source library for future audio work, not runtime
environmental effects or radio stations." Two designed features are blocked
on wiring it up:

- **Environmental noise** (`docs/rules/NOISE_ENV.md` in that add-on) — a
  persistent low-volume background bed per zone excursion, and short clips
  at randomized intervals/positions within an authored depth range. Not yet
  designed into a stable contract.
- **Spooky radio stations** (`docs/rules/RADIO_VOICES.md` in that add-on) —
  the more fully designed target: discoverable synthetic stations
  broadcasting synchronized prerecorded audio over ordinary in-game radios,
  plus a hidden receiver assigned on zone entry whose gain fades in with
  zone depth via `RV_SpookyGain`, an external signal authored in a
  receiver-side ACP. Every station definition needs an "ACP sound-event or
  bank mapping"; that doc names the blocker directly: "Selection, licensing
  review, loudness normalization, resource import, and mapping into actual
  sound events are implementation work."

Both features stall on the same manual step: dragging each of 41+ files into
a Bank node by hand in the Audio Editor, with no diff, audit, or regenerate
path. `wb_audio` is scoped to remove that step — not to build the station
scheduler or environmental trigger logic themselves.

## What's known about the API surface [SRC]

`AudioEditor` has zero methods of its own:

```
sealed class AudioEditor: WBModuleDef {}
```

(`EnfusionScriptAPI/GameLib/generated/WorkbenchAPI/Modules/AudioEditor.c`)
— confirmed identically by both the original `data/api/enfusion-classes.json`
extract and the full unpacked source. Every method comes from `WBModuleDef`:

```
proto external bool            SetOpenedResource (string filename)
proto external BaseContainer   GetContainer      (int index=0)
proto external int             GetNumContainers  ()
proto external bool            Save              ()
proto external bool            Close             ()
proto external bool            ExecuteAction     (notnull array<string> menuPath, bool bKeepFocus=true)
proto external WorkbenchPlugin GetPlugin         (TypeName pluginType)
```

So the premise holds — open an ACP, get its live `BaseContainer`, mutate,
`Save()` — but there is no audio-aware API at all. No `GetBanks()`, no node
enumeration, no connection list. Every read and write is generic
`BaseContainer` reflection:

```
GetClassName / GetName / SetName
GetNumVars / GetVarName(i) / GetDataVarType(i) / GetUIWidget(i) / GetLimits(i) / GetEnumValues(i)
Get(varName, out void val)  /  Set(varName, void val)
GetObject / SetObject
GetObjectArray -> BaseContainerList  /  SetObjectArray
GetNumChildren / GetChild(n) / GetParent
```

`BaseContainerList`: `Get(i)`, `Set(i, c)`, `Insert(c, index=-1)`,
`Remove(c)`, `Count()`, `Clone()`.

This makes a live handler a reflection walker first and an audio tool
second — but it's also exactly the "inspect the schema the current
Workbench actually loaded" property that makes a live handler safer than an
external text generator working from a guessed schema.

## What's genuinely unknowable from any script source [SRC]

Neither the original `data/api/enfusion-classes.json` extract nor the full
unpacked script source names a single Bank/Sound/Shader/
Selector/Bus/Signal container class or var. This isn't a gap that more
source-reading closes — game logic never references sound content
structurally at all. The one config surface that touches ACPs,
`SCR_AudioSourceConfiguration`
(`scripts/Game/Systems/Sound/SCR_AudioSourceConfiguration.c`), holds
only an opaque `ResourceName m_sSoundProject` plus a freeform
`string m_sSoundEventName` — zero compile-time link to the ACP's actual
contents. The Bank/Sound/Shader schema lives entirely in the native editor's
container registration, unreachable from any script.

Consequence: the schema can only be learned by building a real `.acp` and
running a live `describe` walk against it. **As of 2026-08-11, no project of
ours had an `.acp` file.** This is still the hard gate.

## Resolved since the original plan [SRC]

`DataVarType`'s members were absent from the original JSON extract — the
2026-08-05 plan had to design the `describe` walker around blind-probing raw
ints against typed locals in a fixed order. The full source
(`EnfusionScriptAPI/Core/generated/Containers/DataVarType.c`) has the whole
named enum:

```
ARRAY=0, NULL=1, SCALAR=2, VECTOR2=3, VECTOR3=4, VECTOR4=5, MATRIX=6,
COLOR=7, INTEGER=8, TEXTURE=9, BOOLEAN=10, STRING=11, POINTER=12, FLAGS=13,
OBJECT=14, RESOURCE_NAME=15, SCALAR_ARRAY=16, VECTOR2_ARRAY=17,
VECTOR3_ARRAY=18, VECTOR4_ARRAY=19, MATRIX_ARRAY=20, COLOR_ARRAY=21,
INTEGER_ARRAY=22, TEXTURE_ARRAY=23, BOOLEAN_ARRAY=24, OBJECT_ARRAY=25,
RESOURCE_NAME_ARRAY=26
```

A `describe` walker can switch on named constants from the first run instead
of probing `string`/`int`/`float`/`bool`/`vector` blind.

## New evidence on the ACP text-grammar question [SRC], still open

The original plan flagged an open question: is `.acp` the same Enfusion text
grammar as `.gproj`/`.et`/`.ct`/`.conf`/`.layer` (which would let a
text-format parser generate ACP structure offline, not just read it live)?
The Logistics source corpus groups `.acp` with `.conf`, `.ct`, `.et` and
`.layout` as plain-text source. The grammar still needs a round-trip check
with a real `.acp` file. [Source classification](../../enfusion-logistics/src/game_data/source_corpus.rs)

## The native-first route is closed

The library uses the helper for operations unavailable through stock NET API
handlers. Two stock calls already read nested containers for other resource
types without opening an editor. [Automation routes](AUTOMATION_TARGETS.md)

- `GetResourceInfo { path, expandResource }` — generic resources return
  `ClassName` + vars with zero editor opened.
- `GetPrefabChildInfo { resourceName, childIdx[], expandResource }` — walks
  container children by index path and returns the reached node as JSON
  without opening any editor.

The original 2026-08-05 plan assumed every `wb_audio` action, including
read-only `describe`, would call `AudioEditor.SetOpenedResource` — opening
the live editor document and requiring the same document-switch guard as a
mutation.

[LIVE] Neither stock call reads a registered `.acp`. With the Audio Editor
closed, `GetResourceInfo` refused it as an unsupported
`AudioProjectResourceClass` and `GetPrefabChildInfo` found no node. Script
`BaseContainerTools.LoadContainer` returned no valid container either. None
of the three opened the Audio Editor.

[LIVE] The saved file is plain text. A project with one bus reads
`AudioClass { buses { BusClass "1031" { id 1031 name "Bus 1" version 7 tl -1 -1 } } version 2 }`.

`syncBankSamples` almost certainly still needs a helper handler regardless —
mutating a `BaseContainer` and calling `Save()` has no native route. If so,
bind the handler to its target (identity verified before *and* after
opening, native-modal watchdog)
rather than the old JS/TS server's string-matching `documentSwitch`
allowlist — that pattern doesn't exist in this codebase's session model.

## The plan (mechanics still valid, carried forward from 2026-08-05) [PRIOR]

### 1. Build the specimen ACP by hand

In Audio Editor, create `Sounds/RainbowVeil/RV_EnvironmentalNoise.acp` with
the minimum that exercises every shape the tool touches: one Bank node
(`RV_ENV_BANK_BEDS`) holding **at least two** samples from `noise_long/`
(two, not one — it's the only way to distinguish a repeated-scalar layout
from an object-array layout) with selection mode Random, infinite loop on,
non-default volume; one Sound node wired to that Bank; one signal input
node. This file is both the discovery specimen and the test fixture. **Not
yet done.**

### 2. `describe`, and freeze the schema (the gate)

Walk `AudioEditor.GetContainer(0)` recursively: for each container, emit
`{ path, className, name, depth }`; for each var, emit
`{ path, varName, rawType, uiWidget }` and recurse `GetObject`/
`GetObjectArray`. Flatten to parallel arrays for the wire — no nested
`OnPack()`. Cap recursion depth and node count. Require an exact active
project match before opening anything; the low-level stock wrappers do not
provide that authorization boundary.

Also answers, as a side effect of running `describe` against the Step 1
specimen:

- **Node/port ID scope** — copy the specimen to a second filename, register
  both, `describe` both. Identical IDs that both load ⇒ file-scoped IDs ⇒
  template-file copying is a safe preset mechanism. Rejected/renumbered copy
  ⇒ IDs are global ⇒ that mechanism is dead.
- The real sound resource class name, via whatever the `GetResourceInfo`
  equivalent reports for a `.ogg` in `noise_long/` (replaces the unverified
  `SNDResourceClass` guess from the original proposal).

**Do not write mutation code before this run's output names the Bank
container class, the samples var, and the sample-entry container class.**

### 3. `inspect` and `validate`

Projections over the same walk, not second walkers. `inspect`: Banks (name,
sample count, paths, selection mode, loop, volume), Sound events (name,
trigger, spatialization), node count; connection topology only if the walk
actually surfaces it. `validate`: sample references that resolve to no
registered resource, sample references whose class isn't the sound class
from Step 2, duplicate Sound event names, Banks over the 1024-sample limit,
empty Banks. Defer any check connection topology would be needed for.

### 4. `syncBankSamples`

Fail closed at each step: require exact active project + not Play mode →
`SetOpenedResource` → `GetContainer(0)` → find **exactly one** container
matching `bankName` (zero or more than one refuses, naming what was found)
→ resolve every requested sample through the resource manager, any
unresolved refuses the *whole* operation (no partial writes) → refuse any
resolved resource whose class isn't the sound class → mutate only the
Bank's samples list → re-read and verify post-state → `Save()`, refuse on
false → return a receipt (added/retained/removed). `sampleFolder` → explicit
sample list resolution stays off the live side entirely (glob + sort
happens before the call; the handler never enumerates directories).

### Preset graph structures — template-file copying is the primary path

Authoring new graph *structure* (a new Bank+Sound pair) through the live
reflection API is a dead end — confirmed 2026-08-11 by reading full class
definitions instead of trusting the original incomplete extract:
`BaseContainer` has no `Clone()`; `BaseContainerList.Insert()` requires an
already-existing container; `Managed.Clone()` (what `BaseContainerList`
inherits) is explicitly documented as a **shallow** copy, so cloning a list
duplicates the wrapper, not its contents; `WorkbenchPlugin` (reachable via
`WBModuleDef.GetPlugin`) is four menu-click event hooks with no container
capability of its own. This isn't an Audio Editor gap either — `ParticleEditor`,
`AnimEditor`, `BehaviorEditor`, and `ProcAnimEditor` are all the identical
empty `WBModuleDef` shell. It's a uniform, deliberate design across every
node-graph editor Bohemia ships.

One narrower live avenue remains technically open, not closed:
`ExecuteAction` on a specific, pre-vetted Audio-Editor menu path (e.g. a
canvas context-menu "Add Bank" action), using the allowlisted module primitive
[`EWC_ModExecuteAction.c`](../src/primitives/enforce/installed/scripts/EWC_ModExecuteAction.c).
This crate does not carry the old JS/TS server's blanket refusal of
`ExecuteAction` — only
of exposing it as an arbitrary caller-supplied passthrough. But the exact
menu path isn't in any script source (UI-only), and it's unverified whether
a canvas right-click context menu even goes through the same native menu
system `ExecuteAction` walks for a File/Edit dropdown. **Not required** —
see below.

Two file-based mechanisms sidestep live node creation entirely, and the
first is sufficient for both designed features without the `ExecuteAction`
question ever needing an answer:

- **Template-file copying (primary path)** — hand-build `_TEMPLATE_*.acp`
  once, copy → register → `syncBankSamples` → `validate`. No new handler
  code, no live-modal risk, reuses only already-confirmed-safe operations.
  Gated on one cheap question: are node/port IDs file-scoped or global
  (Step 2's Q2 test below). The usual objection — "one preset instance per
  file" — doesn't bite either real use case: environmental noise wants
  exactly one shared background-bed Bank, never copied at all; radio
  stations want N distinct stations that each already need their own
  transmitter entity and frequency in game logic, so one-file-per-station is
  the natural unit, not a workaround.
- **Text-level generation (secondary, optional)** — if the ACP text-grammar
  question above resolves yes, generate structure offline and verify it
  live through `describe`/`validate`. Only worth building if template-copying
  proves insufficient — e.g. a feature that needs many Banks inside one
  shared file.

### Deferred / ruled out

- **`.snd` conversion** via `ExecuteAction` — unvetted, not ruled out by
  policy. This crate doesn't blanket-refuse `ExecuteAction` the way the old
  JS/TS server did; it already uses specific, hardcoded, pre-vetted paths
  live (see above). Deferred because nobody has found and vetted the actual
  conversion menu item yet — the same bar every existing `ExecuteAction` use
  already cleared — not because the mechanism is off-limits.
- **Connection topology editing** — node/port IDs and connection containers
  are undocumented internals; read them if `describe` surfaces them, don't
  write them.
- **In-engine node construction via the live reflection API** — ruled out;
  confirmed against the full source, not just the original incomplete
  extract (see *Preset graph structures* above). The narrower
  `ExecuteAction`-on-a-specific-menu-path avenue is unresolved but not
  needed — template-file copying is the primary path and doesn't require it.
  Revisit only if template-copying proves insufficient.

## What's unresolved for *this* codebase specifically

The 2026-08-05 plan's wiring step (tool registration, session-controller
allowlist entry, manifest regeneration) named `reforger-forge-mcp` JS/TS
files that don't exist here. This crate split's actual routing —
`workbench-client-enfusion` method, `duct-ops-enfusion` admission class,
whether `describe`/`inspect`/`validate` end up native or helper tier — is
undesigned. Don't guess it before Step 2's live run answers the
native-first question above; a helper-tier design written against the wrong
answer is wasted work.

## Next concrete action

1. Build the Step 1 specimen ACP (needs a live Workbench — do not launch one
   without asking first).
2. Copy it to a second filename and register both — the Q2 test that gates
   template-file copying, the primary preset mechanism (*Preset graph
   structures* above). Cheap, and it blocks that mechanism until answered.
3. Decide the helper-handler shape for the reads the stock calls refuse.

## References

- Prior art for editor-free container reads: `GetPrefabChildInfo` and
  `GetResourceInfo` in [`NET_API.md`](NET_API.md)
- Original plan (separate repo):
  `reforger-forge-mcp/docs/plans/2026-08-05-wb-audio-acp-tool.md`
- RainbowVeil motivation:
  `enfusion_addons/RainbowVeil/docs/rules/NOISE_ENV.md`,
  `enfusion_addons/RainbowVeil/docs/rules/RADIO_VOICES.md`
