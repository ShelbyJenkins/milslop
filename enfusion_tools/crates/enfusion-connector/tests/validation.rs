#![expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::arithmetic_side_effects,
    clippy::unreachable,
    reason = "boundary tests fail fast on fixture JSON and buffers so a broken fixture cannot look like a refusal"
)]

use std::{
    io::{Read, Write},
    net::{Ipv4Addr, Shutdown, SocketAddrV4, TcpStream},
    time::Duration,
};

use enfusion_connector::{
    http::{
        ADDON_VERSION, ConfigErr, EXCHANGE_PATH, HttpConfig, HttpSidecar, MAX_BATCH_RECORDS,
        MAX_HTTP_BODY_BYTES, MAX_PENDING_RECORDS, MAX_RECORD_BYTES, REGISTER_PATH, SessionErr,
    },
    ping::{PingChallenge, request, validate_response},
    protocol::{
        ConnectorRole, JsonPayload, MAX_ENFORCE_INTEGER, MethodName, NamedParams, ProtocolErr,
        Record, RecordDecodeErr, RecordEncodeErr, RecordLimit, RequestId, RpcMessage, RpcRequest,
        RpcSuccess, Sequence, SessionId,
    },
};
use serde_json::{Value, json};

#[derive(Debug)]
struct HttpResponse {
    status: u16,
    body: Value,
}

#[derive(Clone, Debug)]
struct Credentials {
    connector_id: String,
    session_id: String,
    session_token: String,
}

fn send_raw(sidecar: &HttpSidecar, request: &[u8]) -> HttpResponse {
    let mut stream = TcpStream::connect(sidecar.endpoint().socket_addr())
        .expect("connect to the sidecar's exact loopback endpoint");
    stream
        .set_read_timeout(Some(Duration::from_secs(3)))
        .expect("set fixture read timeout");
    stream
        .set_write_timeout(Some(Duration::from_secs(3)))
        .expect("set fixture write timeout");
    stream.write_all(request).expect("write complete request");
    stream
        .shutdown(Shutdown::Write)
        .expect("finish the fixture request body");

    let mut encoded = Vec::new();
    stream
        .read_to_end(&mut encoded)
        .expect("read the complete connection-close response");
    let separator = encoded
        .windows(4)
        .position(|window| window == b"\r\n\r\n")
        .expect("response contains a CRLF header terminator");
    let headers = std::str::from_utf8(&encoded[..separator]).expect("response headers are UTF-8");
    let body = &encoded[separator + 4..];
    let mut lines = headers.split("\r\n");
    let status = lines
        .next()
        .and_then(|line| line.split_whitespace().nth(1))
        .and_then(|status| status.parse::<u16>().ok())
        .expect("response has a numeric HTTP status");
    let content_length = lines
        .find_map(|line| {
            let (name, value) = line.split_once(':')?;
            name.eq_ignore_ascii_case("content-length")
                .then(|| value.trim().parse::<usize>().ok())
                .flatten()
        })
        .expect("response has Content-Length");
    assert_eq!(body.len(), content_length, "response body is complete");
    HttpResponse {
        status,
        body: serde_json::from_slice(body).expect("response body is JSON"),
    }
}

fn post_json(sidecar: &HttpSidecar, path: &str, body: &Value) -> HttpResponse {
    let encoded = serde_json::to_string(body).expect("fixture JSON encodes");
    let request = format!(
        "POST {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{encoded}",
        encoded.len()
    );
    send_raw(sidecar, request.as_bytes())
}

fn post_chunked(sidecar: &HttpSidecar, path: &str, body: &Value) -> HttpResponse {
    let encoded = serde_json::to_string(body).expect("fixture JSON encodes");
    let split = encoded.len() / 2;
    let (first, second) = encoded.split_at(split);
    let request = format!(
        "POST {path} HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n{:x}\r\n{first}\r\n{:x}\r\n{second}\r\n0\r\n\r\n",
        first.len(),
        second.len()
    );
    send_raw(sidecar, request.as_bytes())
}

