# Chromatic aberration

[Rules module](README.md)

- **Class:** `RV_RuleChromaticAberrationComponent`
- **Native bridge:** `RV_RegenerationScreenEffectBridge.c`
- **Authority:** affected client
- **Configuration default:** enabled, `50 ms` tick, `-10%..10%` signed window,
  `0.05` maximum chromatic-aberration power

The shared RV runtime prefab installs this component, and is the only thing
that starts it: a copy placed directly on a game mode is never activated. It skips headless processes,
copies configuration at local startup and on each accepted provider revision,
and registers with the local membership lane. Controller loss produces an
unavailable observation and restores the owned effect while membership stays
registered. A zone swap
restores the old chromatic-aberration contribution before applying the new
host's enabled flag/window. Runtime clamps the evaluation interval to at least
`16 ms`.

At the configured local tick rate, consume the membership observation's signed
percentage. Chromatic aberration and vision darkening share one
effective-entity/position/snapshot sample whenever both are due: both use
**Local Tick Interval**, so rules that start together stay on the same local
sample. Vehicle occupants use the vehicle root. Its signed percentage window is
configured independently from every other rule.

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
negative values are inside. With the defaults `Start = -10%`, `End = 10%`, and
`Outer Bounds = 40 m`, the fade begins 4 m inside, reaches 50% on the boundary,
and reaches full strength 4 m outside.

Use a small positive Start to begin strictly outside. A negative Start supplies
advance warning and ensures the effect is already visible at the crossing.

## Native chromatic-aberration power

Installing a chromatic-aberration material is not sufficient. Reforger's
morphine/regeneration screen effect installs
`UI/Materials/ScreenEffects_ChromAberrPP.emat`, then drives the shader through
the static `s_fChromAberPower` script binding. The base-game implementation
defines `0.05` as the material maximum:

```text
zonePower = strength * maximumChromAberPower
composedPower = max(nativeMorphinePower, zonePower)
```

RainbowVeil's modded `SCR_RegenerationScreenEffect` bridge captures the native
morphine result each UI update and composes the zone contribution with `max`.
This preserves a stronger morphine pulse, clears only RainbowVeil's contribution
on re-entry or teardown, and reuses the native material slot instead of
installing a competing post-process slot. **Maximum Power** is
authorable from `0.001` to the native maximum `0.05`; the default is `0.05`.

The bridge also honors the native screen-effect suspended/resumed lifecycle.
Death, controller loss, an invalid boundary sample, and component teardown set
only `zonePower` to zero. Camera/material ownership remains with the stock
screen-effects system.

## Configuration

The **Chromatic Aberration** group contains **Enabled**, **Start Percentage**,
**End Percentage**, and **Maximum Power**. Chromatic aberration and vision
darkening share **Local Tick Interval** in the **General** group, so both rules
read the same local sample whenever they start together. Start and End are
signed percentages; runtime rejects values outside `-100..100`, a nonpositive
window, or a maximum power outside `0..0.05`. Selecting another authored zone
reloads its values automatically; editing the active component in place still
requires restarting play.

## Validation requirements

Traverse below Start, exactly at Start, at the boundary midpoint, exactly at
End, and beyond End. Confirm the applied power resolves to `0`, `0.025`, and
`0.05` at 0%, 50%, and 100% strength with the default maximum. Apply morphine
inside and outside the window and confirm the visible result follows the
stronger native/zone power without flicker. Repeat death, camera replacement,
controller loss, UI suspension/resume, re-entry, and teardown.

API references: [BaseWorld post-processing][base-world] and
[Material scripting][material].

[base-world]: https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceBaseWorld.html
[material]: https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceMaterial.html
