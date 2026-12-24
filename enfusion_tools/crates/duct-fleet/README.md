# duct-fleet

`duct-fleet` coordinates long-running processes shared by client sessions in
one host. Duct Tale uses it to give one session control of a Workbench while
other sessions can read its state.

## Use from Rust

```sh
cargo add duct-fleet --git https://github.com/ShelbyJenkins/milslop
```

Use a Tokio runtime with time enabled. A `Fleet<K, P, C>` compares target
keys `K` and exclusive resource keys `C`, such as TCP ports. Your host
authenticates clients, launches processes and implements `Process` over the
handles it gives to the fleet.

- Register a fresh `SessionId` for each connection. Close it on disconnect
  to orphan its controllers. Reservations and processes can outlive the
  connection.
- Reserve the target and its claims before spawning. Keep a copy of the
  reservation capability in the supervisor until the launch has a definite
  outcome. Register the process on success or settle with a
  `NoProcessVerdict` when the host can prove no process remains. Quarantine
  an uncertain launch to keep its claims held.
- Admit each call and acquire its execution lease before dispatch. Record
  the outcome explicitly. Use `record_unknown` when the call may have changed
  external state and you cannot confirm the result. Dropping the lease records
  cancellation without advancing the epochs.
- Use `observe_exit` to release a stopped process's claims once exit is
  confirmed. If a call is still active when you observe exit, poll again
  after that call finishes.

See the [reservation example](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-fleet/src/lib.rs)
and the [integration tests](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-fleet/tests/fleet_in_use.rs)
for a complete process lifecycle.

## License

[Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