fn assert_http_error(response: &HttpResponse, status: u16, code: &str) {
    assert_eq!(response.status, status, "response body: {}", response.body);
    assert_eq!(response.body["protocol_version"], 1);
    assert_eq!(response.body["error"]["code"], code);
    assert!(
        response.body["error"]["message"]
            .as_str()
            .is_some_and(|message| !message.is_empty()),
        "refusals carry a useful diagnosis"
    );
}

fn registration(registration_nonce: &str) -> Value {
    json!({
        "protocol_version": 1,
        "registration_nonce": registration_nonce,
        "game_instance_nonce": "game-instance-1",
        "role": "client",
        "addon_version": ADDON_VERSION,
        "capabilities": { "connector.ping": 1, "addon_test.echo": 3 }
    })
}

fn register(sidecar: &HttpSidecar, registration_nonce: &str) -> (HttpResponse, Credentials) {
    let response = post_json(sidecar, REGISTER_PATH, &registration(registration_nonce));
    assert_eq!(response.status, 200);
    let credentials = Credentials {
        connector_id: response.body["connector_id"]
            .as_str()
            .expect("connector_id string")
            .to_owned(),
        session_id: response.body["session_id"]
            .as_str()
            .expect("session_id string")
            .to_owned(),
        session_token: response.body["session_token"]
            .as_str()
            .expect("session_token string")
            .to_owned(),
    };
    (response, credentials)
}

fn exchange(
    sidecar: &HttpSidecar,
    credentials: &Credentials,
    host_ack: u64,
    game_records: &[Value],
    maximum_host_records: u64,
) -> HttpResponse {
    post_json(
        sidecar,
        EXCHANGE_PATH,
        &exchange_payload(credentials, host_ack, game_records, maximum_host_records),
    )
}

fn exchange_payload(
    credentials: &Credentials,
    host_ack: u64,
    game_records: &[Value],
    maximum_host_records: u64,
) -> Value {
    json!({
        "protocol_version": 1,
        "connector_id": credentials.connector_id,
        "session_id": credentials.session_id,
        "session_token": credentials.session_token,
        "highest_host_sequence_admitted": host_ack,
        "game_records": game_records,
        "maximum_host_records": maximum_host_records
    })
}

fn game_success(credentials: &Credentials, sequence: u64, id: &str, tick: u64) -> Value {
    json!({
        "protocol_version": 1,
        "session_id": credentials.session_id,
        "sequence": sequence,
        "rpc": {
            "jsonrpc": "2.0",
            "id": id,
            "result": {
                "schema_version": 1,
                "challenge": "challenge-1",
                "role": "client",
                "update_tick": tick
            }
        }
    })
}

fn game_message(credentials: &Credentials, sequence: u64) -> Value {
    json!({
        "protocol_version": 1,
        "session_id": credentials.session_id,
        "sequence": sequence,
        "rpc": {
            "jsonrpc": "2.0",
            "method": "addon_test.log",
            "params": { "schema_version": 1, "line": "server started" }
        }
    })
}

fn game_request(credentials: &Credentials, sequence: u64) -> Value {
    json!({
        "protocol_version": 1,
        "session_id": credentials.session_id,
        "sequence": sequence,
        "rpc": {
            "jsonrpc": "2.0",
            "id": "game-request",
            "method": "connector.ping",
            "params": { "schema_version": 1, "challenge": "challenge-1" }
        }
    })
}

fn ping_request(id: &str) -> RpcRequest {
    request(
        RequestId::new(id.to_owned()).expect("fixture request ID"),
        &PingChallenge::new("challenge-1".to_owned()).expect("fixture challenge"),
    )
    .expect("fixture ping request")
}

