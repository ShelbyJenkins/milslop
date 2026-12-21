# Boat sound

Keep suitable inherited vehicle audio. Append projects with `SCR_VehicleSoundComponent >
Filenames +` so shared water, impact and destruction events remain available. Loading an
ACP makes its events available; a native trigger or explicit event call must still play them.
Place sound points at the machinery or interaction they represent.

## The '79 Catalina's sound set

Catalina uses an RPM-layered engine project, stock horn, crashes, rain and animation audio.
Its animation set maps the S105 engine start and stop clips. The start clip raises the
starter event; the stop clip lets the graph leave its stop state and accept another start.
Keep those mappings when replacing helm animation or engine audio.

Catalina enables **CBM Hard Stops Only** and **CBM Light Hit Sounds**, so a hard stop plays
the stock car crash with its particles and a lighter hit on terrain or a static object plays
the crash sound alone, at the volume its collision momentum gives.

Tune layer frequency constants and crossfades against the actual engine range. Keep road
wheel, suspension and gearbox cues silent. The sound points and ACP assets own placement
and gain; `ArmaAssets/Catalina79/PROVENANCE.md` in the private repository owns recording
sources.

## The HMAS Adelaide's horn

The ship horn loops its steady sustain while held and plays its decay on release. Adjust
loop points and gain in the horn project. Keep the Horn point above the bridge rather
than at the ship origin.

## The HMAS Adelaide's engine loop and deck rain

Adelaide's stopped-ship idle follows the hull-intact Trigger signal, so it can play with
the engine off and stops when the hull is destroyed. Engine-room, hangar and bridge loops
follow native engine state and RPM, with separate distance falloffs. Deck rain follows
the native rain signal and uses a flight-deck-sized box emitter.

The running engine-room loop uses the prefab's **Stern** sound point, 82 m aft of
centre. It and the forward hangar loop reach 200 m from their respective points.
Their Audio Editor amplitude curves use a reciprocal body and an S-curve over
the final 50 m to ease into silence. The stopped-ship idle keeps its Engine point.

Keep engine cues driven by native state so mechanical failure and CBM drowning silence
them. Audition the bridge, machinery spaces, deck and shore separately when tuning ranges.

## The HMAS Adelaide's hull impacts

Adelaide's crash project maps native front, side, top and bottom impact events to stock APC
metal impacts and decays, pitched down six semitones. Collision momentum controls
volume; terrain and silent static objects need no sound component of their own. Gain stays
full within 15 m, drops steeply along a reciprocal curve to 1 percent at 300 m, then
eases to silence at 400 m from the impact.
Tune bank gain, pitch and falloff in the crash project's Audio Editor graph.

Core adds **Hull impacts** to the inherited `SCR_ImpactEffectComponent` in Workbench.
Adelaide enables **CBM Hard Stops Only**: native crash sound and particles require a
fixed obstacle, at least 2 m/s horizontal speed before contact and at most 50 percent
of that speed remaining afterwards. The contact must also change velocity along its
normal by at least the native 0.8 m/s threshold. Vehicles and their parts, characters,
dynamic bodies and destructible physics responses are excluded. Wave heave, glancing
contacts and small objects that do not halve the hull's speed cannot trigger the crash.
Native strongest-contact selection, nearby-contact suppression and replication still
handle accepted impacts. Collision damage and water-entry effects are unchanged.
**CBM Light Hit Sounds** lets a lighter hit on a fixed obstacle that changes velocity along
its normal by at least 0.8 m/s play the crash sound without particles.

## Montique's engine

Montique plays its own copy of the Ural-4320 engine project. Every sound in it uses the
prefab's **Propeller** sound point at the propeller hub; the Engine point stays at the
engine for the inherited engine-fire sounds. Each Sound node is 7.1 dB under the truck's.
The **ENGINE_PITCH** constant of 0.9506 lowers the RPM layers 5 percent, and the other
banks carry 0.53 semitones, 3 percent, less pitch. Each RPM layer's bank has a **Pitch
variance** of 0.17 semitones, about 1 percent, so the layers play slightly out of tune
with each other.

