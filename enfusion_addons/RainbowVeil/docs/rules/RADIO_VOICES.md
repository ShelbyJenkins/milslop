# Spooky radio stations (planned)

[Rules module](README.md) · [Radio range](RADIO_RANGE.md)

- **Runtime classes:** none; every `RV_RadioStation*` and hidden-receiver name in
  this page is conceptual
- **Proposed server authority:** station timelines, transmitter state, station
  assignment, and hidden-receiver lifecycle
- **Proposed affected-client authority:** zone-depth gain and presentation-only
  audio processing
- **Status:** design and research plan only; no native VoN proof, station
  scheduler, receiver prefab, synchronization, or gain path is implemented

This document describes a possible synchronized-station feature. It is not
generic static attached to the first radio found. It is a set of real,
discoverable radio
stations carrying synchronized prerecorded audio. Players may find a station
by manually tuning an ordinary radio. Entering the RainbowVeil zone also
assigns the player a hidden receiver tuned to one random active station, then
fades that station in as the player moves deeper into the zone.

Do not treat the engine paths, frequency table, or compatibility assumptions
below as current runtime facts until the corresponding tests are rerun against
the target Reforger version. Several important interactions live in native game
code rather than RainbowVeil scripts.

## Intended experience

- Several undocumented frequencies carry voices, number stations, music,
  interference, or other authored recordings.
- An ordinary vanilla radio can discover them by tuning through its supported
  frequencies.
- Everyone listening to the same station hears the same clip and station
  timeline. Randomness selects a station for a player; it does not select a
  different clip for every listener.
- On zone entry, the server assigns a station and provisions a hidden,
  receive-only radio for that player.
- The hidden receiver is absent from the inventory UI and VoN transmit menu and
  cannot be held, dropped, tuned, or selected for transmission.
- Received gain begins effectively silent at the zone boundary and rises
  smoothly with normalized interior depth.
- Leaving the zone fades the assigned station out and removes or disables the
  hidden receiver.
- Death, respawn, disconnect, character replacement, and rule teardown cannot
  leave hidden radios behind.

This feature should coexist with ordinary player VoN. It must not retune,
replace, mute, or change the encryption key of a player's visible radios.

## Source recordings

The project bundles no source recordings. Selection, licensing review, loudness
normalization, resource import, and mapping into actual sound events are
implementation work.

## Engine research to reverify

These observations came from vanilla scripts, prefabs, public API material, and
Bohemia audio documentation during the original design pass. They do not prove
the proposed end-to-end behavior and should be reverified before implementation.

- `VoNComponent.SoundEventPriority(eventName, values, priority, ignoreQueue)` is
  documented as transferring an AI sound message through VoN.
- `VoNComponent.SetCommMethod(ECommMethod.SQUAD_RADIO)` and
  `SetTransmitRadio(BaseTransceiver)` select radio transmission and its source
  transceiver.
- Radio reception requires compatible frequency, encryption, power, and range.
- `SCR_VoNComponent.OnReceive` supplies the exact receiving
  `BaseTransceiver`, received frequency, and transmission quality.
- `BaseRadioComponent.SetTransceiverFrequency` changes a frequency and
  synchronizes it with the server.
- `SCR_GadgetManagerComponent` creates VoN-menu entries only for inventory
  gadgets whose type is `EGadgetType.RADIO` or `RADIO_BACKPACK`.
- `SCR_VONController` uses those entries to choose the outgoing transmission
  method and calls `SetTransmitRadio` when the player transmits.
- `SCR_ItemAttributeCollection` can make an item invisible and non-draggable in
  the inventory UI.
- `RadioBroadcastManager` synchronizes diegetic playlists with track IDs and an
  `Offset` signal. It is not tactical radio VoN, but its replicated-clock and
  playback-offset design is the reference for late listeners.
- Audio files are packaged mod resources on every client. A dedicated server
  owns the schedule and routing; it does not play an audible local copy or send
  the original `.snd` file over the network.