#[test]
fn configuration_rejects_invalid_linked_boundaries() {
    let valid = (Duration::from_millis(100), 4096, 8, 8);
    assert!(matches!(
        HttpConfig::new(Duration::from_micros(10_500), valid.1, valid.2, valid.3),
        Err(ConfigErr::PollIntervalNotWholeMilliseconds { .. })
    ));
    for interval in [Duration::from_millis(9), Duration::from_millis(60_001)] {
        assert!(matches!(
            HttpConfig::new(interval, valid.1, valid.2, valid.3),
            Err(ConfigErr::PollIntervalOutOfRange { .. })
        ));
    }
    for body_limit in [4095, MAX_HTTP_BODY_BYTES + 1] {
        assert!(matches!(
            HttpConfig::new(valid.0, body_limit, valid.2, valid.3),
            Err(ConfigErr::BodyLimitOutOfRange { .. })
        ));
    }
    for batch_limit in [0, MAX_BATCH_RECORDS + 1] {
        assert!(matches!(
            HttpConfig::new(valid.0, valid.1, batch_limit, valid.3),
            Err(ConfigErr::BatchLimitOutOfRange { .. })
        ));
    }
    for pending_limit in [7, MAX_PENDING_RECORDS + 1] {
        assert!(matches!(
            HttpConfig::new(valid.0, valid.1, valid.2, pending_limit),
            Err(ConfigErr::PendingLimitOutOfRange { .. })
        ));
    }
}

#[test]
fn record_types_reject_invalid_primitive_and_json_boundaries() {
    assert!(matches!(
        SessionId::new(String::new()),
        Err(ProtocolErr::EmptySessionId)
    ));
    assert!(matches!(
        SessionId::new("Uppercase".to_owned()),
        Err(ProtocolErr::InvalidSessionIdByte { .. })
    ));
    assert!(matches!(Sequence::new(0), Err(ProtocolErr::ZeroSequence)));
    assert!(matches!(
        Sequence::new(MAX_ENFORCE_INTEGER + 1),
        Err(ProtocolErr::SequenceOutOfRange { .. })
    ));
    assert!(matches!(
        RequestId::new(String::new()),
        Err(ProtocolErr::EmptyRequestId)
    ));
    assert!(matches!(
        MethodName::new("ping".to_owned()),
        Err(ProtocolErr::UnnamespacedMethodName)
    ));
    for params in [json!([]), json!({}), json!({"schema_version": 0})] {
        assert!(NamedParams::from_json(params).is_err());
    }

    let record = Record::new(
        SessionId::new("session-1".to_owned()).expect("fixture session"),
        Sequence::FIRST,
        RpcMessage::Request(ping_request("request-1")),
    );
    let encoded = record
        .encode_json(RecordLimit::new(4096).expect("record limit"))
        .expect("valid record encodes");
    assert_eq!(
        Record::decode_json(
            encoded.as_bytes(),
            RecordLimit::new(4096).expect("record limit")
        )
        .expect("valid record decodes"),
        record
    );
    assert!(matches!(
        record.encode_json(RecordLimit::new(1).expect("record limit")),
        Err(RecordEncodeErr::TooLarge { .. })
    ));
    assert!(matches!(
        Record::decode_json(
            encoded.as_bytes(),
            RecordLimit::new(encoded.as_bytes().len() - 1).expect("smaller limit")
        ),
        Err(RecordDecodeErr::TooLarge { .. })
    ));

    let valid_record = serde_json::to_value(&record).expect("record to JSON");
    let mut invalid_records = Vec::new();
    for (pointer, value) in [
        ("/protocol_version", json!(2)),
        ("/session_id", json!("BAD")),
        ("/sequence", json!(0)),
        ("/rpc/jsonrpc", json!("1.0")),
        ("/rpc/id", json!("")),
        ("/rpc/method", json!("ping")),
        ("/rpc/params/schema_version", json!(0)),
    ] {
        let mut candidate = valid_record.clone();
        *candidate.pointer_mut(pointer).expect("fixture pointer") = value;
        invalid_records.push(candidate);
    }
    let mut unknown = valid_record;
    unknown["unexpected"] = json!(true);
    invalid_records.push(unknown);
    for candidate in invalid_records {
        let encoded = serde_json::to_vec(&candidate).expect("invalid fixture still encodes");
        assert!(
            Record::decode_json(&encoded, RecordLimit::new(4096).expect("record limit")).is_err()
        );
    }
}

