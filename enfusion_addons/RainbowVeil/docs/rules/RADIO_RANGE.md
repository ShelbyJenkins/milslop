# Radio range

[Rules module](README.md)

- **Class:** `RV_RuleRadioRangeComponent`
- **Authority:** server
- **Configuration default:** enabled, `250 ms` tick, `0%..100%` exterior
  window, `1 m` minimum transmission range

At the configured server tick rate, consume the complete membership player batch
shared with other due server-player consumers, including bleed. The service
enumerates players and samples each effective position once. Vehicle occupants
use the vehicle root. Convert the observation's exterior progress to a percentage
and map it through this rule's own window. Inventory/transceiver enumeration and
native range-baseline restoration remain owned by this rule.
The shared RV runtime prefab installs this component, and is the only thing
that starts it: a copy placed directly on a game mode is never activated. It exits on non-server peers,
copies configuration when it starts and on each accepted provider revision,
and clamps its evaluation interval to at least `100 ms`. A zone swap restores
all ranges owned by the previous config before applying the new enabled flag,
window, minimum, and cadence. `RV_Authoring` does not disable the rule itself:
its Settings child leaves Radio Range as `RV_DefaultSettings.et` sets it, which
is enabled.

## Percentage window

**Start Percentage** maps to the radio's original transmitting range. **End
Percentage** maps to the configured minimum range and must be greater than Start
Percentage. Resolve strength linearly:

```text
strength = clamp(
    (positionPercentage - startPercentage)
        / (endPercentage - startPercentage),
    0,
    1
)
```

With the default `0%` to `100%` window, the boundary preserves full range,
`50%` position progress produces half of the configured reduction, and Outer
Bounds reaches the minimum. Values beyond Outer Bounds remain clamped. A
different authored window, such as `10%` to `90%`, delays the reduction until
`10%` and reaches minimum range at `90%`.

## Applying strength

Find every carried `BaseRadioComponent`, whether powered or not, snapshot every
transceiver's original transmission range once, and reduce it as strength
rises:

```enforce
int count = radio.TransceiversCount();

for (int i = 0; i < count; i++)
{
	BaseTransceiver transceiver = radio.GetTransceiver(i);
	float range = Math.Lerp(originalRanges[i], minimumRange, strength);
	transceiver.SetRange(range);
}
```

`BaseTransceiver.SetRange` uses metres and has a minimum effective value of
`1`, so one metre is the practical "zero reception" setting. Clamp the authored
minimum to `[1, originalRange]` for each transceiver.

If another system changes a tracked transceiver's range while the rule is
active, treat the observed external value as its new original range before
reapplying the current zone strength. Restore each remembered range when the
player falls below Start Percentage, re-enters, dies, removes the radio from
inventory, disconnects, or the component shuts down.

The rule changes transmission range only. It does not play interference, retune
frequencies, change encryption, or directly change receiver gain.

## Configuration

The **Radio Range** group contains **Enabled**, **Start Percentage**, **End
Percentage**, and **Minimum Range**. Radio range and bleed share **Server Player
Tick Interval** in the **General** group, so both rules read the same player
pass whenever they start together. Runtime requires `0 <= Start < End <= 100`
and a minimum of at least `1 m`. Selecting another authored zone reloads its
values automatically; editing the active component in place still requires
restarting play.

## Validation requirements

Test below Start, exactly at Start, at the midpoint, exactly at End, and beyond
Outer Bounds. Verify every transceiver independently, including radios with
different original ranges and a configured minimum higher than one radio's
original range. Repeat re-entry, death, inventory removal, disconnect, teardown,
and an external range change while active.

API reference: [BaseTransceiver radio range][base-transceiver].

[base-transceiver]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceBaseTransceiver.html
