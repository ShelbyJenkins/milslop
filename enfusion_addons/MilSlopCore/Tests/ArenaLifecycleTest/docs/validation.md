# Arena lifecycle live validation

Use the dedicated-server and two-client configuration in the
[module README](../README.md#run-the-experiment). Keep a client visible and
observe the small arena near the spawn. The second client must join while the
first arena exists. Review the server and both clients' logs from that same
session alongside the live behavior. A single-client run cannot cover
join-in-progress replication.

These checks bound this experiment. They do not qualify a production match
system; apply the repository's [validation rule](../../../../../../docs/development/validation.md)
when integrating one.

## ALT-OBS-MOVEMENT — Logical membership preserves locomotion

Observe the two moving-character probes during the movement phase. The
character in the logical group/layer should walk forward on the ground. The
separate control has a physical parent on the server and receives the same
controller input. Compare their positions and falling states with the
`ALT-MOVEMENT` record. The comparison covers controller locomotion on this
flat terrain, not navmesh pathfinding.

## ALT-OBS-DYNAMIC — Dynamic objects retain native behavior

Observe the barrel after its impulse and the walker using the Humvee seat. The
barrel should move and settle on both clients without acquiring a physical
layer parent. The walker should occupy the seat and then exit with the normal
animation. Compare `ALT-SAMPLE` positions across peers and inspect the seat and
barrel checks in the server log. Entry is placed directly into the compartment;
walking to and animating into the seat are outside this check.

## ALT-OBS-CASCADE — Root deletion follows logical membership

During the first cycle, watch the arena's wall, barrel, vehicle, group, and
remaining group member disappear when the logical root is deleted. During the
interval before registry disposal, inspect the departed group member, casualty,
and loose equipment. Their continued existence distinguishes a membership
cascade from retained ownership. The physical-parent control is deliberately
outside this logical root and must also remain until registry disposal.

Use the first cycle's `ALT-SAMPLE`, `ALT-SURVIVOR`, and `ALT-NATIVE-RESULT`
records to identify each object; do not treat the total survivor count as a
count of escaped arena objects because it includes the independent control.

## ALT-OBS-DISPOSE — Ownership survives detachment

After registry disposal, inspect the full test area on both clients. The
departed character, corpse, dropped weapon, loose pickup, control, and captured
equipment must disappear. The unrelated barrel must remain. Each client's
`ALT-CLIENT-CLEANUP` record must report zero remaining objects and an existing
unrelated object, after that client has actually observed the arena objects.

The registry must also be empty on the server. Check the repeated disposal and
late-adoption diagnostics. A late spawn should be rejected and removed after
closure. These observations cover recorded objects only; absence from the
registry does not establish cleanup of arbitrary engine-created debris.

## ALT-OBS-REBUILD — Repeated cycles and late joining agree

Watch the next arena appear with a fresh set of objects and complete the same
sequence. Inspect all three cycles on both clients, including the client that
joined during the first cycle. No previous arena objects should remain after
cleanup, and the unrelated barrel should persist across rebuilds. Compare the
named objects and hierarchy relationships in client samples with the server.

Require a terminal server result, cleanup records for every cycle on every
client, and no script exceptions, missing resources, or replication errors.
Not every inventory entity is necessarily instantiated on a particular client;
the server registry and client replication observations cover different sets.
The log reader checks telemetry completeness, while the live reviewer checks
the resulting behavior.