#[test]
fn http_boundary_accepts_engine_chunking_and_rejects_ambiguous_framing() {
    let sidecar = HttpSidecar::bind(
        HttpConfig::new(Duration::from_millis(100), 4096, 1, 1).expect("valid config"),
    )
    .expect("bind loopback sidecar");
    assert_eq!(
        sidecar.endpoint().socket_addr(),
        SocketAddrV4::new(Ipv4Addr::LOCALHOST, sidecar.endpoint().port().get())
    );
    assert_eq!(
        post_chunked(&sidecar, REGISTER_PATH, &registration("chunked-1")).status,
        200
    );

    let body = serde_json::to_string(&registration("framing-1")).expect("fixture JSON");
    let cases = [
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\nTransfer-Encoding: chunked\r\n\r\n{body}",
            body.len()
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nTransfer-Encoding: gzip\r\n\r\n{body}"
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n{:x};extension=yes\r\n{body}\r\n0\r\n\r\n",
            body.len()
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.0\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}",
            body.len()
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\nContent-Length: {}\r\n\r\n{body}",
            body.len(),
            body.len()
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\nz\r\n{body}\r\n0\r\n\r\n"
        ),
        format!(
            "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX-Trailer: refused\r\n\r\n"
        ),
    ];
    for request in cases {
        assert_http_error(
            &send_raw(&sidecar, request.as_bytes()),
            400,
            "invalid_request",
        );
    }

    let oversized = format!(
        "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: 4097\r\n\r\n"
    );
    assert_http_error(
        &send_raw(&sidecar, oversized.as_bytes()),
        413,
        "body_too_large",
    );
    let wrong_type = format!(
        "POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: text/plain\r\nContent-Length: {}\r\n\r\n{body}",
        body.len()
    );
    assert_http_error(
        &send_raw(&sidecar, wrong_type.as_bytes()),
        415,
        "unsupported_media_type",
    );
}

#[test]
fn http_routes_and_header_allocation_are_strictly_bounded() {
    let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
    let body = serde_json::to_string(&registration("routes-1")).expect("fixture JSON");

    let huge_header = "x".repeat(17 * 1024);
    let oversized_headers = format!(
        "POST {REGISTER_PATH} HTTP/1.1\r\nX-Oversized: {huge_header}\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}",
        body.len()
    );
    assert_http_error(
        &send_raw(&sidecar, oversized_headers.as_bytes()),
        413,
        "body_too_large",
    );

    let unknown = format!(
        "POST /v1/connectors/unknown HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}",
        body.len()
    );
    assert_http_error(&send_raw(&sidecar, unknown.as_bytes()), 404, "not_found");
    let queried = format!(
        "POST {REGISTER_PATH}?remote=true HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}",
        body.len()
    );
    assert_http_error(
        &send_raw(&sidecar, queried.as_bytes()),
        400,
        "invalid_request",
    );
    let wrong_method = format!(
        "PUT {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: {}\r\n\r\n{body}",
        body.len()
    );
    assert_http_error(
        &send_raw(&sidecar, wrong_method.as_bytes()),
        405,
        "method_not_allowed",
    );
    let missing_framing =
        format!("POST {REGISTER_PATH} HTTP/1.1\r\nContent-Type: application/json\r\n\r\n{body}");
    assert_http_error(
        &send_raw(&sidecar, missing_framing.as_bytes()),
        400,
        "invalid_request",
    );
}

