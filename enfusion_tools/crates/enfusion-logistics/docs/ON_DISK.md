# Workshop add-ons on disk

Evidence level: live-verified on 2026-08-10 against a client inventory and a
dedicated-server download root on Windows.

The game client's conventional add-on root is below the user's Documents
folder at `My Games\ArmaReforger\addons`. Windows known-folder resolution can
return an unredirected Documents path even when the active data is below a
OneDrive Documents folder. Discovery therefore compares the known folder,
OneDrive environment candidates, and the user-profile candidate. It selects a
single candidate using existing Reforger data as evidence and reports equally
supported candidates as ambiguous.

Each complete add-on is a direct child whose directory name ends in an
underscore followed by the sixteen-digit mod ID. The directory contains
`ServerData.json`, an add-on project, resource data, and packed content. Empty
directories and directories containing only preview data occur during or after
partial downloads and do not have a complete manifest.

Client `ServerData.json` files begin with a UTF-8 byte-order mark. The root has
`id`, `name`, and `revision`. The revision has `version`, `gameVersion`,
`changelog`, `corrupted`, `dependencies`, `scenarios`, and `env`. Each
dependency has `assetId`, `assetName`, and `version`.

Dedicated-server manifests use the same JSON shape but may leave `gameVersion`
and `dependencies` empty after a successful transitive download. The server's
download root still contained the requested add-on and both exact dependency
directories. Inventory therefore preserves empty game-version text and does
not use server manifest dependencies as the sole acquisition-completion
signal.

A live client scan found twenty-nine complete add-ons and two incomplete
directories. A live server-root scan found the requested add-on and two
transitive dependencies with exact versions and no inventory issues.

Roots and add-on directories are canonicalized independently. Symbolic links,
non-direct manifest files, oversized manifests, identity disagreement, corrupt
JSON, and incomplete recognizable directories are retained as inventory
issues. Removal revalidates the canonical direct-child boundary and manifest
identity immediately before deleting an inventory-retained location.
