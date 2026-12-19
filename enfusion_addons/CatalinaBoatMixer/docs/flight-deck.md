# Flight deck

CBM **Core** carries vehicles, cargo and people on a moving ship's deck. This page records
how that works and why it is built this way, so the same ground is not covered twice. Add
new findings here. [Checks](checks.md#demo-deck-cargo-and-helicopters) owns the acceptance
criteria, and the last section is the guide for fitting a deck to a ship.

## In short

- The engine's tyres and landing skids grip the world, not the surface under them. Left
  alone, a parked jeep stays where it is while the ship sails out from under it.
- Core takes the deck's velocity off each vehicle just before the engine's vehicle step
  and puts it back just after (the **carry**), and pins bodies that stand still to the
  deck with breakable joints (the **hold**).
- In multiplayer a client draws the ship about 0.2 s behind the server but simulates the
  vehicle it drives in the present. The two machines' copies of that vehicle can agree
  against the deck or in the world, never both: at 12 m/s they are 2.5 m apart.
- The engine corrects a client's vehicle by comparing world positions. On a deck that
  comparison is wrong every time. It caused the jumps, the tyre squeal and the parking
  drift.
- Core stops the comparison where it cannot work. On the deck the server sends no
  corrections and every machine places the vehicle on one shared deck track. Beside the
  ship the pilot's machine is in charge of its vehicle and the server follows it against
  the ship. Away from the ship normal correction resumes.
- A vehicle stays with the player at its controls from the moment they sit down, and a
  player who gets out stays beside its door.
- Still open: a driver sees their own car on the deck 0.18 s late, so it answers the
  wheel late; a frame of wrong speedometer and two or three steps of tyre slip as a
  driver sits down; a jump of 2 to 4 cm and of the airspeed needle at touchdown; and a
  bullet lands astern of where a client draws anyone aboard, 0.8 to 1 m at 25 mph and
  further with ping.

## How the engine behaves

Measured in this add-on's checks and read from the script API and the base game's scripts,
on Reforger 1.9 unless a line says otherwise. Check a fact again before building on it.

### Vehicles

- Tyres and skids are raycast suspension that reads the body's world velocity. Friction
  settings make no difference, even at 100. With the deck's velocity taken off for the
  vehicle step, a handbraked car on a moving surface stays put.
- The solver takes up the deck's acceleration one step late, so a free vehicle trails a
  deck that speeds up or slows.
- The vehicle simulation keeps its own velocity, acceleration and wheel speed. Script can
  set none of them, and `OnTransformReset` does not refresh them.
- The vehicle systems run inside the world's `SimulatePhysics` update, before an entity's
  `EOnSimulate`. A listener on `OnWorldSimulatePhysicsInvoker` runs after them.
- Linear damping acts on world speed, and far from the world origin a ship's travel
  rounds to the float grid the same way every step. Both show as slow creep of everything
  aboard (measured on 1.8).
- In a world without terrain the client crashes as a player enters a car unless wheel
  track marks are off. `CBM_VehicleWheelEffects.c` switches them off there.

### Network

- The server keeps simulating a vehicle that a client drives. When the copies differ in
  the world by more than an allowance, the client's copy is snapped and its recent steps
  are run again. No script callback runs during that re-run, so the carry is missing
  from it.
- `SetAllowance` on the car and helicopter movement components is the only control over
  this, and it has no getter. Wide allowances stop corrections without bringing the
  copies together: a helicopter flown that way ended 6 m apart between machines.
- The deck sets the native defaults when it stops overriding a vehicle's allowances. A
  script that wants other allowances sets them again every physics step.
- A script component on a vehicle or ship that another machine simulates gets no
  simulate events. World-system update points run on every machine.
- A client's copy of the ship is about 0.2 s behind the server, and its rotation arrives
  in small steps: 11 cm at 90 m from the ship's origin.
- The game hands a vehicle to its driver's machine as they sit down and back to the
  server as they get out. Engine start runs on the owner, and a change of owner aborts it.
- A machine that is handed a vehicle starts simulating it from the velocity the server
  last sent, which is the vehicle's velocity over the world, whatever its own copy's body
  has by then. On a deck that is the ship's speed. The first step shows it on the
  speedometer, and for the next two or three the tyres slip until the wheels stop.
- A car the server owns does not drive from a player's copied controls.

### Drawing

- A vehicle the client simulates is drawn one physics step behind the frame. Its
  transform read in `EOnFrame` advances zero, one or two steps per frame and looks like
  5 to 15 cm of judder that is never drawn. Sample at `PostFrame`.
- Every transform setter moves the physical body, not only the picture. When per-frame
  placement stops, the drawn pose shifts by a step of travel unless the last placement
  allows for it.
- The third-person vehicle camera follows the root parent of the player's seat.

### People

- A character standing on a ship is linked to it and rides smoothly. The link cannot be
  given to a vehicle, and it carries only a character that stands: one put in the air
  above the deck is left behind at ship speed (1.8). A jump from the deck stays carried
  and lands within 7 cm, also in a turn.
- A character who arrives swimming is not linked for as long as script keeps putting them
  on their place. Once it stops they land and are linked within about 0.15 s.
- The game judges a landing by the character's whole speed over the world, not by the
  fall alone, and applies the damage to the legs and hips as a collision. A character who
  lands on a deck has the ship's speed: 7.7 m/s did no harm, 10.7 m/s took half a bot's
  health and 11.4 m/s killed a player on arrival.
- Native get-in refuses a vehicle that is parented to a moving ship. The get-out action
  refuses above 15 km/h of world speed, and an animated exit checks that speed again and
  ragdolls the character. A ragdoll ends only once it stops moving in the world.
- The machine that controls a character puts them down beside the door 0.03 s after they
  leave the seat and links them to the deck 0.17 s after that. In between they stand
  still in the world: a metre astern at 8 m/s.
- About one exit in twenty the engine links the character to the vehicle as they leave
  the seat. Three such drivers out of three were thrown off that link 0.16 s later, in
  the 0.1 s for which the machine that has just given the vehicle up reads its speed as
  zero. The engine links a character again only a second after throwing them off: 8 m
  astern.
- The engine's own exit call knocks a character down when their vehicle moves over the
  world at more than 27 km/h. From a parked helicopter and a parked car at 9 to 17 m/s it
  knocked a bot down each time. Shown the vehicle's speed against the deck for the call,
  it let the helicopter's bot out unhurt at 11 and at 17 m/s. At 3 to 4 m/s it linked a
  player to the vehicle instead, 19 times in 19, and three of them were thrown off it for
  a second.
- Game Master's Disembark first asks the engine whether each bot may leave by any door,
  and the answer was no every time: on a deck from a helicopter's pilot and cargo seats
  and a car's driver seat, ship at rest and under way, and in the base game alone from a
  car on level ground; the bot's AI on or off, boarded through the door or put in the
  seat. The bot stays seated, on a deck as ashore.
- A seated bot that Game Master drags onto the deck leaves unhurt and is put down 2.8 m
  astern of the cursor at 11 m/s.
- A bot told to dismount waits until its vehicle stands still in the world (read from its
  behaviour tree, not run).
- The server sends a ship to a client only once that player has a body near it, unless the
  game's spawn preload sends the surroundings of the spawn first. Without the preload a
  player takes over a body on a ship their machine does not have yet: it falls through the
  hull there, and the server's copy follows it.
- A contact hurts a character only when the other body is dynamic, its world speed times
  its mass reaches 3000 kg m/s, and the two close along the contact at more than 3 m/s.
  The game then knocks the character out at once and applies the damage 0.2 s later. On a
  moving ship every vehicle and heavy crate aboard has that momentum.
- A player's own machine finds their contacts and sends on those that meet this rule. The
  server tests them again and applies the damage.
- A client's copy of the ship has no turn rate. A character standing on it takes the
  copy's velocity without the turn, while a vehicle the deck carries has the velocity of
  its own place on the deck. In a turn the two differ by the turn rate times the distance
  from the ship's centre of mass, and a contact between them reports that as closing
  speed: 3 to 5.5 m/s for a player who only stood against a helicopter on the Adelaide's
  forward spot, which by the rule above knocked them out within seconds of the turn
  starting. Going straight the same contact reports no closing speed.
- A moving part that sweeps a standing player shoves them aside, and the contact counts
  the shove in their velocity: a Cessna's tailplane creeping past at 1 m/s against the deck
  read 3 to 4 m/s of closing speed, while a BRDM's flat side backing past read true. A
  knocked-out player reads as still in the world, and the plane's next contact counts its
  full 12 m/s over the world.
- A ragdoll is not linked to the deck. The engine starts a linked character's ragdoll with
  the hull's velocity but not its turn, 3 to 6 m/s off the deck at the Adelaide's stern in
  a turn. It unlinks an unconscious or dead character first and starts their ragdoll at
  rest in the world. It ends a ragdoll only once every bone is slow in the world, read
  between physics steps, and no sooner than 3.2 s. It judges a ragdoll's fall by a speed
  over the world.
- An unconscious character's ragdoll that ends becomes a lying pose that is neither linked
  nor simulated, and a moving hull runs it down. `RefreshRagdoll` with a time, called by
  the character's owner, keeps the ragdoll going.
- The engine ends a dead body's ragdoll 25 to 30 s after death, on a moving deck too. The
  body then stays where it is in the world.
- Script gets a ragdoll's bones only as the bodies of a contact: `PhysicsRagdoll.GetRagdoll`
  returns nothing for a character, and bones that rest on other bones report to nothing.
  A knocked-down character's bones are on the Ragdoll layer, an unlinked character's on
  the Character layer. A bone's handle used after its ragdoll has ended crashes the engine.
- A hull that a client plays back stands still in that client's physics: friction drags a
  ragdoll on it to rest in the world.
- `Teleport` moves a whole ragdoll on the server and on the machine that owns the
  character, a dead player's body included for as long as their machine still owns it.
  From that machine the place replicates, in the world. On any other client the call does
  nothing, and the server does not send a bot's ragdoll: a client simulates it alone.

### Cargo and joints

- A large destructible body such as a container falls through a ship's deck or a truck's
  bed once that vehicle carries enough momentum, because the engine stops their contacts
  (1.8).
- The engine never reports a joint breaking. A joint to a static body crashes the server.
  Rigid joint rows break on one-step spikes; spring rows ride them out (1.8).

### Shots

- The server fires a player's bullet from the place and along the line that player's
  machine sent, in the world. That machine drew the ship and everything aboard where
  the server had them a playback delay and a trip to the server earlier: 0.26 s with
  both on one computer, more with ping.
- The engine tests the bullet against characters, on foot or seated, vehicle bodies and
  the ship moved back along their own tracks over the world by the bullet's rewind.
  `GetRewindDuration` and `SetRewindDuration` both work in seconds. With both machines on
  one computer the rewind is 0.2 s plus one or two thirtieths of a second, by how long
  the shot waited on the server.
- The bodies go back by the rewind rounded to whole thirtieths of a second, nine at most,
  less 0.055 s with the server at 60 or 20 frames a second and 0.035 s at 30. A part in a
  vehicle's slot, a spare wheel for one, is not moved back at all.
- A bullet takes the ship's velocity with it, so it flies straight along the deck.
- A handler for `OnProjectileShot` registered as not delayed on the shooter's event
  handler manager runs on the server before the bullet is first tested. Setting the
  bullet's transform there changes nothing. `Launch` on its move component, called again
  after the transform is set, does. `Launch` without a parent entity lets the bullet hit
  its shooter, and the weapon's owner as its last argument crashes the server.

## What Core does and why

**Carry.** Each physics step `CBM_FlightDeckComponent` takes the deck's velocity at each
supported vehicle off its body before the engine's vehicle systems run and gives it back
before the step integrates, so tyres and skids see motion relative to the deck. Three
corrections each remove a measured creep: the subtraction leads by twice the deck's last
velocity gain, the give-back makes up linear damping, and the ship and everything aboard
share a velocity trim that spreads the ship's float rounding. Stationary decks let bodies
sleep; ship travel or rotation wakes supported bodies each step.

The carry and every per-frame deck step run from update points added to two stock world
systems in `CBM_DeckCarryHook.c`. Entity events cannot bracket the vehicle systems, and a
ship simulated elsewhere gets no step events. A world system of Core's own would have to
be listed in every mission's systems config, and a ship has to work in any world.

**Hold.** Cargo, cars and helicopters that stand still for a second are held by breakable
spring joints: 0.7 of weight for cargo and helicopters, and for a car the tyres' grip
across its wheels and 0.3 of weight along them. Helicopters also resist tipping according
to their footprint. A displaced or lifted body releases and can settle into a new hold.

- The carry alone leaves slow creep, so parked bodies need the hold.
- Joints, not parenting: a parented vehicle holds within a millimetre but cannot drive or
  lift, cannot be boarded under way, and gets the ship's camera and exit rules.
- Only physics breaks a hold. Script locks a still body and notices slip, turn, tilt or
  rise; it never releases on a force estimate. No rule names a vehicle type, and nothing
  changes brakes, wheels, tyres or deck materials.
- Cargo gets a normal contact response while it stands on the deck, so the moving ship
  cannot drop it, and rests on an unbreakable support joint with ship contact disabled.
- The hold is horizontal. In a seaway parked wheeled vehicles still bob 1 to 6 cm on
  their suspension, the same on every machine. Judge stillness on a calm sea.

**Ownership.** A vehicle stays with the player at its controls for as long as they sit
there: the game hands it to them as they sit down, and Core never takes it back. The
server holds a car its driver leaves alone like any other body, and that driver's machine
reports the use of throttle, brake or steering through the player's own controller
(`CBM_DeckOwnership.c`), which frees the hold. The server does not read the pedals.
Driving stays on the player's machine: a server-owned car does not take a player's
controls, and relaying them would put the network's delay on the steering.

**Boarding and exits.** `CBM_DeckExit.c` keeps the boarding action's checks but enters
at once when the character stands on the same deck, and judges exit speed against the
deck with an immediate exit, because the native rules read world speed.

**Playback.** `CBM_ShipPlaybackComponent` sends exact ship and deck-relative body poses
together, about 30 times a second and faster while something slides. Every client, the
captain included, draws the ship and its deck bodies at the same server moment. Without
it each body is its own network copy and parked vehicles wobble against the deck. Each
update names its reference pose, so lost packets cannot build up error. A stall holds the
newest pose and never extrapolates, and the clock recovers by a bounded rate change,
never a jump. A body joins the track when it touches the deck and blends off it over a
second when it loses support, even while it stays near the ship. **Send Seconds**,
**Exact** and **Deck Pose Tolerance** on the ship prefab tune it.

On Adelaide a Cessna hit cargo on the pilot's client and missed it on the
server. This is an accepted limit of deck playback. Keep the shared timing
without an aircraft-specific offset.

**A pilot's own vehicle.** This is the fix for the mismatch described in the summary.
Script cannot give the engine's correction a frame, so Core keeps the two copies from
being compared wherever they cannot agree.

- **On the deck.** While a deck supports a car or helicopter, and for a second after,
  the server raises that vehicle's allowances so no correction is sent. The deck track
  already places the pilot's copy. The stock allowances return afterwards.
  Keep this behaviour on Adelaide. A diagnostic run with stock corrections
  enabled on deck recorded jumps of 3.23–3.80 m at about 23 mph.
- **Leaving.** When the track lets go, the last placement gives the body the motion the
  track was drawing, adjusted for the one-step draw lag, and the client's own simulation
  carries on. After 0.15 s without deck or ground contact the vehicle counts as flying.
- **Beside the ship.** A flying pilot's client reports its pose and motion relative to
  the ship it draws, about 30 times a second. The server places its own copy at that
  pose against its own ship. The pilot keeps native controls, and observers see the same
  flight against the deck. Reports count only from the vehicle's pilot, and one that
  would move the server's copy more than 10 m is ignored.
- **Clearing the ship.** Within 5 m of the ship's bounds the server uses its present
  ship as the frame. From there to 20 m it eases to the pilot's own world pose. Half a
  second beyond 20 m the reports stop and normal correction resumes between copies that
  agree in the world again.
- **Landing.** After more than a second in the air the client reports one deck-relative
  pose at first contact. The server rebuilds that pose on its own ship, keeping the
  velocity it had simulated, and the client's copy rejoins the track over a second.

A vehicle standing on anything else, such as a pier beside a docked ship, keeps normal
correction. The path covers vehicles with `NwkCarMovementComponent` or
`NwkHeliMovementComponent`; vehicles with custom movement keep their own authority.

**People.** `CBM_DeckCharacterSupport` keeps boarding and exiting characters in the deck
frame until the engine's seat or contact state takes over. After the get-out action every
machine holds the character until the deck link has them: the others at the door, the
player's own where the engine put them down, once their feet are on the deck and for
1.5 s at most. During the client's character update, held vehicles briefly share the
ship's hierarchy so that contact with them happens in the deck's frame; without it a
parked vehicle can launch a nearby player. The vehicle the local player sits in is left
out, or the third-person camera would switch to the ship.
`CBM_DeckCharacterCollision` drops a remote player's push layer while their
collision capsule is over 0.5 m from where they are drawn. `CBM_DeckCamera` takes ship
travel out of head-bob, and `CBM_DeckImpact.c` takes it out of impact sounds.
`CBM_SpawnGameMode` turns the game's spawn preload on; the plain game mode it inherits from
turns it off. A character aboard takes no collision damage from the boat, and a vehicle or
crate on the deck hurts them only from 3000 kg m/s and over 3 m/s closing against the deck
([crew and deck behaviour](boat-runtime.md#crew-and-deck-behavior)). Aboard includes a
character on their feet over the deck without the ship's link: one just spawned or moved
there, who stands still in the world while the ship sweeps past, and one the engine has
linked to a vehicle standing there. A landing on a boat is judged by the speed at which
the character met its deck, along the deck's normal. Both rules are in
`CBM_HelmComponent.c`.

**Ragdolls.** `CBM_DeckRagdoll` links a ragdoll to the flight deck under it until it
ends or leaves the deck. The link starts as a character over the deck goes unconscious or
dies, and for any other ragdoll at its first contact there. A contact alone comes too
late for a body that starts at rest in the world: a bot killed on a raised fitting fell
for 0.35 s before it touched anything. The bones get, once, the velocity the deck has in
that machine's physics.
Where the hull is simulated, a living character's bones read their velocity against the
deck between physics steps, so the engine's own test ends the ragdoll. A player's own
machine, whose hull is played back, puts their body back on its place on the hull every
frame, dead or alive, and that place replicates. The owner keeps an unconscious character
limp until they wake. The boat does not hurt a ragdoll on its deck, and the ragdoll's
fall is judged by its hips against the deck. The server links every ragdoll aboard and a
client only its own player's.

**Removal.** When a destroyed or abandoned ship's garbage lifetime runs out, Core keeps it
while a vehicle stands on it with any part above the water, which deleting the ship would
leave in the air, and checks again after another lifetime. A ship with no vehicle aboard,
or whose vehicles are under water, is deleted.

## What does not work

Each of these was built and measured.

Holding a vehicle on the deck:

- **Parenting it to the ship.** It holds, and cannot drive or lift.
- **A rigid joint with the driving axes free.** It drives, and no longer holds under
  braking.
- **More deck or tyre friction.** No effect.
- **Matching its velocity to the deck each step.** Fine for cargo on a test plate, the
  [load experiment](deck-velocity-matching.md). It cannot see wheel load and would fight
  a driver.
- **Stronger or automatic brakes.** Excluded by decision. The native parking brake holds
  once corrections stop.

Reconciling a client's vehicle with the server:

- **A server-owned car driven by relayed controls.** It does not drive.
- **Prediction, interpolation or network simulation switched off,** on any machine. The
  car stops driving, the squeal stays, or the gauges freeze.
- **Resetting the vehicle at hand-over:** `OnTransformReset`, simulation toggles, a
  different give call. Wheel speed and stored velocity do not change.
- **Giving the copy the deck's frame before the hand-over.** The simulation starts from
  the velocity the server sent, not from the body's.
- **The server taking an idle vehicle from its seated driver.** It was needed while
  corrections ran on the deck. Every start after a pause handed the vehicle back, and
  each hand-over starts the driver's simulation at the ship's speed.
- **Moving the carry earlier or later in the step.** It misses the solver or loses deck
  support.
- **Sending velocities with the poses and switching owner prediction off.** The best
  result for a parked vehicle; it fails with a driver.
- **Leaving the owner's copy out of deck placement.** Metre-size jumps return.
- **Fixing the pose after a correction, or saving and restoring state around placement.**
  Jumps of 0.5 to 0.7 m, and worse speed spikes.
- **Other allowance settings.** Small or medium values give fewer corrections, each as
  large. Wide values through a whole flight leave the copies 6 m apart.
- **Removing the contact parenting.** No gain, and parked vehicles launch players again.
- **Extrapolating playback to the present, or stepping the client's ship on the physics
  clock.** Both jump.
- **Going back to an older revision.** October's code fails the same checks on the
  current game. No known-good revision exists.
- **Smoothing the gauges.** It hides the problem and is excluded by decision.

Landing a bullet where a client draws someone aboard:

- **A longer rewind.** At its limit it falls 0.015 s short of the delay of two machines
  on one computer and covers nothing of a player's ping.
- **Drawing the ship sooner on a client.** Drawn 0.07 s sooner, a bullet landed 0.2 m
  ahead with no ping and 0.7 m astern at 0.12 s of ping. The client then held too few
  ship poses to ride out the long server frame a joining player causes, and the ship
  stuttered at nearly every join.
- **Firing the bullet again on the server,** from the ship pose the engine tests against,
  by the shooter's machine reporting which moment of the ship it shows. Bullets at
  standing riders landed within about 0.1 m at 0, 0.12 and 0.3 s of ping. The server has
  to judge from the bullet's line whether it is meant for something aboard. A line that
  meets nothing may be a rider who has since moved or an aircraft, and one of the two
  lands off by the ship's travel the rewind does not cover. Excluded by decision.

## Open problems

The behaviour was accepted by driving and flying `CBM_HMASAdelaide_DeckPreview` as a
connected client, the six points below and the unexplained readings after them
included. The concurrent jeep and helicopter check still fails on some of both, and its
limits stay as they are: an accepted limitation is not a passing result.

- **Delay on the deck.** A driver's own car is drawn on the deck track, where the server
  had it 0.18 s earlier: the delay at which the ship itself is drawn, which Core reads
  from the engine and does not set. Driven through a weave at 7 m/s against the deck the
  car was smooth, within a centimetre a frame with the first-person camera rigid in the
  cab, and it showed the wheel's movement 0.4 s after the input. Removing the delay
  means simulating the driver's car on their own machine in the deck's frame, as flight
  beside the ship is. On a client's copy of the ship, with its stepped rotation and no
  turn rate, that has so far only been ruled out for a parked car.
- **Ragdolls.** The server and the other clients draw a player's ragdoll 0.2 to 0.35 s
  of ship travel astern of where that player sees it, 2 to 3.5 m at 10 m/s of deck
  speed, until it ends; all then agree within 4 cm. Near the stern that puts their copy
  on the deck's edge. A player who wakes from unconsciousness is put down 1.5 m from
  where they lay, and 3.9 m when their machine stalled at that moment. A dead body stays
  on the deck only while its ragdoll lasts; the ship then leaves it behind at deck
  height. A client leaves a bot's ragdoll behind from the start, and a dead player's
  once their machine has given the body up; holding those would take the server sending
  their place, which is not built. Not run: a rough sea, a client below 35 frames a
  second, and a living bot's ragdoll seen from a client.
- **Getting in.** The hand-over as a driver sits down is the only one left. For a frame
  the speedometer shows the ship's speed, the tyres slip for two or three steps and the
  vehicle solver sees a speed step.
- **Carry start and stop.** At take-off and touchdown the vehicle solver sees the ship's
  whole speed appear or vanish in one step. At touchdown the airspeed needle jumps by
  the ship's speed and the drawn helicopter by 2 to 4 cm, against a 1 cm limit.
- **A pilot's lead.** While a helicopter moves over the deck, its pilot's own picture of
  it runs ahead of the server's and every other player's by a quarter second of that
  movement: the 0.2 s at which a client draws the ship, plus the report's trip. That is
  0.65 m at 2.5 m/s on approach, 0.5 m at lift-off, 5 cm in a hover and nothing a second
  after touchdown, where the copies meet. Other players' machines stay within 10 cm of
  the server throughout. It is the driver's delay seen from the other side: there the
  player's own vehicle is drawn late, here everyone else's picture of it is.
- **Arrivals.** A swimmer moved onto the deck ends 0.6 to 1 m astern of the cursor, and
  a seated bot dragged out onto it 2.8 m astern. A character a script spawns above the
  deck falls where it is in the world and comes down astern: 4 to 6 m from a metre up at
  11 m/s, unhurt.
- **Other ways out of a seat.** Core judges exit speed against the deck only in the
  get-out and jump-out actions. A bot told to dismount waits for its vehicle to stand
  still in the world, so it stays seated on a ship under way. The engine's bare exit
  call, which knocks the character down, is left to a bot whose boarding fails once it
  is inside and to anyone who gets into a vehicle an enemy is still sitting in (read
  from the base game, not run).
- **Shots.** A bullet lands astern of where a client draws a character or vehicle aboard
  a ship under way, because that view is older than the engine's rewind reaches
  ([Shots](#shots)). At 25 mph with both machines on one computer that is 0.8 to 1 m on
  a character and 0.5 to 0.75 m on a vehicle's body. Ping adds the ship's travel in that
  time, and a slower ship gives less in proportion. A part in a vehicle's slot, which the
  rewind passes over on land too, is hit 2.3 m ahead of where it is drawn at 25 mph.
  Core leaves bullets as the engine fires them: each correction tried traded this for
  another fault. Not run: rockets and grenades, a shooter off the ship, and weapons
  mounted on a vehicle or on the ship.

Unexplained:

- The bot's helicopter as a client draws it leaving the deck: between 5 cm and 2 m off
  its line, different in every run.
- A player who pushes against a parked helicopter while the ship turns is blocked and
  unhurt, and is thrown back 0.3 to 0.5 m from it about three times a second
  (`helicopter_blocks_walk`). Not tried with the ship going straight or ashore.
- On the driver's own machine the speedometer reading leaves its trend by 1 to 2.6 km/h
  for a frame at a time all the while the car is on the deck, standing or driving: about
  500 frames in a 45 s drive. A bot's car read from a client does not. The case used to
  report only the larger flick as the driver sits down.
- A parked helicopter's airspeed needle, read on another player's machine, steps by 1.4
  to 5.5 km/h now and then in a turn (`no_speedometer_jump_seated_pilot_on_client`).
- Captain run: the two aft helicopters slip a few centimetres in the turn. Once one kept
  creeping after the captain left the helm.

Limits of the pilot path:

- The allowances restored after a deck are the stock car values, because there is no
  getter. A vehicle with its own allowances loses them.
- Tracked vehicles and vehicles with custom movement are not covered.
- Lossy links and touch-and-go contacts are unmeasured.
- The landing report may be redundant with the flight reports.

Cases that fail in some runs without a product change; compare with earlier runs first:

- A client's `ship_turning_through_flight`, `ship_turning_through_interactions` or
  `cargo_recovered_while_moving_and_turning` when one of its frames stalls (it then
  reports a minimum yaw of 0), and the server's tyre-squeal and speed-jump cases for the
  client driver.
- The bot's slow drive on the server (`drives_slowly_on_server`): its tyre slip reads
  between 0 and 0.4 from run to run.
- Car check: a one-second brake at a standstill can leave the M151 in reverse, and its
  idle creep then pulls it out of the hold after the player gets out.
- The vehicle entries of the concurrent run when a client runs below about 20 frames a
  second, as it does while another program holds the window focus. The check's teleport
  lands the player one frame of ship travel ahead of the door: the pilot arrives inside
  the helicopter, and the car's driver arrives metres from the car.
- Other game processes on the machine cause single hitches that a rerun does not repeat.

When reading a result: a real client has to drive, because bot-only runs passed while a
player's drive failed. Judge rendered frames, never physics reads and never against the
playback target that placed the body. Compare machines in the ship's frame at the same
playback moment. Muted runs still test tyre squeal.

Accepted limitations and deferred performance work are on the
[handling page](handling-outstanding-issues.md#accepted-deck-limitations).

## Fitting a deck to a ship

### Ship setup

1. Add `CBM_FlightDeckComponent` to the ship's physical root. The world's systems
   must include the normal `FuelConsumptionSystem` and `FireDamageSystem` hooks.
2. Fit solid deck sections with `CBM_DeckColliderComponent` where the model needs
   them. Preserve openings and check both physical contacts and native suspension
   queries. Author geometry on the ship, not in the test harness.
3. For multiplayer, add `CBM_ShipPlaybackComponent` to the same root alongside
   `RplComponent` and `NwkMovementComponent`. Configure playback on the prefab so
   every peer receives the same settings.
4. Create the ship's fixture worlds with base-game cargo, cars and helicopters.
   Add `CBM_DeckHierarchyBoatDriveComponent` when a scene needs automatic cruising.
   Set **Open Water Min/Max** on that component for worlds without terrain;
   saved world bounds may cover only the objects in the scene. Terrain worlds
   use their terrain bounds. The helm and physics provide the actual motion.

### Deck surface and placement

`CBM_DeckColliderComponent` builds the configured solid boxes beneath a ship's deck on every peer.
They join the ship's existing physics body and use the configured contact material.
Edit **Boxes** on the ship prefab to fit their model-space centres, sizes and
rotations; leave deck openings clear. The component is supplied by Core for
other boats to configure without rebuilding their models. Restart Play after
changing its settings.

**Deck Placement** enables snapping against those same boxes in Workbench and
Game Master. **Snap On Start** applies it before the first ship motion step,
within **Snap Distance** (0.75 m by default). The nearest surface to the intended
feet or tyres selects the level, including a small overlap below the floor.
Footprint and clearance checks reject deck edges, wells and obstructions.
Vehicles align to the surface; characters remain upright. Spawned vehicles
inherit the deck's linear and angular motion and enter carry with a short
contact-acquisition grace period. Parking hold still requires normal settling.
Characters retain the requested deck point through their first native contact
updates, for at most half a second, then resume normal locomotion.

Workbench drag placement uses the resolver and native undo transactions, including
vehicles inside nonphysical editor groups. New drops store their snapped pose
relative to the group. A ship's own children, such as a prefab's deck loadout,
snap to its deck and follow it through their relative coords; vehicles attached
to other physics bodies remain excluded. GM
geometry previews preserve the selected floor instead of treating the ship as a
seat target. Over a deck, cursor placement removes the old terrain-relative
height before snapping, so dragging a player between levels does not add their
previous altitude.
Placement packets carry the ship identity and local pose, so the authority and
the placed character's owner resolve the ship's current position at receipt.
GM's teleport-player action captures its destination relative to the ship on the
requesting client; the server validates it before forwarding it to the player.
With the cursor on a vehicle or crate that stands on the deck, the destination is
the nearest clear place on the deck under it. The debug camera's teleport takes
the same path. Explicit GM vertical movement retains native free-height placement.

Enable **Ground Queries** on sections whose model lacks a wheel/skid landing
surface. These also get a separate Terrain-layer body parented to the ship;
native suspension queries do not reliably use the boxes on its merged body.
List touching model colliders under **Ground Geometry Names** to replace their
vehicle collision layers with Static, preventing contact with the ship itself.

### Ship acceptance settings

Place one `Prefabs/Testing/CBM_DeckViewRecorder.et` entity per scenario in the test world,
named for that scenario. Derive
an own-project settings prefab from it and preserve the inherited component IDs.
Keep this entity outside the replicated ship: every peer must load the authored
settings from the world. Adelaide's `Prefabs/Testing/CBM_AdelaideDeckTest.et` in
Development is an example, not a dependency for new ships.

Configure **Deck Test** in Workbench. Select the ship prefab and author its
model-space bounds: **Search** for fixture discovery, **Aboard** for drive/hold
checks, and **Measure** for recorded pose error. Equal measurement heights give
four deck corners; different heights give eight. The selected ship must be unique.
**Bodies** names the loaded-deck fixtures; **Flown Bodies** selects helicopters
from that list to lift and land. Set the spawn points and resources for each check.
The attribute descriptions explain each option.

A world can hold several scenario entities and several ships. A scenario runs with the
ship it selects: the other ships leave the world at its start, with everything standing
on them, and players spawn on its ship. Tick **Default Scenario**
on the one Workbench Play runs. A launcher runs another by passing its entity name to
every peer as `-cbmcDeckScenario=<name>`; only that entity's components act.

Set **Check** to None for observation, or Drive, Hold, Loaded, Car, Helicopter or
Arrivals for an automatic sequence. Configure counts, timing and required players on
**Deck View Recorder**; switch **Record** off for bare drive/hold scenes. Keep
pass/fail limits in the shared checks and fit the scene to the ship.

Adelaide's instrumented worlds live in Development. The [world manifest](../../tools/world-addons/CatalinaBoatMixerPublicTrials.json) maps their names to
`["ADE1A1DE00000002"]`, loading Adelaide through the normal world launcher.
Its production `.gproj` remains independent of Development. Opening
an instrumented world in an already-running Workbench requires loading the same
optional add-on first.

The shared runner's `-Boat` selects the [Adelaide boat config](../tools/boats/HMAS_Adelaide.json).
Its `deck_scenarios` section maps the following keys to an authored world and the
name of its scenario entity:

| Runner selection | Scenario key | Deck Test selection |
| --- | --- | --- |
| `deck-drive` | `deck-drive` | Drive |
| `deck-lock` | `deck-lock` | Hold |
| `deck-world` | `deck-world` | Loaded |
| `deck-mp` | `deck-mp-car` | Car |
| `deck-mp`, two clients | `deck-mp-car-peers` | Car, with Required Players 2 |
| `deck-helicopters` | `deck-helicopters` | Helicopters, naming five concurrent scenarios |
| `deck-arrivals` | `deck-arrivals` | Arrivals |
| Measured Play | `deck_hierarchy` | None |

The runner selects a world and scenario and manages processes. The acceptance
checks read their configuration from the selected scenario entity on every peer.
Run local Drive/Hold/Loaded sequences with Play; multiplayer and
recorded visual checks need the server/client runner. See [check criteria](checks.md#demo-deck-cargo-and-helicopters)
for the required behaviors.

For multiplayer acceptance, fly a client-owned aircraft past the stern, sides
and over the deck before touching down. Repeat without the Development add-on.
Neither proximity nor deck playback may stop its physics or take control from
the pilot. Then land, brake, ride the moving deck and take off again; verify
the connected observer sees both supported motion and release into flight.

### On-demand MotorPool points

Parent ordinary `MP_MotorPoolPad.et` or `MP_WaterPad.et` points beneath the
boat, inside a named root with `VDEP_SpawnArenaConfigurationComponent`.
Enable the game mode's `MP_PadVehicleSpawnComponent` and select that root and
arena key. Each point has one vehicle prefab, clearance slot, unique pad key
and local `+Z` facing, all editable in Workbench.

- **Ground pad:** airplanes, helicopters and ground/amphibious vehicles resting
  on a solid deck. Choose a slot that contains the wings or rotors. Use ordinary
  ground startup; the parked-airplane restraint anchors to the world and is
  rejected on ships.
- **Water pad:** boats and amphibious vehicles in a wet dock or outside the
  hull. The point follows the boat, while spawn height follows the water.
  Set minimum depth for the hull; wet-dock walls and floor still block it.

Call MotorPool's `TryRequestPadVehicle` with the point's key whenever a vehicle
is needed. Ordinary pads wait for a request. Requests check the ship's
current pose, deck support and clearance, then inherit its motion. Departure
and inactivity use the moving frame. A blocked point waits; a deleted or
destroyed carrier cannot serve requests. Normal MotorPool ownership and cleanup
still apply.

For automatic restocking, use `MP_RespawningVehiclePad_Ground.et` or
`MP_RespawningVehiclePad_Water.et`. Set one **Vehicle Prefab** and leave the
component's **Vehicle Prefabs** list empty. **Empty Seconds** counts continuous
slot vacancy; **Wreck Seconds** delays removal of blocking wrecks without living
occupants. Both default to 30 and are editable on **MP_RespawningVehicleComponent**.
Wreck removal is followed by the empty-slot delay. The first vehicle appears
when the scene starts and the slot is clear.

Adelaide's shared deck scene, including Demo Deck, contains `CBM_MotorPool` with
fixed respawning `adelaide-deck` and `adelaide-wet-dock` examples. See MotorPool's
[pad API and authoring](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/pad-spawning/README.md).