### Vanilla compatibility envelope

Vanilla radios do not all share the same band or transmitting range. Their
faction encryption keys are also different.

| Radio | Tunable band | Step | TX range | Vanilla encryption |
|---|---:|---:|---:|---|
| US AN/PRC-68 | 32–68 MHz | 0.2 MHz | 1,300 m | `chickenNuggets` |
| US AN/PRC-77 | 30–76 MHz | 0.2 MHz | 2,000 m | `chickenNuggets` |
| USSR R-148 | 38–54 MHz | 0.2 MHz | 1,300 m | `coldBorscht` |
| USSR R-107M | 20–52 MHz | 0.2 MHz | 2,000 m | `coldBorscht` |
| FIA R-148E | 38–54 MHz | 0.2 MHz | 1,300 m | `candleSauce` |
| FIA RF-10 | 20–52 MHz | 0.2 MHz | 2,000 m | `candleSauce` |

The shared vanilla band is 38–52 MHz. Station frequencies should be aligned to
the 0.2 MHz tuning step and selected from a reserved list after excluding
current squad and platoon frequencies. `45.0 MHz` is a useful test frequency,
not a committed production frequency.

One station needs one synchronized mirror transmitter per supported encryption
domain. A single `BaseRadioComponent` owns one encryption key, so three small
transmitter entities are clearer than mutating one transmitter between keys:

```text
Station 45.0 MHz
├─ US mirror    — chickenNuggets
├─ USSR mirror  — coldBorscht
└─ FIA mirror   — candleSauce
```

Custom radio mods may introduce additional encryption keys and bands. Support
for those should be a later transmitter-key registry, not hard-coded into the
first proof.

## Proposed runtime architecture

```text
RV_RadioStationManagerComponent (does not exist)        server
  station definitions
  current clip, sequence, start time, duration
  station frequency and transmitter mirrors
  player -> assigned station / hidden receiver
                         │
                         ├── US transmitter
                         ├── USSR transmitter
                         └── FIA transmitter
                                      │ native VoN routing
                                      ▼
                    ordinary radio or hidden receiver
                                      │
                                      ▼
                    RV_SpookyGain (not authored) from local zone depth
```

### Station definition

Each authored station should contain:

- stable station ID;
- display/debug name that is never shown to players unless desired;
- aligned frequency in kHz;
- ordered, random, or weighted clip list;
- optional silence ranges between clips;
- transmitter range and world position;
- mirror encryption keys;
- ACP sound-event or bank mapping;
- default priority and whether a higher-priority clip may interrupt it.

The server's live station state should contain:

- station ID and current clip ID;
- monotonically increasing sequence number;
- authoritative server start time;
- known clip duration;
- next transition time;
- current enabled/disabled state.

Persist identifiers and times, not audio handles. Audio handles are local and
cannot be authoritative network state.

### Station scheduler

Only the server chooses the next clip. When a clip starts, it updates the
station state and invokes the same authored sound event on every encryption
mirror during the same server update. All mirror transmitters must use the same
frequency, sequence, clip ID, and start time.

The first implementation should prefer native radio VoN:

1. Configure the transmitter's `VoNComponent` for `SQUAD_RADIO`.
2. Select its station transceiver with `SetTransmitRadio`.
3. Call `SoundEventPriority` for the selected custom event.
4. Let the radio manager route the transmission by range, frequency, and key.

This is the most authentic path and automatically makes ordinary radios useful.
It remains provisional until a dedicated-server test proves that custom long
clips, late tuning, and mirrored transmitters behave correctly.

### Hidden receiver

The preferred first prefab is an invisible inventory item containing:

- `RplComponent`;
- `InventoryItemComponent` with an `SCR_ItemAttributeCollection` configured as
  invisible and non-draggable;
