# LSP Surface — Enforce Script Language Server, TCP 127.0.0.1:5776

A standard Language Server Protocol server embedded in the Workbench, fully
exercised live on 2026-08-08. It is **separate from the NET API socket** and
uses standard LSP framing, not the Pascal-string protocol. Evidence tags: see
[README.md](README.md).

Logistics configures the per-instance LSP port for managed launches. The
Workbench client checks that listener when the launch enables it. Native
script compilation uses the [NET API](../../enfusion-workbench-client/docs/NET_API.md).

## 1. Enabling [LIVE]

Off by default. Three switches, the third being the one that matters for
managed instances:

- Options → Workbench → **"Language Server Protocol — allows extern text
  editors"**, or
- registry: `LSP_Enabled = "1"` (REG_SZ) under
  `HKCU\SOFTWARE\Bohemia Interactive\Arma Reforger Workbench\Workbench`;
  port override via `LSP_Port` (default **5776**), or
- **the launch settings file**, exactly like `NetAPI_Port`.

Verified: setting the registry value and launching brought 5776 up.

### The settings file controls it per instance [LIVE 2026-08-14]

`LSP_Enabled` and `LSP_Port` behave like `NetAPI_Enabled`/`NetAPI_Port`: a
managed launch can set them in the generated `[Workbench]` settings file it
hands the engine, and the engine honors them for that instance alone.

The probe was built so the registry could not explain the result. The machine
had `LSP_Enabled=1` and **no** `LSP_Port`, so the default was 5776; the
generated settings file asked for **5799** instead. Observed:

- **5799 listening, owned by the Workbench process itself** — the same pid that
  owned that instance's NET API port. **5776 was not listening.** The port
  moved because the file said so.
- The socket answered a real `initialize` handshake, identifying as
  `Enforce Script` 0.0.1 (section 2).
- The engine's **own rewritten effective-settings dump preserved both keys**,
  beside the NET API ones:

  ```ini
  NetAPI_Enabled=1
  NetAPI_Port=5775
  AutoRebuildScripts=0
  LSP_Enabled=1
  LSP_Port=5799
  ```

That last point is what makes a per-instance LSP endpoint *provable* rather
than merely requested: the same rewritten file that already proves
`AutoRebuildScripts=0` also carries the LSP endpoint, so readiness can require
an exact reserved port before recording launch provenance.

This retires the global-port assumption. A managed instance no longer has to
guess that a listener on 5776 belongs to it — which was never safe with
concurrent worktrees on one machine, since every instance would answer on the
same port.

## 2. Server identity and capabilities [LIVE]

`initialize` response, verbatim:

```json
{ "capabilities": {
    "textDocumentSync": { "change": 1, "openClose": true, "willSave": true,
                          "willSaveWaitUntil": false, "save": false },
    "completionProvider": { "triggerCharacters": ["."] },
    "hoverProvider": true,
    "typeDefinitionProvider": true,
    "definitionProvider": true,
    "implementationProvider": true,
    "diagnosticProvider": { "interFileDependencies": true,
                            "workspaceDiagnostics": false } },
  "name": "Enforce Script", "version": "0.0.1" }
```

`change: 1` = full-document sync: every `didChange` sends the whole text.

**Signature help was added after that capture** [LIVE 2026-08-14]. The same
`initialize` today returns one provider the 2026-08-08 record does not list:

```json
"signatureHelpProvider": { "triggerCharacters": ["("],
                           "retriggerCharacters": [","] }
```

Everything else in the block above is byte-identical. So the server gained a
sixth language capability between builds, and this file would have gone on
claiming five. For an agent writing Enforce Script, parameter signatures at the
open-paren are plausibly worth more than member completion — it is the one
capability here with no `search` equivalent at all, since a signature is
not something text search can assemble.

Untested: whether it answers usefully. It is advertised, not observed.

**The server validates client capabilities strictly enough to log.** An
`initialize` sending only `textDocument.hover.contentFormat` produced:

```text
NETWORK (W): Error during checking parameter 'completion' in UNNECESSARY
struct 'struct NetApi::CompletionClientCapabilities'
```

