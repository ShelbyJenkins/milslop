# Physics Moorings integration checks

`Invoke-MooringRegression.ps1` defaults to the Physics Moorings suite. It
stages the tests for a dedicated server and connected rendering clients, then
removes the staged resources. Configure fixture options in Workbench.
Staging strips the `.fixture` suffix from Enforce scripts and fixtures. The
suffix keeps test scripts out of the PAK and fixture GUIDs out of the loose
project's resource database.
Keep profiles, logs and captures outside the checkout.
With `-ServerHost`, the dedicated server runs on that SSH host through the
burn-in's `burnin-server.sh`, from its own run directory, and the clients stay
on this PC. A host prepared for private playtests runs it in the runtime container.

## PM-IT01: light-body restraint and point deletion

The **PM** suite loads `PM_ReviewProbe.c`, Common and the
PM regression fixture. Keep the client connected before deletion. Use the
Workbench Baseline Seconds setting for a three-minute restraint observation;
shorter runs cover deletion diagnostics only.

The suite samples actual line state, deletes a replicated direct point, observes
the released client rope, then connects a late client after that client leaves,
since local clients share one identity. The late client must draw the three
intact lines pinned; the suite then deletes the body and checks entity cleanup.
Inspect drift/load measurements and captured cable appearance; measurements are
not stability thresholds. Require completion on server and both clients; runner failure,
timeout or missing completion rejects the run. Native menus, occupied vehicle
prediction and a global leak census require [manual checks](../../docs/validation.md).
