# enfusion-connector

`enfusion-connector` is the local process boundary between an Arma
Reforger server or client and a native Rust sidecar on the same machine.
It carries a small, project-owned JSON-RPC protocol: the sidecar calls
methods that game add-ons register, and add-ons send named messages back.

## Connect a game or server

Add the library with `cargo add enfusion-connector`. The crate includes the
[game add-on](https://docs.rs/crate/enfusion-connector/latest/source/addon/)
in `addon/`. Load `DuctReforgerConnector.gproj` (GUID `D0C7C0A4EC70BEEF`)
as a dependency of your project.

Before launching the game, bind a listener with
`enfusion_connector::http::HttpSidecar::bind(Default::default())`.
Keep the sidecar alive and pass its `sidecar.endpoint().port()` to the
game as `-ductConnectorPort <port>`. Leave backend services enabled because
`-noBackend` disables the engine's REST API. The add-on registers when the
game mode starts. Poll `sidecar.current_session()` for the registered session.

The listener binds only to `127.0.0.1`. Use it on a machine where you trust
other local processes. Session tokens distinguish sessions and do not
authenticate the game against those processes.

## Sessions and transfers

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

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
