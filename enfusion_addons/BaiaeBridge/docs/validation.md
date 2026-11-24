# Baiae Bridge validation

Follow the [shared validation rule](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/validation.md).
Compilation checks code and resource structure; it does not establish game behavior.
Run these checks in fresh `BB_MooringDemo` sessions with a host and connected client.
Change settings in Workbench before Play. Restart between destructive cases.

[Automated regressions](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/BaiaeBridge/tools/tests/README.md) cover
damage, reset, teardown, sea-state breaking, flooding, a single-line dock's
turn in current, AI crossing before and after hinge reset, removal of a deleted
deck's navigation surface, and physics cost. Player interaction, alternate
bridge layouts and appearance still need observation.

## BB-OBS-MOORING - Dock and bridge setup

- The four shore docks form three hinges; the offshore dock stays independent.
  Every dock has four cables, and the bridge has four attached fasteners.
- Dock-end bolts pin to the inner shore dock; beach bolts anchor on terrain.
  Hulls settle without persistent drift, self-collision or immediate breaks.
- Reverse the bridge and repeat, then place it dock to dock and ground to ground:
  either bolt pair must hold a dock or terrain end without positional play.
  The server log reports each end's fitted ramp; none may end above its surface. With the
  bridge's Show Ramps on, every terrain end's 30 s movement line must be within 2 mm.
- Spawn the bridge several metres above the beach. It must fall, seat on its
  bolts and pin, rather than pin where a bolt first touches something.
- Measure both shore bolt positions through wave cycles, including their full
  vertical range. Per-frame residuals alone can hide slow movement on the ground.
  Dismantling one shore bolt must release the paired hinge while the other holds;
  resetting the bolt must restore the hinge.
- Repeat Skau Point arena spawns with a connected client. Both shore bolts must
  remain attached through dock settling and hinge alignment. Check the server log
  for immediate fastener stretch breaks; the bridge bolts allow 0.07 m of stretch.
- The support box under the +Z end is off while that end's bolts hold. Check
  rock clearance and micro-jitter at rest and under vehicle crossings, then
  release both of that end's bolts and verify it rests on the box without clipping.
- Inspect bracket seating, bolt plates and both clevis halves while the bodies move.
  Open dock ends have hidden, inert clevises with no damage or wrench actions.

## BB-OBS-DOCK-CONFIGURATION - Settings resolve per property

- Change global mooring, hinge and flooding settings. Unedited docks inherit them;
  explicit instance and derived-prefab values win. Reverting one value restores inheritance.
- Include zero Break Strain, a false hinge option, an empty effect and a value equal
  to the stock default. Each explicit override must survive global changes.
- Repeat with a derived configurator, a dock spawned after startup, global Enabled off,
  and Use Global Configuration off on one dock. Existing docks capture settings once.
- Two enabled configurators must report an error and leave local settings in effect.

## BB-OBS-SNAP-STRENGTH - Cable strength changes add

- Set both Snap Strength Change percentages to 25. Dismantle two mounts in sequence:
  survivors accumulate 25%, then 50%, of their original threshold. Other docks and bolts do not change.
- Reverse a mixed Min/Max range; one draw per snap must affect all current survivors equally.
  Resetting preserves a line's prior total; an already broken line receives no new changes.
- Try -60 twice: remaining stretch allowance reaches zero, rather than disabling failure.
  Authored Break Strain zero still disables strain breaking; destroyed mounts still release cables.

## BB-OBS-FITTINGS - Damage and wrench work

- Shoot and blast exposed mounts, bolt plates and both halves of a joined clevis.
  Damage reaches the correct fitting: mounts and bolts have 3000 health, clevis joints 1700.
  A blast may damage nearby fittings too. A direct PG-7VM hit must destroy the struck fitting.
- A destroyed mount stays visible and releases its cable. A destroyed bolt hides and releases
  its fastener. Destroying one clevis hides both of its halves; the other joint still holds.
  Destroying the last joint parts the hinge. Hidden bolts and male clevises retain reset interaction.
- Hold the repair wrench within 3 m of each use point. Dismantle takes 10 s and causes
  the same release as destruction. Repair advances to the next health quarter every 2.5 s;
  releasing the wrench keeps completed work. Both actions must stop when no longer eligible.
- Reset takes a 10 s hold, then pulls over the configured Pull Time, normally 2.5 s.
  Mounts reconnect and winch their cable; bolts reseat; a clevis rejoins separated docks.
  A clevis reset while its other joint holds restores only that joint, without another pull.
