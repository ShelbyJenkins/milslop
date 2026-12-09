# Curtain smoke integration validation

In the private repository, `Run-CurtainSmokeValidation.cmd` explicitly runs this
Rainbow Veil and Tasty Wax integration in an `MpTest_Basic` world on a dedicated
server and one connected graphical client. Both peers must log
`RV_CURTAIN_SMOKE_IT event=complete result=pass`. The runner records their
verdicts and log paths separately.

The server selects the authored zone and checks that it creates no smoke roots,
particle children, spawn batches or geometry callbacks. The client requests
zone selections and clear/restore through its owned controller, then waits for
the replicated zone revision.

Across five zones the client checks regular particle resources, TastyWax
materialization and colors, shared caps, deferred batches and cleanup. Local
geometry tests cover translation, resizing and coalesced updates. In the
100 m range case, the test camera moves 200 m above the wall and returns.
The original RGB and regular smoke entities must be deleted, then nearby smoke
must materialize again on the same zone revision.

Three cases deliberately log errors. The invalid circle reports
`snapshot_rejected reason=source_invalid`, the empty Sky entry reports
`group_unavailable reason=missing_particle_effect`, and clearing the master
reports `rainbow_master_unavailable`. Visual appearance is checked in
`RV_Authoring`.
