# enfusion-workbench-client - Workbench callability

This crate turns a retained Workbench process and its configured endpoint into
a callable automation session. A running process is not necessarily callable:
startup may have completed before NET API script registration, compilation, or
the managed helper is ready.

## Ownership

`enfusion-logistics` owns installation resolution, launch plans, engine argv,
process spawn, log-side startup milestones, retained child handles, process
liveness, and raw host evidence. Its Workbench launch proof ends after the
startup milestone, an optional requested world-load milestone, and confirmation
that the retained child has not exited.

This crate owns:

- NET API framing and transport;
- native, stock-script, and managed-helper calls;
- script compilation, project, and helper readiness;
- Workbench UI Automation;
- callability evidence for the configured endpoint.

The public boundary is deliberately two-phase. `WorkbenchSession::run_held`
returns the launch report and `RunningRun`; `WorkbenchConnect::connect` borrows
that retained run while proving callability and returns `Workbench`. The connect
configuration contains endpoint, project, readiness-tier, timing, and optional
protocol-client identity only. It does not accept `LaunchOrigin`, an executable
role, or a CLI variant.

Launch provenance is decided before this crate is called. Managed mutation
authority comes from the retained launch handle.

Managed dispatch checks the listener and then verifies the server-side TCP
connection owner before sending any request bytes. The connection must belong
to the retained PID, and the launch marker must still match. The client checks
endpoint attribution again after the exchange. The retained child handle
remains the source of liveness and process custody.

An inspection of an existing Workbench carries no process custody. It
requires a loopback listener owned by the selected PID and checks around each
call, and while a reply is awaited, that the process created at the recorded
time is still running. The
launch argument identifies the exact
`.gproj`. The loaded add-on ID and the canonical directory returned by
`LocateProject` establish the active project. The standalone CLI uses this
boundary for readiness, resource metadata and native script validation.

The UI Automation worker owns COM execution and revalidates a captured
window's process, runtime ID, automation ID, title and owner chain.
Dialog primitives own recognition and individual control actions. Workflow
code owns the sequence of actions and how their results are reconciled.

## Operation path

A change to a Workbench session is a type that implements `Change`. It names
its helper handler, what it requires of the session and how it treats a
prompt, and it checks its own result. `WorkbenchInspection::change` runs the
rest in one order:

1. Reserve the Workbench for one changing client and refuse a pending save
   record.
2. Require that Workbench's windows are visible from this desktop and that
   none is a prompt or blocked by one.
3. Check the requirement: the current helper, edit mode or Play, and for an
   edit of the World a World open for editing.
4. Let the operation check its input and the state it starts from.
5. Send the one handler call and watch for prompts until the reply arrives.
6. Let the operation establish the result from evidence other than the
   reply. A lost reply leaves that check to decide.

The result is the operation's own, `refused` or `unresolved`. A helper reply
with an error status means the handler changed nothing. An operation that
declares `NoPrompt` ends `unresolved` when a prompt opens during its call.
The path cancels that prompt when Cancel is known to keep unsaved work and
names it otherwise. An operation that declares `AnswersPrompt` names the
message boxes its call opens and the button that answers each. The path
uses each answer once and treats every other prompt as under `NoPrompt`.

Only code under the `workbench` module obtains a client that dispatches for
an inspected session. A client without a proven Workbench refuses to
dispatch, and raw calls are outside the public API. The save commands
compose the same steps themselves inside that module.

[LIVE] `register-resource`, `particle-open` and `stop-play` run on the path.
`register-resource` reported the handler's `target-open` refusal for a
material open in the Resource Manager. `stop-play` left Play from the
full-screen window and reported `refused` outside Play. Without the helper,
`particle-open` and `stop-play` reported `refused` with `helper-missing`.
With a file picker open, `status`, `editor-status all` and
`validate-scripts` each named it within a second and left it open.
`entity-create` created an entity through `EWC_WorldEdit` and read it back.
It refused a prefab that does not load, a session with no World Editor and
a session in Play. `save-all` then stored the World with the new entity.
`entity-delete` reported the refused read of an unknown id as `refused`.

[LIVE] A Save As picker that opened during a call on the path was
cancelled, and the change ended `unresolved` naming it. The effect stayed
unsaved and the next `save-all` stored it. A script dialog the client cannot
answer stayed open, and the change ended `unresolved` naming it. `status` and
`stop-play` then named that dialog, and both ran again once it closed.
`register-resource` answered Workbench's model-or-animation question with
**as Model** for each of two FBX files in one call, and both imports
completed.

### Adding an operation