- zero authored weight and volume where accepted;
- powered `BaseRadioComponent`;
- exactly one unmuted `RadioTransceiver`;
- no model, actions, inspection animation, or tuning interactions;
- no `SCR_RadioComponent` and therefore no radio-gadget VoN entry.

On zone entry, the server spawns and inserts the receiver, applies the player's
faction encryption key, and tunes its single transceiver to the assigned
station. Store the receiver entity or replication ID in the player's assignment
record; do not rediscover it by scanning for an arbitrary carried radio.

Whether `BaseRadioComponent` receives while `SCR_RadioComponent` is absent is a
required engine test. If it does not, use a custom `SCR_RadioComponent`
subclass whose `GetType()` returns `EGadgetType.NONE`. That retains the vanilla
radio-gadget lifecycle while keeping it out of the `RADIO` and
`RADIO_BACKPACK` menu-registration branches.

An entity attached directly as a child of the character would avoid consuming
inventory capacity, but possession-based native receiver resolution is not
documented for that arrangement. Test it only if the invisible inventory item
consumes capacity or fails when the player's storage is full.

### Zone-depth gain

The server assigns the station, but the affected client owns the smooth audio
presentation. Derive a normalized value with `0` at the entry boundary and `1`
at the authored full-intensity depth. Feed it into a custom receiver VoN ACP as
an external signal or audio variable such as `RV_SpookyGain`.

Use a gain/dB curve rather than linear perceived volume. A starting curve is
approximately silent (`-60 dB`) at the boundary and `0 dB` at full intensity,
with an ACP smoother to prevent clicks when the zone sampler updates. Exact
curve, maximum volume, attack, and release require human listening tests.

`SCR_VoNComponent.OnReceive(... receiver, frequency, quality)` must identify
whether the current reception came through the hidden transceiver before
applying spooky gain. Vanilla VoN uses a shared receiver processing path, so
simultaneous normal and spooky transmissions may share or overwrite audio
state. Per-radio gain is not considered solved until this is tested with a
player speaking on an ordinary radio during a spooky clip.

### Exit and lifecycle

On ordinary zone exit:

1. Set the local target gain to zero and allow the release fade to complete.
2. Power off or mute the hidden receiver so no new clip begins.
3. Ask the server to delete the replicated receiver and clear the assignment.

The server must immediately clean up without waiting for a fade on death,
respawn, disconnect, controlled-character replacement, station shutdown, or
game-mode teardown. The client may still perform a short cosmetic release when
it remains alive.

## Synchronization design and decision gate

Native VoN is expected to give all currently eligible receivers the same
transmission. It is not documented whether a receiver tuned after a long AI
clip begins joins that stream at its current position. This must not be guessed.

The server should maintain the station clock even when native VoN appears to
work. For any station state, a client can calculate:

```text
playback offset = synchronized server time - clip start server time
```

After testing, choose one of these paths:

1. **Native VoN only — preferred.** Use it if late tuning joins the current
   stream, mirrored encryption transmitters remain acceptably synchronized,
   and hidden-receiver gain can be isolated.
2. **Clocked hybrid receiver.** Keep native VoN for manual discovery, but let
   the assigned hidden receiver play the same packaged clip locally at the
   replicated offset. Use this only if native VoN cannot provide late-join
   offset or isolated gain. Suppress duplicate playback if a visible radio is
   manually tuned to the assigned channel.
3. **Custom clocked station audio.** Borrow the `RadioBroadcastManager` pattern
   of track ID plus `Offset`. This gives deterministic late-listener playback
   but requires custom radio-routing behavior and is the least native option.

Do not commit to paths 2 or 3 until path 1 fails a recorded test. Likewise, do
not claim sample-accurate synchronization: acceptable perceptual sync and exact
station state are the goals.

## Implementation sequence

### 1. Build a disposable native-VoN proof

- One custom two-to-five-second clip and one ACP event.
- One server-owned scripted speaker with `VoNComponent`.
- One radio transmitter on a fixed test frequency and test encryption key.
- Two clients: one compatible receiver and one deliberately incompatible
  receiver.