- Move a destroyed fitting beyond its reset allowance: Reset must disappear. Snap Distance is 2 m;
  mounts also allow their fixed cable length and breaking extension. A failed pull stays destroyed.
  The repair animation must end on cancellation.

## BB-OBS-COUPLER - Capture, travel, overload and deletion

- Offset a neighbouring dock inside Capture Distance and Capture Angle: it must pull into
  alignment and join. Found within probe reach but outside either limit, it must stay
  unjoined, with no visible clevises, and receive no pull when waves later carry it within
  them.
  The editor's chain alignment must undo cleanly and preserve prefab fitting transforms.
- Exercise relative pitch, yaw and roll. Pins stay seated and hull ends remain clear within
  the authored travel limits. Ordinary settling must not break a healthy hinge.
- With finite Break Impulse, overload a joined hinge: all constraints release, both joints
  are destroyed, and the break sound/particles occur once. Zero disables load-based breaking.
- Delete either dock or its hinge marker. Surviving bodies must move freely without stale
  constraints, repeated effects or callbacks into deleted entities. Repeat after a reset.

## BB-OBS-HULL-REPAIR - Flooding and wreck lifetime

- Damage an intact hull in stages. Lost health lowers the dock; each completed hull-repair
  loop at the marked wall restores the next quarter and reduces flooding. No prompt appears at full health.
- Enable flooding diagnostics. With Flood Seconds and Drain Seconds set to 60, damage a dry
  hull to 50% health: logged water should reach 0.5 in 30 seconds and stop rising.
  Repair it fully: water should drain to zero over 30 seconds while the dock rises gradually.
  Repeat with starting damage and with a dock override of the world configurator's timing.
- Destroy a dry hull: water should rise from zero to one over Flood Seconds without an
  immediate full sinking force. The extra sinking margin ramps in over the final quarter.
  Repeat on an already partly flooded hull; only the remaining fill time should be needed.
- Destroy the hull: it sinks, cannot be repaired and is handed to the server garbage system,
  including in water too shallow to meet Sunk Depth. Brief submersion must not count as sinking.
- With a short Wreck Lifetime, confirm garbage insertion and eventual deletion when garbage
  rules permit. Zero must leave the wreck unregistered by this component. The seabed supports sunk hulls.

## BB-OBS-ROPES - Cable presentation

- Inspect every cable near and far, at low and high frame rates. Its exit stays attached to
  the moving socket, clears the bracket/hull, sags when slack and straightens under tension.
- Break and reset a cable. Release effects occur at its mouth once, the loose rope falls,
  and reconnection restores the seated socket and continuous cable without stray segments.

## BB-OBS-VEHICLE-CROSSING - Traversal and contact

- Walk both lanes and drive the UAZ, BTR and Ural across every seam and both bridge ends,
  slowly from a standstill and in both directions, with each end on a dock and on terrain.
  Wheels must not catch on lips, bolts or clevises; at each bridge end they ride a hidden ramp above the drawn slope.
  Characters stand on shown bolts and clevises; vehicles pass over them without a hard hull collision.
- **BB-OBS-LADDER-CLIMB:** swim to each ladder, climb to the ledge and cross the wall onto the deck.
  The climb must follow the moving dock without a fall, reversed exit or climb-down prompt.
- **BB-OBS-TOOLBOX:** each electrical box starts with one wrench; taking it changes only that box.
- **BB-OBS-VEHICLE-CRASH:** low-speed wall contact must not produce catastrophic damage from dock motion.
  Compare Static To Vehicle Crashes on/off; with it on, only vehicle momentum contributes.

## BB-OBS-REPLICATION - Authority and late join

- The BB regression measures shore-bolt vertical range every frame for 30 seconds
  on both peers and fails above 2 mm. Inspect client endpoints and seams as well.
- Place rocks beneath the centre and edge of the ramp and beyond a terrain end. Check
  clearance and motion with all bolts intact, shore bolts released, then all bolts
  released. Allow each release to settle; the ramp must remain physically supported
  without clipping, and the fitted ramp must lie over the rocks without twitching.
- Repeat with CBM loaded, at low client frame rates, and after a late join. Both
  add-ons' playback hooks must run; docks and bridges share a playback moment.
- Repeat damage, wrench work, breaking, resets, traversal and hull sinking from the client.
  Host and client must agree on bodies, health, action eligibility, clevises, bolts, sockets and ropes.
- Join after a break and again after a reset: current state must arrive without old one-shot effects.
  Dropping the wrench, leaving reach or losing consciousness before completion must prevent work.
- Repeated Play/reload and body deletion must leave no stale callbacks, joints or visible rope fragments.
