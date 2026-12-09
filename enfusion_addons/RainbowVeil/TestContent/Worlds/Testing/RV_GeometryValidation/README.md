# Geometry validation

This world hosts two validation components on its game mode.

`RV_GeometryValidationComponent` runs the four world-free suites once per
process at `OnPostInit`: geometry, authoring compiler, veil modifier and zone
membership. They build their own fixtures and do not use the zones authored
in this world.

`RV_PlayZoneRegistryValidationComponent` exercises the loaded path. It runs on
the server when the game mode starts, so it needs the running game mode and
its `RV_PlayZoneComponent`, `RV_PlayZoneSelectionComponent` and
`RV_VeilMotionComponent`. A proxy prints
`RV_TEST event=zone_registry_skipped reason=proxy` instead.

The layer authors two unique zones, two zones sharing one ID and a blank
starter. The registry check covers sorted discovery, atomic selection,
old-query isolation and the runtime availability gate. `registry_b` carries a
line veil: the published veil must be cut while the rules boundary keeps the
polygon.

## Run

From the repository root:

```powershell
./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_GeometryValidation
```

The runner uses the dedicated server. The world passes only when all six
lines appear, each with `failed=0`:

```text
RV_TEST event=geometry_complete passed=<n> failed=0
RV_AUTHORING_TEST event=complete passed=<n> failed=0
RV_VEIL_TEST event=complete passed=<n> failed=0
RV_MEMBERSHIP_TEST event=complete passed=<n> failed=0
RV_TEST event=zone_registry_complete passed=<n> failed=0
```

A missing line is a failure. When the registry check cannot select a zone it
prints its result early and never schedules the motion check. Each failed
assertion logs its case name with `result=failed` at error level.

The fixture provokes some `SCRIPT (E)` lines on purpose; they do not affect the
runner's verdict: `RV_PLAY_ZONE event=zone_registry_rejected
reason=authoring_compile detail=duplicate_zone_id:registry_duplicate` from the
two duplicate zones, and `event=zone_select_failed` when the registry check selects
`missing` or `registry_duplicate`.

`enfusion_addons/RainbowVeil/TestContent/tools/Open-World-RV_GeometryValidation.cmd` opens the
world in World Editor.