- Log clip sequence, server start time, frequency, key, and every receiver-side
  `OnReceive` callback.

No zone logic, hidden item, random playlist, or production audio belongs in
this proof.

### 2. Prove ordinary-radio discovery

- Use a normal vanilla radio and manually tune in 0.2 MHz steps.
- Verify same-frequency/same-key reception and wrong-key isolation.
- Repeat with US, USSR, and FIA mirror transmitters started on the same server
  update.
- Inspect live squad and platoon frequencies and implement reserved-frequency
  collision filtering.
- Test the intended transmitter position and range against the actual zone.

### 3. Prove the hidden receiver

- Spawn the minimal invisible radio on the server and insert it on zone entry.
- Assert that the local VoN-entry count does not increase.
- Confirm that `OnReceive.receiver` is the hidden transceiver.
- Test full inventory, every supported loadout, death, respawn, disconnect, and
  repeated enter/exit cycles.
- If required, test the `EGadgetType.NONE` fallback and then the attached-child
  alternative in that order.

### 4. Add the authoritative station timeline

- Implement deterministic clip selection and sequence numbers.
- Import real station clips and record/regenerate their durations.
- Replicate current station state for join-in-progress clients.
- Trigger all encryption mirrors from one station transition.
- Add diagnostics that print calculated playback offset on each client.

### 5. Add and isolate the gain ramp

- Author `RV_SpookyGain` in the receiver VoN ACP.
- Update its target continuously from local normalized zone depth.
- Use `OnReceive.receiver` to scope the gain to the hidden receiver.
- Tune attack, release, gain curve, distortion, filtering, and static.
- Speak over ordinary radio VoN while a spooky transmission is active.

### 6. Harden multiplayer lifecycle

- Dedicated server with at least two clients.
- Join in progress during silence and during a long clip.
- Character replacement and faction change while inside the zone.
- Multiple zones, stations, and players assigned to different channels.
- Server hitch, packet loss, repeated tuning, and simultaneous transmissions.
- Soak test for orphaned receivers, queued audio, duplicate clips, and station
  drift.

## Required fact-finding tests

The following questions block architecture decisions. Instrumentation can prove
state and callbacks, but it cannot prove that the result sounds or feels right.

| Question | Instrumented evidence | Human in-game check | Decision unlocked |
|---|---|---|---|
| Does a custom `SoundEventPriority` event traverse radio VoN on a dedicated server? | Server event log and receiver `OnReceive` log | Confirm the intended clip is audible and radio-filtered | Whether native VoN is viable |
| Does routing respect frequency, key, power, and transmitter range? | Matrix of callback/no-callback results | Walk the range boundary and listen for unexpected leakage | Transmitter configuration |
| Can a vanilla radio discover the station through manual 0.2 MHz tuning? | Logged receiver frequency | Tune through the radio UI and confirm the station is understandable to find | Discovery UX |
| Can a listener tune into a clip already in progress? | Log tune time, clip start, and expected offset | Confirm whether audio joins mid-clip, restarts, or stays silent | Native-only versus clocked playback |
| Are three encryption mirrors acceptably synchronized? | Same sequence and server start time on all mirrors | Two or more listeners compare playback; recordings are useful | Mirror-transmitter design |
| Does join in progress recover current station state? | Replicated sequence, clip ID, and calculated offset | Join during a long clip and judge the heard position | Station clock and offset path |
| Does `BaseRadioComponent` receive without `SCR_RadioComponent`? | `OnReceive` identifies the minimal prefab's transceiver | Confirm audio is actually heard | Preferred hidden prefab |
| Is the hidden item absent from inventory and VoN UI? | Inventory contains entity; VoN-entry count unchanged | Inspect inventory, quick slots, radio radial, and transmit cycling | Hidden-item acceptance |
| Does the invisible item reserve capacity or fail in full storage? | Insertion result and before/after storage metrics | Confirm no visible empty/blocked slot appears | Inventory item versus child entity |
| Can `RV_SpookyGain` affect only reception through the hidden radio? | Log active receiver and gain target | Compare spooky and normal radio levels | Per-receiver ACP feasibility |
| What happens during simultaneous ordinary and spooky VoN? | Log both receive callbacks and stream state | Listen for gain pumping, cutoff, duplication, or wrong routing | Shared-stream mitigation |
| Does the fade track zone depth smoothly? | Log depth, target gain, and smoothed gain | Walk slowly and quickly across the boundary; listen for steps and clicks | Final gain curve and smoothing |
| Does a range sphere fit the authored zone sufficiently? | Plot distance/range against zone membership | Walk corners and nearby outside areas with a manually tuned radio | Placement, range, or scripted gating |
| Are lifecycle cleanup paths complete? | Receiver counts return to zero after every transition | Check UI/audio after death, respawn, reconnect, and exit | Release readiness |

