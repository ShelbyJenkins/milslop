# enfusion-connector

`enfusion-connector` is the local process boundary between an Arma
Reforger server or client and a native Rust sidecar on the same machine.
It carries a small, project-owned JSON-RPC protocol: the sidecar calls
methods that game add-ons register, and add-ons send named messages back.

All game-to-sidecar communication uses HTTP, and all of that HTTP is
local. The sidecar binds an operating-system-selected port on
`127.0.0.1`; the launcher passes only that port to the game, and the
Enforce add-on fixes the host to `127.0.0.1`. There is no remote bind,
remote coordinator, sidecarless transport, discovery file, or fallback.
The game must load the add-on in `addon/` and start with
`-ductConnectorPort <port>`. Without that argument and a local sidecar, or
under `-noBackend`, which disables the engine's REST API, the connector
remains offline.

Sessions and queues exist only in memory. Registration creates a fresh
session with independent sequence spaces in each direction. Lost HTTP
responses are handled by bounded retransmission and cumulative
acknowledgements; ambiguous, malformed, stale, or exhausted transport
state ends the session and requires clean registration rather than
recovery from persisted data.

The crate owns strict wire types, the loopback HTTP listener, session
state, sequencing, backpressure, and duplicate suppression. The checked-in
Enforce add-on owns game-side polling, the handler registry, and
execution on the game update path. Other add-ons subclass
`DTC_ConnectorHandler`, register it with `DTC_Connector.Register`, and send
messages with `DTC_Connector.Send`. MCP tools and remote access are outside
this crate's protocol and transport.

For binary data, reserve an upload with `HttpSidecar::begin_transfer` and
pass its serialized destination to the producer. `DTC_Transfer.SendData`
sends an array of packed words and `DTC_Transfer.SendFile` sends an open
file. Keep the returned sender alive and its source unchanged through
completion. `IncomingTransfer::finish` returns the received bytes in memory.
`DTC_Transfer.SendTemporaryFile` takes ownership of a staging file and
deletes it after reading the last chunk or ending a failed transfer.

[`DESIGN.md`](DESIGN.md) records the design decisions and protocol
boundaries.
