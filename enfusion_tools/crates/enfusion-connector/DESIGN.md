# enfusion-connector design

## Purpose and scope

`enfusion-connector` lets a native sidecar exchange bounded, typed work
with an Arma Reforger server or client running on the same host. Game
add-ons register the methods the sidecar may call and send named messages
back; the connector carries both without interpreting their contents. The
wire protocol is project-owned JSON-RPC 2.0; it is not MCP and does not
depend on an MCP transport or type system. Local MCP, CLI, UI, or other
control adapters may use the sidecar API later, but none may bypass the
connector's session, capability, authority, or backpressure rules.

The connector has one transport: HTTP between the game and its local
sidecar. “No remote access” means no non-loopback HTTP, not no HTTP.
There is no remote coordinator, externally configurable address,
sidecarless mode, transport selection, or automatic failover.

## Local topology and launch handoff

The sidecar starts first and binds an operating-system-selected IPv4
loopback port on `127.0.0.1`. Its public API does not accept a bind
address. The process that starts the engine passes the port as
`-ductConnectorPort <port>`. The Enforce add-on reads that argument and
constructs its base URL with the literal host `127.0.0.1`.

The game never listens for connector traffic. The port is not read from
an environment variable or discovery file, and the add-on does not probe
for alternatives. If the argument is absent or invalid, the add-on does
not start the connector.

The add-on uses the engine's REST API, which the engine turns off with its
other backend services under `-noBackend`. A process started with that
flag logs that it could not create the loopback context and stays
offline, so a dedicated server needs its backend services to run the
connector.

Loopback is the routing boundary, not an authentication boundary against
other local processes. Session identifiers and tokens are opaque
correlation values that reject stale or crossed traffic; they are not a
claim of protection from a hostile process with access to the same host.
TLS is omitted because traffic never leaves the machine and no remote
endpoint is legal.

## HTTP boundary

The add-on initiates every request. The sidecar exposes three
`application/json` POST endpoints:

- `/v1/connectors/register` creates or repeats a registration.
- `/v1/connectors/exchange` acknowledges received records and transfers
  bounded record batches in both directions.
- `/v1/connectors/transfer` accepts chunks for one host-reserved upload.

The host passes the selected producer a transfer ID, loopback port and
maximum word count per chunk. Each chunk carries the ID, total byte count,
byte offset and little-endian signed 32-bit words. Enforce can read those
words directly from a file. The total byte count trims the final word.
The sidecar acknowledges the end offset and accepts identical retries.
A producer can finish an incomplete upload with `{"id": "...", "error": "..."}`
on the same endpoint. The receiver wakes waiting callers with the reason.
An already completed upload keeps its bytes if the final acknowledgement is lost.
The host sets the byte limit and the wait deadline. Cancelling the
reservation discards its bytes. The receiver never opens a path supplied by
the producer.

Requests use exactly one unambiguous HTTP/1.1 body framing mechanism:
`Content-Length` or `Transfer-Encoding: chunked`. Conflicting or duplicate
framing, other transfer codings, chunk extensions, trailers, malformed
CRLF boundaries, oversized headers, and decoded bodies above the
configured limit are refused. Chunked requests are required because the
Reforger REST API uses that framing. Responses use `Content-Length` and
close the connection; transport correctness does not rely on connection
reuse.

The listener accepts only loopback peers. Routes are exact absolute paths
without query or fragment components. Unknown fields are rejected at the
JSON boundary, and protocol errors use a bounded JSON body containing the
outer protocol version, a stable error code, and a diagnosis. Diagnostics
never include request bodies or session tokens.

## Registration

A registration contains:

```json
{
  "protocol_version": 1,
  "registration_nonce": "opaque-attempt-token",
  "game_instance_nonce": "opaque-game-token",
  "role": "client",
  "addon_version": 1,
  "capabilities": { "connector.ping": 1 }
}
```

The role is exactly `server` or `client`. Capabilities map each method the
game's handlers accept to the parameter schema version they support; the
connector's own `connector.ping` is always present. The sidecar accepts
any namespaced method name with a positive schema version, queues a
request only for an advertised method at its advertised version, and never
negotiates a version downward.

Handlers registered while the game starts join the first registration. A
handler registered or replaced later ends the active session, and the next
registration advertises the new set.

Repeating the same validated registration key is idempotent and returns
the same session. A different registration nonce replaces the active
session and creates new identifiers, credentials, queues, duplicate
caches, and sequence spaces. The response supplies the session identity,
opaque token, polling interval, maximum HTTP body size, maximum record
size, and per-exchange batch limit.

No registration or session state is persisted. A game, script VM, or
sidecar restart abandons the old session. There is no database,
write-ahead log, mailbox, marker-file protocol, cursor file, or replay
ledger.

## Exchange and record protocol

An exchange request names the connector, session, and session token. It
also carries the highest host sequence admitted by the game, zero or more
game records, and the maximum host records the game will accept. The
response acknowledges the highest game sequence admitted by the sidecar,
carries zero or more host records, and returns the next polling delay.

