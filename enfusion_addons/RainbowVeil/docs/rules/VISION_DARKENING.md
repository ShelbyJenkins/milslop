# Vision darkening

[Rules module](README.md)

- **Class:** `RV_RuleVisionDarkeningComponent`
- **Authority:** affected client
- **Configuration default:** enabled, `50 ms` tick, `10%..90%` signed window,
  blackout overlay enabled, exclusive EV adjustment disabled

Vision darkening is independent of chromatic aberration. At the configured
local tick rate, consume the membership observation's signed percentage. Vision
darkening and chromatic aberration share one effective-entity/position/snapshot
sample whenever both are due: both use **Local Tick Interval**, so rules that
start together stay on the same local sample. Vehicle occupants use the vehicle
root. Its signed percentage window is configured independently from every other
rule.

The shared RV runtime prefab installs this component, and is the only thing
that starts it: a copy placed directly on a game mode is never activated. It skips headless processes,
copies configuration at local startup and on each accepted provider revision,
and stays registered with membership across controller loss, restoring owned
effects on unavailable observations. A zone swap
restores exposure/blackout state and replaces the old layout widget before
applying the new host. Runtime clamps the evaluation interval to at least
`16 ms`. The `RV_Authoring` layer does not disable this rule itself: it
inherits Vision Darkening off from `RV_DefaultSettings.et`, although the base
configuration default is enabled.

## Signed percentage window

**Start Percentage** maps to zero strength and **End Percentage** maps to full
strength. Both are signed values in `[-100, 100]`, and End must be greater than
Start:

```text
strength = clamp(
    (signedPercentage - startPercentage)
        / (endPercentage - startPercentage),
    0,
    1
)
```

The authored boundary is `0%`, positive values are outside the play zone, and
negative values are inside. With `Start Percentage = 10` and `End Percentage =
90`:

| Signed percentage | Positional strength |
|---:|---:|
| `-100–10%` | `0%` |
| `50%` | `50%` |
| `90–100%` | `100%` |

Use a negative Start to begin darkening inside the play zone. Beyond Outer
Bounds remains clamped to full strength.

## Applying darkness

Raw overlay opacity is not visually linear. A single power/gamma or midpoint
control cannot make the first part substantially darker without also driving
the middle toward black. Author three direct opacity anchors instead:

- **Early Opacity** is the exact overlay opacity at `25%` positional strength.
- **Midpoint Opacity** is the exact opacity at `50%` positional strength.
- **Maximum Opacity** is the exact opacity at full positional strength.

Interpolate linearly between those anchors so every setting has a predictable
visual meaning and the response remains continuous:

```text
0.00 -> 0.00 opacity
0.25 -> earlyOpacity
0.50 -> midpointOpacity
1.00 -> maximumOpacity
```

The calibrated defaults are **Early Opacity = `0.990`**, **Midpoint Opacity =
`0.993`**, and **Maximum Opacity = `0.997`**. The resulting opacity is `39.6%`
at `10%` positional strength, `99.0%` at `25%`, `99.3%` at `50%`, `99.5%` at
`75%`, `99.62%` at `90%`, and `99.7%` at full strength. The useful deep-darkness
range is intentionally narrow. `0.997` is the authored ceiling because values
closer to `1` stop rendering the scene completely.

Set the client-local blackout overlay opacity to `visualOpacity`. This is the
primary darkening path.

Exclusive camera-EV adjustment remains an explicit opt-in:

```enforce
float exposureStrength = visualOpacity / maximumOpacity;
float ev = Math.Lerp(0, maximumDarknessEV, exposureStrength);
world.AdjustCameraEV(cameraId, ev);
```

`AdjustCameraEV` is measured in light stops: `0` is normal, `-1` is roughly
half as bright, `-2` one-quarter, and `-3` one-eighth. `BaseWorld` does not
expose the previous EV adjustment, so RainbowVeil cannot safely stack its value
with weather, cutscene, or other camera systems. Leave **Exposure Adjustment
Enabled** off unless RainbowVeil exclusively owns camera EV.

On re-entry, death, camera replacement, controller loss, or teardown, set the
overlay opacity to zero and restore EV to zero only when this component applied
it. Chromatic aberration remains untouched.

## Configuration

The **Vision Darkening** group contains **Enabled**, the signed **Start
Percentage** and **End Percentage**, three opacity anchors, **Exposure
Adjustment Enabled**, **Maximum EV**, and the blackout layout. Vision darkening
and chromatic aberration share **Local Tick Interval** in the **General** group,
so both rules read the same local sample whenever they start together. Runtime
requires `-100 <= Start < End <= 100`, a non-empty layout, Maximum Opacity
in `[0.001, 0.997]`, and `0 <= Early < Midpoint < Maximum`. Selecting another
authored zone reloads its values automatically; editing the active component in
place still requires restarting play.

## Validation requirements

For the authored window, test below Start, exactly at Start, at the `25%` early
anchor, at the midpoint, exactly at End, and beyond Outer Bounds. Verify the
linear positional strength, all three opacity outputs, and optional EV, then
repeat every lifecycle cleanup path. Confirm that enabling or disabling
chromatic aberration has no effect on darkness.

API reference: [BaseWorld camera exposure][base-world].

[base-world]: https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceBaseWorld.html
