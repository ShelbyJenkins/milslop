# Audio Config Projects (`.acp`)

What Workbench scripts can read and change in an `.acp`, tagged per the
[evidence policy](README.md#evidence-policy).

## What's known about the API surface [SRC]

`AudioEditor` has zero methods of its own:

```
sealed class AudioEditor: WBModuleDef {}
```

(`EnfusionScriptAPI/GameLib/generated/WorkbenchAPI/Modules/AudioEditor.c`).
Every method comes from `WBModuleDef`:

```
proto external bool            SetOpenedResource (string filename)
proto external BaseContainer   GetContainer      (int index=0)
proto external int             GetNumContainers  ()
proto external bool            Save              ()
proto external bool            Close             ()
proto external bool            ExecuteAction     (notnull array<string> menuPath, bool bKeepFocus=true)
proto external WorkbenchPlugin GetPlugin         (TypeName pluginType)
```

A script can open an ACP, get its live `BaseContainer`, change it and
`Save()`, but there is no audio-aware API at all. No `GetBanks()`, no node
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

Script cannot create a new Bank or Sound node this way: `BaseContainer` has no
`Clone()`, `BaseContainerList.Insert()` needs an existing container, and
`BaseContainerList.Clone()` is a shallow copy.

## What's genuinely unknowable from any script source [SRC]

The full unpacked script source doesn't name a single
Bank/Sound/Shader/Selector/Bus/Signal container class or var. Game logic
never references sound content structurally at all. The one config surface that touches ACPs,
`SCR_AudioSourceConfiguration`
(`scripts/Game/Systems/Sound/SCR_AudioSourceConfiguration.c`), holds
only an opaque `ResourceName m_sSoundProject` plus a freeform
`string m_sSoundEventName` — zero compile-time link to the ACP's actual
contents. The Bank/Sound/Shader schema lives entirely in the native editor's
container registration, unreachable from any script.

Consequence: the schema can only be learned by building a real `.acp` and
walking its containers in a running Workbench.

## Variable types [SRC]

`EnfusionScriptAPI/Core/generated/Containers/DataVarType.c`:

```
ARRAY=0, NULL=1, SCALAR=2, VECTOR2=3, VECTOR3=4, VECTOR4=5, MATRIX=6,
COLOR=7, INTEGER=8, TEXTURE=9, BOOLEAN=10, STRING=11, POINTER=12, FLAGS=13,
OBJECT=14, RESOURCE_NAME=15, SCALAR_ARRAY=16, VECTOR2_ARRAY=17,
VECTOR3_ARRAY=18, VECTOR4_ARRAY=19, MATRIX_ARRAY=20, COLOR_ARRAY=21,
INTEGER_ARRAY=22, TEXTURE_ARRAY=23, BOOLEAN_ARRAY=24, OBJECT_ARRAY=25,
RESOURCE_NAME_ARRAY=26
```

## Open: the ACP text grammar [SRC]

Is `.acp` the same Enfusion text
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

[LIVE] Neither stock call reads a registered `.acp`. With the Audio Editor
closed, `GetResourceInfo` refused it as an unsupported
`AudioProjectResourceClass` and `GetPrefabChildInfo` found no node. Script
`BaseContainerTools.LoadContainer` returned no valid container either. None
of the three opened the Audio Editor.

[LIVE] The saved file is plain text. A project with one bus reads
`AudioClass { buses { BusClass "1031" { id 1031 name "Bus 1" version 7 tl -1 -1 } } version 2 }`.