An operation outside the `workbench` module lives in `operations`, where it
can reach Workbench only through `Change` and `Read`. `operations/entity.rs`
is the worked example.

1. Write the handler in `src/operations/scripts/` and add it to
   `operation_scripts` in `src/primitives/enforce/installed/helper/payload.rs`.
   A handler that changes editor state extends `EWC_WorldChange`, which
   repeats the session checks inside Workbench. A handler that edits the
   World extends its subclass `EWC_WorldEdit` to add one undo step. Both
   live in `helper-addon/Scripts/WorkbenchGame/EWC/EWC_WorldEdit.c`.
   `AdmitEntity` finds the entity an edit names and refuses an unknown id
   and a locked layer. An error status must mean that nothing changed.
2. Implement `Change`, or `Read` for a query, and expose it as a method of
   `WorkbenchInspection`. `Requires::WorldEdit` admits an edit of the open
   World. `prepare` reads the state the change starts from and passes on a
   refused read. `verify` reads that state again, so the result holds when
   the reply is lost. `Already` is for a request that names its end state,
   such as a file to open.
3. Add the CLI command. A command that changes Workbench admits the session
   with `inspect_for_change`, and one that only reads with `inspect`. A
   command names an entity by the id World Editor gave it, which
   `entity-list` reports.
4. Add its calls to the test in `tests/live_cli.rs` that has the session it
   needs: the result, each refusal the suite can reach and, for an edit,
   the file `save-all` writes. Run the suite with
   `enfusion_tools/tools/Run-LiveCliSuite.cmd`, which starts it on a desktop
   of its own. `-Filter` takes a test name.
5. Record the handler in [the helper reference](docs/HELPER_HANDLERS.md),
   the route in [the automation targets](docs/AUTOMATION_TARGETS.md) and the
   command in the [README](README.md#cli-api).

## Readiness

Readiness first matches the configured NET API/LSP endpoints to the retained
PID and actively connects to LSP when enabled. It then requires native
`IsWorkbenchRunning` to report both running and scripts compiled. The
selected `.gproj` must match the retained process's launch argument, and the
requested project ID and canonical directory must match the stock handlers.
The managed helper is checked after the project proof when that tier is
requested. All probes share one readiness deadline. The retained child is
polled while a request is pending, and the client refuses a late reply.

[LIVE] Managed connection accepted the selected project and rejected a copy
with the same add-on ID and filename in a different directory.

[LIVE] Reconnecting to the retained process preserved its launch identity and
helper generation. After the process stopped, readiness reported an exited
child and the stale client made no connection to a replacement listener on
the released port.

[LIVE] The CLI served the selected Workbench and refused every other
selection before any connection: a copy of the project with the same add-on
ID and file name in another folder, a loaded dependency named as the
project, a wrong add-on ID, a process that is not the Workbench, a port with
no listener and a port another process listens on.

[LIVE] With a second process listening on the Workbench's port at
`127.0.0.1`, the CLI and the managed client both refused, and neither
connected to that process.

[LIVE] The CLI and the managed client refused a terminated Workbench, with
its port free and with another process listening on it. A command in flight
when Workbench was terminated failed within a second.

[LIVE] Workbench outlived the process that launched it. The CLI then
reported its status and its unsaved Particle effect, saved the effect and
closed Workbench with exit code 0.

[LIVE] On a Workbench without the helper add-on, `status`, `resource-info`,
`validate-scripts`, `editor-status` for the standalone editors and the two
save-status commands answered. `save-all`, `close`, `reload-scripts`, `play`,
`stop-play` and `editor-status resource-manager` reported that the helper
add-on is not loaded and changed nothing.

[LIVE] A crashed Workbench exited with code `0xC0000005` and left a
`CrashReporter.exe` that kept the NET API port. The next CLI command ended
that reporter, reported the crash in `workbench_crash` and left the port
free. The command after it was an ordinary refusal. Crash reporters of other
processes kept running.

[LIVE] A command waiting for a reply when Workbench crashed ended within a
second of the process exiting. Its `workbench_crash` named the
session's `crash.log` and quoted the fault, under a managed profile and
under the repository launcher's `-logsDir`. A crash during `reload-scripts`
was reported beside that command's `unresolved` result. A command that
failed on a healthy Workbench reported no crash.

The `WbClient` inside a returned `Workbench` carries the retained identity.
Both its typed and raw NET API calls pass through the same checks.

The client never infers process identity from a successful protocol response.
The response says what answered; endpoint attribution says which retained
process answered; `RunningRun::state` says whether the retained process is
still running.