#[test]
fn registration_is_strict_idempotent_and_replaces_session_state() {
    let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
    let base = registration("registration-1");
    let mut invalid = Vec::new();
    for (pointer, value) in [
        ("/protocol_version", json!(2)),
        ("/registration_nonce", json!("BAD")),
        ("/role", json!("remote")),
        ("/addon_version", json!(2)),
        ("/capabilities/connector.ping", json!(0)),
    ] {
        let mut candidate = base.clone();
        *candidate.pointer_mut(pointer).expect("fixture pointer") = value;
        invalid.push(candidate);
    }
    let mut unnamespaced = base.clone();
    unnamespaced["capabilities"] = json!({ "ping": 1 });
    invalid.push(unnamespaced);
    let mut extra_field = base.clone();
    extra_field["unexpected"] = json!(true);
    invalid.push(extra_field);
    for request in invalid {
        assert_http_error(
            &post_json(&sidecar, REGISTER_PATH, &request),
            400,
            "invalid_request",
        );
    }
    assert!(
        sidecar
            .current_session()
            .expect("read session state")
            .is_none()
    );

    let first = post_json(&sidecar, REGISTER_PATH, &base);
    assert_eq!(first.status, 200);
    assert_eq!(first.body["maximum_body_bytes"], MAX_HTTP_BODY_BYTES);
    assert_eq!(first.body["maximum_batch_records"], 8);
    let old = sidecar
        .current_session()
        .expect("read current session")
        .expect("valid registration created a session");
    assert_eq!(
        post_json(&sidecar, REGISTER_PATH, &base).body,
        first.body,
        "an exact registration retry is idempotent"
    );

    let replacement = post_json(&sidecar, REGISTER_PATH, &registration("registration-2"));
    assert_eq!(replacement.status, 200);
    assert_ne!(replacement.body["session_id"], first.body["session_id"]);
    assert!(matches!(old.info(), Err(SessionErr::SessionChanged { .. })));
    let info = sidecar
        .current_session()
        .expect("read replacement")
        .expect("replacement exists")
        .info()
        .expect("replacement is active");
    assert_eq!(info.role(), ConnectorRole::Client);
    assert_eq!(info.game_instance_nonce(), "game-instance-1");
    assert_eq!(
        info.capabilities()
            .iter()
            .map(|(method, version)| (method.as_str(), version.get()))
            .collect::<Vec<_>>(),
        [("addon_test.echo", 3), ("connector.ping", 1)]
    );
}

#[test]
fn exchange_delivers_once_and_requires_exact_retransmission() {
    let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
    let (_, credentials) = register(&sidecar, "exchange-1");
    let session = sidecar
        .current_session()
        .expect("read session")
        .expect("registered session");
    assert_eq!(
        session
            .send_request(ping_request("request-1"))
            .expect("queue ping"),
        Sequence::FIRST
    );

    let delivery = exchange(&sidecar, &credentials, 0, &[], 8);
    assert_eq!(delivery.status, 200);
    assert_eq!(
        delivery.body["host_records"]
            .as_array()
            .expect("records")
            .len(),
        1
    );
    assert_eq!(delivery.body["host_records"][0]["sequence"], 1);
    assert_eq!(
        delivery.body["host_records"][0]["rpc"]["method"],
        "connector.ping"
    );

    let game_records = [
        game_message(&credentials, 1),
        game_success(&credentials, 2, "request-1", 42),
    ];
    let admitted = exchange(&sidecar, &credentials, 1, &game_records, 8);
    assert_eq!(admitted.status, 200);
    assert_eq!(admitted.body["highest_game_sequence_admitted"], 2);
    let received = session.poll().expect("drain game inbox");
    assert_eq!(received.len(), 2);
    assert!(matches!(
        received[0].rpc(),
        RpcMessage::Notification(message)
            if message.method().as_str() == "addon_test.log"
                && message.params().as_json_object()["line"] == "server started"
    ));
    validate_response(
        received[1].rpc(),
        &RequestId::new("request-1".to_owned()).expect("request ID"),
        &PingChallenge::new("challenge-1".to_owned()).expect("challenge"),
    )
    .expect("typed ping response validates");

    assert_eq!(
        exchange(&sidecar, &credentials, 1, &game_records, 8).status,
        200,
        "an exact record retransmission is acknowledged"
    );
    assert!(
        session
            .poll()
            .expect("drain after retransmission")
            .is_empty(),
        "an exact retransmission is not delivered twice"
    );

    let [_, mut changed] = game_records;
    changed["rpc"]["result"]["update_tick"] = json!(43);
    assert_http_error(
        &exchange(&sidecar, &credentials, 1, &[changed], 8),
        409,
        "invalid_transport",
    );
    assert!(!session.is_active(), "a changed duplicate ends the session");
}