Each compact JSON record contains exactly four fields:

```json
{
  "protocol_version": 1,
  "session_id": "opaque-session-token",
  "sequence": 1,
  "rpc": {
    "jsonrpc": "2.0",
    "id": "opaque-request-id",
    "method": "connector.ping",
    "params": { "schema_version": 1, "challenge": "opaque-token" }
  }
}
```

The JSON-RPC object is exactly one request, notification, success, or
failure shape. Request IDs are non-empty strings and responses reuse the
request ID unchanged. Method names are case-sensitive and namespaced.
Parameters are named objects containing a positive integer
`schema_version`. Unknown fields, JSON-RPC versions, outer protocol
versions, and incompatible shapes are explicit refusals.

Transport integers stay within the positive signed 32-bit range that
Rust and the Enforce VM can represent consistently. Sequence zero,
overflow, wraparound, or reuse for different content is invalid.

Protocol version 1 governs the outer HTTP payload and record shapes. An
incompatible outer change requires a new protocol version. Each method's
capability value and parameter `schema_version` govern that method's
shape independently; unsupported versions are rejected, never guessed or
normalized.

## Delivery, retransmission, and duplicate suppression

Each direction has an independent one-based sequence space. New records
must be contiguous. A receiver returns the highest contiguous sequence it
has admitted, and a sender retains unacknowledged records in memory.

The Enforce side allows only one HTTP request in flight. If an HTTP
response is lost, it retransmits the same unacknowledged game records with
the same sequences. The sidecar admits an exact retransmission without
delivering it twice. A changed duplicate, a sequence gap, a duplicate
outside the bounded comparison cache, a crossed session, or an impossible
acknowledgement is an invalid transport state and ends the authenticated
session.

Transport deduplication is separate from application deduplication. The
game retains a bounded cache of recently completed request IDs and their
terminal responses. A repeated request ID is not executed again; the
cached terminal response is emitted again even if the repeated request
contains different parameters. Callers retry intentional work with a new
request ID in a current session.

Every admitted request produces one terminal success or error response.
Game messages are JSON-RPC notifications in the game's sequence space, so
they share its ordering, acknowledgement, and retransmission: the sidecar
delivers each one once, in order with the responses around it. A session
end discards unacknowledged messages along with every other queued record.
The sidecar sends no notifications, and game-to-sidecar requests are
refused.

## Authority and game execution

Each game process has one handler registry, and a handler acts with the
authority of the process it runs in. Shared or replicated game state
changes belong to handlers on the dedicated server; a client's handlers are
limited to client-local operations and observations. The registered role
tells the sidecar which one it reached.

The sidecar checks the advertised capability before queueing a request.
The add-on checks the method and parameter schema version again before
execution, and the handler validates the remaining parameters. Parameters
reach the handler as the exact JSON text the sidecar sent, and the
handler's result must be one JSON object, which the sidecar receives
unchanged.

Validated requests enter a bounded queue, and their handlers run one at a
time from the game update path. HTTP completion callbacks parse, validate,
acknowledge, and queue work; they never run a handler. A handler failure
and a result that is not a JSON object both complete the request with an
error response. `connector.ping` is the connector's own handler and
returns the challenge, connector role, and update tick.

## Resource bounds and backpressure

All external input is bounded before allocation or admission. The hard
ceilings are:

- 16 KiB of HTTP headers and chunk framing;
- 256 KiB per decoded HTTP body;
- 64 KiB per compact JSON record;
- 64 records per exchange batch;
- 1,024 pending records per direction; and
- a whole-millisecond poll interval from 10 ms through 60 seconds.

`HttpConfig` may tighten these values. The pending limit must hold at
least one full batch. Defaults are a 100 ms poll interval, 256 KiB body,
eight records per batch, and 64 pending records. The negotiated record
limit is the smaller of 64 KiB and half the body limit so an envelope can
carry at least one record with protocol metadata.

Reliable work is refused when its bounded queue is full. The transport
does not silently clamp configuration, invent acknowledgements, discard
errors, or grow a collection without a limit. A message that does not fit
the game's outbound queue is refused to the add-on that sent it.

## Crate boundaries and dependencies

The `protocol` module owns strict JSON-RPC and record types, identifiers,
sequences, named parameters, compact encoding, decoding, and structural
validation. The `http` module owns the loopback listener, registration,
session credentials, exchange state, bounded queues, acknowledgements,
retransmission admission, and diagnostics. The `ping` module owns the
typed `connector.ping` request and response contract.

The checked-in Enforce add-on is the game-side peer, and its handler
registry and message call are the interface other add-ons build on.
Control adapters, including MCP tools, are separate consumers and are not
part of this transport.

`serde` and `serde_json` provide the wire representation. The HTTP server
uses the Rust standard library so the connector adds no general-purpose
HTTP runtime or JSON-RPC framework. This keeps the public and dependency
surfaces aligned with the three fixed local endpoints and the closed
protocol.
