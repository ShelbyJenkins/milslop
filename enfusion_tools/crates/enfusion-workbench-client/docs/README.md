# Workbench Automation Surfaces — Doc Set

Reference documentation for every automation surface the Arma Reforger
Workbench (`ArmaReforgerWorkbenchSteamDiag.exe`, Enfusion engine) exposes,
written for implementing the `enfusion-workbench-client` Rust library.

The doc set is grounded in primary evidence. Claims retained from earlier
sessions carry the `[PRIOR]` tag and must be re-verified before use.

## The surfaces

| Doc | Surface | Transport |
|---|---|---|
| [NET_API.md](NET_API.md) | The stock NET API: engine natives and stock script handlers | TCP `127.0.0.1:5775`, proprietary framing |
| [HELPER_HANDLERS.md](HELPER_HANDLERS.md) | The helper add-on's `EWC_*` scene-CRUD handlers (the script route) | same socket/framing; requires the add-on loaded via `-addons` |
| [URI_SCHEME.md](URI_SCHEME.md) | `enfusion://` deep links | Windows URL protocol / `-uri` flag |
| [HOST_STATE.md](HOST_STATE.md) | Registry settings, profile dir, logs, temp mirrors — everything readable/writable on disk | filesystem + registry |
| [AUTOMATION_TARGETS.md](AUTOMATION_TARGETS.md) | Behavior catalog: every operation worth exposing through the library, routed native-first | (all of the above) |

The launch-domain references moved to the launch backend with the spawn
path: [`LAUNCH_ARGS.md`](../../enfusion-logistics/docs/LAUNCH_ARGS.md)
(flags, roots, boot sequencing) and
[`LSP.md`](../../enfusion-logistics/docs/LSP.md) (the language-server
endpoint) live in [`enfusion-logistics/docs/`](../../enfusion-logistics/docs/README.md).
Their claims still carry this doc set's evidence tags.

The [payload list](../src/primitives/enforce/installed/helper/payload.rs) maps each
embedded source to its installed path. The [crate design](../DESIGN.md#ownership)
explains how the launcher and client share responsibility for the helper.

## Evidence policy

Record the behavior, refusals and unknowns in the document for that surface.
Tag each claim with how it was established. Keep run-specific results and
logs in the review session, pull request or issue where they will be used.

**[LIVE]** qualifies behavior observed by driving Workbench. Static checks
based on `[SRC]` or `[HELPER-SRC]` can verify how the library implements the
handler contract.

| Tag | Meaning |
|---|---|
| **[LIVE]** | Executed against a running Workbench; the claim states what came back. Strongest evidence. |
| **[SRC]** | Read from the shipped Enforce Script sources unpacked from the current Steam install's paks. Authoritative for supported handler schemas and logic; callable source alone does not make a handler part of Duct's contract. |
| **[HELPER-SRC]** | Read from the checked-in helper source under `helper-addon/`, `src/primitives/enforce/installed/scripts/`, `src/editors/` or `src/operations/scripts/`. This proves the declared handler shape, not live behavior; `[LIVE]` is still required for runtime claims. |
| **[UNVERIFIED]** | Exists (flag, string, mechanism) but semantics were not confirmed. |
| **[PRIOR]** | Carried from pre-2026-08-08 research. Operationally important but not re-verified by this doc set — verify before relying. `LAUNCH_ARGS.md` additionally uses **[PRIOR-VERIFIED]** for recorded runs with exit-code evidence and **[WIKI]** for Bohemia's startup-parameters page. |

### Which document a fact goes in

A fact lands in the document for its surface — `NET_API.md` for a stock
handler, `HELPER_HANDLERS.md` for a helper handler, `HOST_STATE.md` for
on-disk and registry state, and the launcher's `LAUNCH_ARGS.md` for a
flag. That is where both halves belong: what works, and equally what
refuses, hangs, or is hazardous.

[AUTOMATION_TARGETS.md](AUTOMATION_TARGETS.md) is a route catalog, so it
carries **positive signals only** — it answers "what do I call to do X". A
behavior with no working route earns no row there; the surface doc is where
that absence is explained.

## Environment facts (this machine)

| | |
|---|---|
| Workbench exe | `D:\SteamLibrary\steamapps\common\Arma Reforger Tools\Workbench\ArmaReforgerWorkbenchSteamDiag.exe` |
| Base game addons root | `D:\SteamLibrary\steamapps\common\Arma Reforger\addons` |
| Base game gproj | `…\Arma Reforger\addons\data\ArmaReforger.gproj` |
| Default profile | `%USERPROFILE%\OneDrive\Documents\My Games\ArmaReforgerWorkbench\profile` |
| Logs | `…\My Games\ArmaReforgerWorkbench\logs\logs_<YYYY-MM-DD_HH-MM-SS>\console.log` |
| Temp mirror | `%LOCALAPPDATA%\Temp\Arma Reforger Workbench\Projects\<ProjectId>\` |
| NET API | `127.0.0.1:5775` (enabled on this machine) |
| LSP | `127.0.0.1:5776` (enabled on this machine, 2026-08-08) |