#[test]
fn stale_credentials_do_not_cross_the_active_session() {
    let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
    let (_, credentials) = register(&sidecar, "stale-1");
    let session = sidecar
        .current_session()
        .expect("read session")
        .expect("registered session");
    let mut stale = credentials.clone();
    stale.session_token = "stale-token".to_owned();
    assert_http_error(
        &exchange(&sidecar, &stale, 0, &[], 8),
        409,
        "invalid_session",
    );
    assert!(
        session.is_active(),
        "stale traffic cannot end the current session"
    );

    assert_eq!(exchange(&sidecar, &credentials, 0, &[], 8).status, 200);
    drop(sidecar);
    assert!(!session.is_active());
    assert!(matches!(
        session.poll(),
        Err(SessionErr::SessionChanged { .. })
    ));
}

#[test]
fn malformed_exchange_envelopes_do_not_mutate_the_active_session() {
    let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
    let (_, credentials) = register(&sidecar, "envelope-1");
    let session = sidecar
        .current_session()
        .expect("read session")
        .expect("registered session");

    let mut wrong_protocol = exchange_payload(&credentials, 0, &[], 8);
    wrong_protocol["protocol_version"] = json!(2);
    let zero_batch = exchange_payload(&credentials, 0, &[], 0);
    let oversized_batch = exchange_payload(&credentials, 0, &[], 9);
    let repeated = game_success(&credentials, 1, "too-many", 1);
    let repeated_records = vec![repeated; 9];
    let too_many_records = exchange_payload(&credentials, 0, &repeated_records, 8);
    let mut oversized = game_success(&credentials, 1, "oversized", 1);
    oversized["rpc"]["result"]["challenge"] = json!("x".repeat(MAX_RECORD_BYTES));
    let mut unknown_field = exchange_payload(&credentials, 0, &[], 8);
    unknown_field["unexpected"] = json!(true);

    for payload in [
        wrong_protocol,
        zero_batch,
        oversized_batch,
        too_many_records,
        exchange_payload(&credentials, 0, &[oversized], 8),
        unknown_field,
    ] {
        assert_http_error(
            &post_json(&sidecar, EXCHANGE_PATH, &payload),
            400,
            "invalid_request",
        );
        assert!(
            session.is_active(),
            "an unactionable envelope does not mutate authenticated state"
        );
    }
}

#[test]
fn authenticated_integrity_violations_end_the_session() {
    for violation in 0..4 {
        let sidecar = HttpSidecar::bind(HttpConfig::default()).expect("bind loopback sidecar");
        let (_, credentials) = register(&sidecar, &format!("integrity-{violation}"));
        let session = sidecar
            .current_session()
            .expect("read session")
            .expect("registered session");
        let response = match violation {
            0 => exchange(&sidecar, &credentials, 1, &[], 8),
            1 => {
                let mut crossed = game_success(&credentials, 1, "crossed", 1);
                crossed["session_id"] = json!("other-session");
                exchange(&sidecar, &credentials, 0, &[crossed], 8)
            }
            2 => exchange(
                &sidecar,
                &credentials,
                0,
                &[game_request(&credentials, 1)],
                8,
            ),
            3 => exchange(
                &sidecar,
                &credentials,
                0,
                &[game_success(&credentials, 2, "gap", 1)],
                8,
            ),
            _ => unreachable!("the fixture enumerates four violations"),
        };
        assert_http_error(&response, 409, "invalid_transport");
        assert!(!session.is_active());
    }
}

