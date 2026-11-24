# Environmental noises

[Rules module](README.md) · [Planned spooky radio stations](RADIO_VOICES.md)

- **Runtime class:** none
- **Status:** no environmental-noise system is implemented, and no source
  recordings are bundled

## Ogg cannot be referenced by an audio project

**Enfusion's audio pipeline does not take Ogg**. Across
the whole shipped game, zero of the 677 `.acp` files reference a `.ogg`; every
one references a `.wav`, and `WAVResourceClass` is the only sound resource type
under `Configs/System/ResourceTypes/*/Sound.conf`.

Using an Ogg recording means decoding to WAV first and authoring a `.meta` beside it,
as `Sounds/VehicleEffects/Samples/RV_VehicleStatic_LP.wav` does. That file is the
worked example: NASA's `598980main_stardust_tempel1.ogg` decoded to 48 kHz stereo WAV,
its silences cut and the joins crossfaded, then crossfaded tail-into-head so it
loops seamlessly, and consumed by the
hand-authored `Sounds/VehicleEffects/RV_VehicleStatic.acp`. See
[Vehicle effects](VEHICLE_EFFECTS.md).

## Possible future behaviors

Two environmental behaviors have been discussed but not designed into a stable
contract:

- a low-volume persistent background bed selected for one zone excursion; and
- short clips emitted at randomized intervals and world positions within an
  authored depth range.

Before implementation, a consumer must decide authority, synchronization,
spatial placement, valid spawn topology, overlap limits, late join, random seed,
volume curve, cleanup, and whether players in the same place should hear the
same event. Percentage depth should come from `RV_BoundaryQuery`; it should not
create a second zone-distance implementation.

Environmental playback is distinct from the proposed discoverable stations in
[Spooky radio stations](RADIO_VOICES.md).
