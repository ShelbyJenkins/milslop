# enfusion-connector

`enfusion-connector` lets a Rust program call methods in an Arma Reforger
server or client on the same machine. Game add-ons can send messages and
files back to Rust.

## Connect a game or server

Add the library with `cargo add enfusion-connector`. Copy the entire
[`addon/` directory](https://docs.rs/crate/enfusion-connector/latest/source/addon/)
from the same crate version into an add-on root. Add
`DuctReforgerConnector.gproj` (GUID `D0C7C0A4EC70BEEF`) as a project dependency.

Before launching the game, bind a listener with
`enfusion_connector::http::HttpSidecar::bind(Default::default())`.
Keep the sidecar alive and pass its `sidecar.endpoint().port()` to the
game as `-ductConnectorPort <port>`. Leave backend services enabled because
`-noBackend` disables the engine's REST API. The add-on registers when the
game mode starts. Poll `sidecar.current_session()` for the registered session.

To check that the game is responding, [send a ping](https://docs.rs/enfusion-connector/latest/enfusion_connector/#send-a-first-ping)
and wait for its reply with a timeout. An active registration can outlive
the game process.

The listener binds only to `127.0.0.1`. Use it on a machine where you trust
other local processes. Session tokens distinguish sessions and do not
authenticate the game against those processes.

## Sessions and transfers

Sessions and queues exist only in memory. If `poll` or `send_request`
returns `SessionErr::SessionChanged`, wait for `current_session()` to
provide a new handle.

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

The [protocol reference](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-connector/DESIGN.md)
describes the wire format, retries and limits.

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