The handshake still succeeded. But a real client should send the full
`textDocument` capability set rather than the minimum, because a Workbench log
that always carries warnings is a log nobody reads when something genuinely
breaks.

## 3. Connection model [LIVE]

Unlike the NET API, **one socket serves the whole session**: initialize once,
open many documents, interleave requests. Server-initiated traffic arrives on
the same socket:

- `window/showMessage` — errors such as URI rejection. [LIVE]
- `textDocument/publishDiagnostics` — never observed firing this pass.

The lifecycle methods `initialize` and `initialized` work.

## 4. Document rules — the part that costs you a day if unknown [LIVE]

1. **`didOpen` validates the URI.** Accepted: plain
   `file:///C:/abs/path/….c` pointing at an **on-disk script file that
   belongs to a loaded addon**. Everything else — VFS-relative paths,
   URL-encoded drive letters, pak-only scripts (all of the base game) —
   is rejected with `window/showMessage: "Given file isn't valid: '<uri>'"`.
2. **Per-document methods materialize only after a successful `didOpen`.**
   Before that, `hover`/`diagnostic`/… hit the shared dispatcher as
   unknown functions (log: `Failed to call not existing Net API function
   'textDocument/hover'`) and the reply frame is unusable. Treat "method not
   found after didOpen" as "didOpen actually failed".
3. **Hover replies are `null` unless the client declares content formats.**
   Send `capabilities.textDocument.hover.contentFormat =
   ["markdown","plaintext"]` in `initialize`.
4. `languageId: "enforcescript"`.
5. Positions are 0-based line/character, standard LSP.

## 5. Verified feature behavior [LIVE]

These probes used the host component, now at
`enfusion_addons/MilSlopCore/addon/Scripts/Game/Runtime/MS_HostComponent.c`.

### definition / typeDefinition

`SCR_BaseGameModeComponent` at its use site resolved to its declaring file;
`GetGame()` resolved to `Scripts/Game/game.c:1397`. **Targets inside paks are
extracted on demand** to a per-project temp mirror:

```
%LOCALAPPDATA%\Temp\Arma Reforger Workbench\Projects\<ProjectId>\lsp\<relpath>
```

e.g. `…\Projects\MilSlopCore\lsp\Scripts\Game\game.c`. The reply URI
points into that mirror, so an external editor can open the result directly.
The mirror accumulates and persists across sessions.

### implementation = subclass search

`implementation` on a class name returns **one location per derived class**
(e.g. `SCR_BaseGameModeComponent` → `SCR_CacheManagerComponent`, …). A free
class-hierarchy index over the entire loaded script surface.

### hover

Signature plus doc comment, markdown-fenced:

```json
{ "contents": { "kind": "markdown",
    "value": "```enforcescript\nclass SCR_BaseGameModeComponent : ScriptComponent\n```  \nInterface for game mode extending components.  \nMust be attached to a GameMode entity." } }
```

### completion

Context-aware member completion (`this.` inside a class body returned that
class's members). Trigger character `.`; `triggerKind: 2` +
`triggerCharacter` works.

### diagnostic (pull)

Always answered `{"kind": "full", "items": []}` — including for a buffer
edited (`didChange`) to be syntactically invalid, and after `willSave`.
**The server does not compile the live buffer.** Diagnostics reflect
compiled state; actual validation goes through the NET API's
`ValidateScripts`. Treat `publishDiagnostics` as the plausible push channel
after real compiles (unconfirmed).

## 6. Rust client implementation notes

- Framing: `Content-Length: <n>\r\n\r\n<utf8 json>`; parse headers
  case-insensitively; a reply can be preceded by any number of notification
  frames — dispatch by `id`.
- Timeouts: definition/hover answered in well under a second on a warm
  instance; first call after project load may extract mirror files (disk
  write) — allow a few seconds.
- Map library methods directly to definition, subclasses (open any file that
  references the class, then request `implementation`), hover, and completion.
  All need only: registry enable + running Workbench + on-disk file in a
  loaded addon.
- To resolve mirror URIs back to VFS paths, strip
  `…/Projects/<id>/lsp/` — the remainder is the engine-relative path.