#[test]
fn bounded_queues_refuse_without_consuming_sequence_or_losing_retryable_work() {
    let config = HttpConfig::new(Duration::from_millis(100), 4096, 1, 2).expect("valid config");
    let sidecar = HttpSidecar::bind(config).expect("bind loopback sidecar");
    let (_, credentials) = register(&sidecar, "bounds-1");
    let session = sidecar
        .current_session()
        .expect("read session")
        .expect("registered session");

    for (method, params) in [
        ("connector.unknown", json!({"schema_version": 1})),
        (
            "connector.ping",
            json!({"schema_version": 2, "challenge": "challenge-1"}),
        ),
    ] {
        let unadvertised = RpcRequest::new(
            RequestId::new("unadvertised-1".to_owned()).expect("request ID"),
            MethodName::new(method.to_owned()).expect("method"),
            NamedParams::from_json(params).expect("params"),
        );
        assert!(matches!(
            session.send_request(unadvertised),
            Err(SessionErr::CapabilityUnavailable { .. })
        ));
    }
    let oversized = RpcRequest::new(
        RequestId::new("oversized-1".to_owned()).expect("request ID"),
        MethodName::new("connector.ping".to_owned()).expect("method"),
        NamedParams::from_json(json!({
            "schema_version": 1,
            "challenge": "x".repeat(3000)
        }))
        .expect("structurally valid params"),
    );
    assert!(matches!(
        session.send_request(oversized),
        Err(SessionErr::RecordEncode(RecordEncodeErr::TooLarge { .. }))
    ));
    assert_eq!(
        session
            .send_request(ping_request("request-1"))
            .expect("first admitted request"),
        Sequence::FIRST,
        "refused work does not consume a sequence"
    );
    assert_eq!(
        session
            .send_request(ping_request("request-2"))
            .expect("second admitted request")
            .get(),
        2
    );
    assert!(matches!(
        session.send_request(ping_request("request-3")),
        Err(SessionErr::HostQueueFull { limit: 2 })
    ));

    let first = exchange(&sidecar, &credentials, 0, &[], 1);
    assert_eq!(first.body["host_records"][0]["sequence"], 1);
    let second = exchange(&sidecar, &credentials, 1, &[], 1);
    assert_eq!(second.body["host_records"][0]["sequence"], 2);

    let first_game = game_success(&credentials, 1, "response-1", 1);
    let second_game = game_success(&credentials, 2, "response-2", 2);
    let third_game = game_success(&credentials, 3, "response-3", 3);
    assert_eq!(
        exchange(&sidecar, &credentials, 2, &[first_game], 1).status,
        200
    );
    assert_eq!(
        exchange(
            &sidecar,
            &credentials,
            2,
            std::slice::from_ref(&second_game),
            1
        )
        .status,
        200
    );
    assert_http_error(
        &exchange(
            &sidecar,
            &credentials,
            2,
            std::slice::from_ref(&third_game),
            1,
        ),
        429,
        "backpressure",
    );
    assert_eq!(session.poll().expect("drain full inbox").len(), 2);
    assert_eq!(
        exchange(&sidecar, &credentials, 2, &[third_game], 1).status,
        200,
        "a backpressured record remains retryable after the inbox drains"
    );
    let retried = session.poll().expect("drain retried record");
    assert_eq!(retried.len(), 1);
    assert_eq!(retried[0].sequence().get(), 3);
}

#[test]
fn ping_result_validation_rejects_untrusted_terminal_shapes() {
    let id = RequestId::new("ping-1".to_owned()).expect("request ID");
    let challenge = PingChallenge::new("challenge-1".to_owned()).expect("challenge");
    let success = RpcMessage::Success(RpcSuccess::new(
        id.clone(),
        JsonPayload::new(json!({
            "schema_version": 1,
            "challenge": challenge.as_str(),
            "role": "server",
            "update_tick": MAX_ENFORCE_INTEGER
        })),
    ));
    let result = validate_response(&success, &id, &challenge).expect("valid terminal result");
    assert_eq!(result.role(), ConnectorRole::Server);
    assert_eq!(u64::from(result.update_tick()), MAX_ENFORCE_INTEGER);

    for payload in [
        json!({
            "schema_version": 2,
            "challenge": challenge.as_str(),
            "role": "server",
            "update_tick": 1
        }),
        json!({
            "schema_version": 1,
            "challenge": "different",
            "role": "server",
            "update_tick": 1
        }),
        json!({
            "schema_version": 1,
            "challenge": challenge.as_str(),
            "role": "server",
            "update_tick": MAX_ENFORCE_INTEGER + 1
        }),
        json!({
            "schema_version": 1,
            "challenge": challenge.as_str(),
            "role": "server",
            "update_tick": 1,
            "unexpected": true
        }),
    ] {
        let message = RpcMessage::Success(RpcSuccess::new(id.clone(), JsonPayload::new(payload)));
        assert!(validate_response(&message, &id, &challenge).is_err());
    }
}
