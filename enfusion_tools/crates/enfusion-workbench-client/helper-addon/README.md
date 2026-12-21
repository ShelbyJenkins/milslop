# DuctWorkbenchHelper

The add-on project and shared Enforce sources live here. The
[payload list](../src/primitives/enforce/installed/helper/payload.rs) maps
these files and the editor, operation and primitive handlers to their installed
paths. The client embeds the listed sources and stamps their combined digest
into `EWC_HelperBuild.c`.

`EWC_Ping` reports the add-on ID, GUID, protocol version, source digest and
runtime generation. The client checks the identity before calling a handler
and uses the generation to verify script reloads.

See the [helper handler reference](../docs/HELPER_HANDLERS.md) for wire
contracts and the [crate design](../DESIGN.md#ownership) for installation
and activation.