The five RPM samples are spread over the boat's 840 to 6,000 rpm, each playing at its
recorded pitch at one point: RPM_0 at idle, RPM_1 at 1,680, RPM_2 at 2,874, RPM_3 at
4,286 and RPM_4 at 6,000. The loops signal plays RPM0 unpitched at **RPM_IDLE** (840)
and RPM4 unpitched at 35 times the RPM4 constant, so **RPM0** to **RPM4** are the truck's
values times 2.829 (6,000 / 35 / 60.6), and **RPM_MAX** of 6,000 holds the pitch above
the top. **RPM_RED_LINE** of 4,500 sets where the damaged-engine signal's volume rise
ends.

The Amplitude node keeps the stock 1/r curve with its 3 m inner and 230 m outer range;
slope factor 7.5 instead of 15 makes it steeper. Gain is slope / (slope + distance -
inner range) out to 113 m, then falls along a tangent straight line to silence at 230 m:
-6 dB at 10.5 m, -12 dB at 25 m and -24 dB at 114 m from the propeller. Tune volume on
the Sound nodes, pitch on the constant and banks, and falloff on the Amplitude node in
the Audio Editor.

## Montique's hull impacts

Montique enables the same **CBM Hard Stops Only** filter with its defaults and sets the
inherited **Effect Magnitude** to 0, so an accepted stop always spawns the contact
material's smallest blast. Its crash project is Adelaide's graph with stock car wood
crash and bottom thud samples, at -10 and -6 dB and pitched down three semitones,
in place of the steel banks. Gain stays full within 3 m, falls to 1 percent at 60 m
and is silent at 80 m.

## Anchor operation sounds

Core's small and large anchor presets assign their ACP and lowering/weighing events to
`DeploymentPoint > PM_AnchorPresentationComponent`. Physics Moorings owns playback; Core
owns the [recordings](../PROVENANCE.md#anchor-recordings).
The command hold and Start Lowered are silent. Timed lowering and
weighing loop the event at the cable exit and stop it when the operation ends.

Tune **Winch audio > Sound Range** and **Sound Volume** in Workbench. Range sets audible
metres; volume multiplies the authored mix. Zero in either mutes both operations. A range
change does not require editing the ACP.

For a custom preset, override **Winch audio preset > Sound Falloff**: X is listener distance
divided by Sound Range and Y is amplitude. Reuse the inherited curve block ID. Sound Fade
Out controls the operation-completion fade.

Custom ACPs must wire the deployment point's volume signal to dynamic linear gain and
retain flat native attenuation over the supported range. `CBM_AnchorVolume.sig` supplies
that connection. Missing gain wiring prevents safe playback. Cable snap sounds belong to
the assembly's separate Snap Effect, not the winch events.

## Listening check

Listen to startup, idle, acceleration, reverse, stop, horn, rain, water entry, collision,
damage and destruction. Check anchors from the helm, alongside and beyond their range.
Repeat with a remote pilot and observer. Add new wash, flooding or mechanism cues only
when a listening check identifies a useful gap; a sample present in an ACP does not prove
that gameplay triggers it.

For Adelaide, ground the bow and keel on terrain and strike a silent static structure
alongside. Listen from the helm, both ends of the deck and shore with the engines running.
Confirm hard stops sound, while vehicle strikes, breakable props, glancing blows, resting
contact and open-water travel do not. Check the steep fade beyond 15 m, quiet tail at
300 m and silence at 400 m. Repeat with a remote pilot and observer.

Use the native [sound-component guide](https://community.bistudio.com/wiki/Arma_Reforger%3AAudio%3A_Sound_Components)
for component setup. [Engine checks](checks.md) owns the boat check procedures.