### Tests that explicitly require a human

At least one human must operate an in-game client for all audible or UI
acceptance. Two humans, or one operator running two audible clients, are needed
for perceptual synchronization and simultaneous-radio tests. A log-only,
headless, or script-unit test cannot approve:

- whether the expected recording is audible rather than merely triggering;
- radio filtering, intelligibility, distortion, dropouts, and static balance;
- whether two listeners perceive the same point in a clip;
- smoothness and dramatic pacing of the depth-based fade;
- clicks, restarts, double playback, gain pumping, or stream interruption;
- discoverability while physically tuning a vanilla radio;
- absence from inventory, quick-slot, inspection, and VoN radial interfaces;
- whether normal squad communication remains usable during the effect.

Record the game version, server type, radio prefab, faction, frequency, key,
station sequence, and clip ID for every human result. A short video with client
audio is preferable for sync, fade, and overlap failures.

## Automated coverage after the engine proof

Once the native behavior is known, script tests should cover everything that
does not require rendering or listening:

- deterministic station selection from eligible station IDs;
- reserved-frequency validation, 0.2 MHz alignment, and vanilla shared-band
  bounds;
- exclusion of current squad and platoon frequencies;
- playlist sequence, silence timing, clip duration, and rollover;
- server-time-to-playback-offset calculation;
- normalized zone-depth-to-gain mapping and clamping;
- one assignment and one receiver maximum per player;
- mirror transmitter configuration equality;
- cleanup idempotence for exit, death, respawn, disconnect, and teardown;
- stale sequence rejection and join-in-progress state restoration.

## Release acceptance

The feature is ready only when:

- ordinary vanilla radios can discover at least one station;
- all supported faction keys hear the same station timeline;
- wrong frequencies and keys do not receive it;
- zone entrants receive one server-assigned station without visible inventory
  or transmit-menu changes;
- volume rises and falls smoothly with zone depth;
- late tuning and join in progress have defined, tested behavior;
- ordinary radio speech remains usable during spooky playback;
- no hidden receiver survives any cleanup path;
- dedicated-server logs remain free of repeated VoN, replication, and missing
  resource errors during a multiplayer soak test;
- human testers approve discovery, synchronization, fade, and overlap behavior.

## References

- [Voice over Network audio processing][von-audio]
- [`VoNComponent` API][von-component]
- [`BaseRadioComponent` API][base-radio]
- [`BaseTransceiver` API][base-transceiver]
- [Radio Broadcast Manager synchronization][broadcast-manager]

[von-audio]: https://community.bistudio.com/wiki/Arma_Reforger%3AAudio%3A_Voice_over_Network
[von-component]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceVoNComponent.html
[base-radio]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceBaseRadioComponent.html
[base-transceiver]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceBaseTransceiver.html
[broadcast-manager]: https://community.bistudio.com/wiki/Arma_Reforger%3AAudio%3A_Radio_Broadcast_Manager
