# duct-fleet

`duct-fleet` coordinates long-running processes shared by client sessions in
one host. Duct Tale uses it to give one session control of a Workbench while
other sessions can read its state.

## Use from Rust

From your Rust project, use `cargo add --path` with the path to this
checkout's `enfusion_tools/crates/duct-fleet` directory.

Use a Tokio runtime with time enabled. A `Fleet<K, P, C>` compares target
keys `K` and exclusive resource keys `C`, such as TCP ports. Your host
authenticates clients, launches processes and implements `Process` over the
handles it gives to the fleet.

- Register a fresh `SessionId` for each connection. Close it on disconnect
  to orphan its controllers. Reservations and processes can outlive the
  connection, and another session can take them over.
- Reserve the target and its claims before spawning. Register the process on
  success, or settle the reservation when the host can prove no process
  remains. Quarantine an uncertain launch to keep its claims held.
- Admit each call and acquire its execution lease before dispatch. One call
  runs on a target at a time, and up to 16 wait. Dropping the lease ends the
  call.
- Use `observe_exit` to release a stopped process's claims once exit is
  confirmed. If a call is still active when you observe exit, poll again
  after that call finishes.

See the [example](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-fleet/src/lib.rs)
for a complete process lifecycle.

## License

[Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
