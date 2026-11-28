# Deck velocity matching

This Trials experiment limits a body's horizontal velocity correction by its
measured load on a moving carrier. The active fixture is a cargo container in
Adelaide's Demo Deck world. It requires no secure/release action. Production
boats do not install the controller. Residual creep, wheel-supported load
measurement, driving, automatic cargo discovery and ownership transfer are
outside its supported scope; production deck carry uses a separate system.

See [checks](checks.md#demo-deck-cargo-and-helicopters) for cargo, fleet,
force-recording and calibration procedures.

## What the surface does

A separate rigid collider is fixed to the ship by a native joint. Cargo rests
on it through body collision and remains unparented and unjointed. The surface
excludes native wheel and landing-gear casts: those forces already appear in
the native applied-force reading and cannot be measured by this residual.
This also prevents native tyre propulsion on the measurement surface.

The runner's `spring-scale` family provides both rigid and spring fixtures.
Rigid load estimation does not use spring displacement.

## Measuring deck support

For a completed physics step:

```text
raw load = dot(mass * acceleration - total applied force, deck normal)
normal weight = -mass * dot(gravity, deck normal)
```

The applied-force reading includes gravity and excludes the body contact being
measured. Retain signed loads and impact loads above resting weight.
`NativeGroundContact` invalidates the residual for wheel/gear support.

Area membership only discovers candidates. Eligible support needs a contact
identifying the bound surface, occupant and upward deck normal. Retained
contacts expire on separation. The residual combines simultaneous body
contacts and cannot apportion load between two decks or another object.

## Discovering occupants

Core's shared registry tracks vehicles; a bounded area query supplements
unregistered vehicles. Only occupants are sampled. Vehicle parts resolve to
their vehicle body, while characters and the carrier are excluded. Exit and
deletion invalidate readings. A complete crossing between discovery passes
can be missed.

Ordinary cargo must be explicitly registered. Automatic prop rediscovery is
outside the experiment.

## Applying the velocity correction

The controller uses the preceding completed-step load and rechecks ownership,
membership, freshness and support before writing velocity. The ship's point
velocity at the body's centre of mass includes carrier rotation.

```text
slip = relative velocity projected onto the deck
allowance = coefficient * max(0, usable load) * physics dt / mass
correction = -normalized(slip) * min(length(slip), allowance)
```

Perpendicular velocity is preserved, slip cannot reverse, and unsupported
bodies receive no correction. The controller does not control angular motion,
supply static holding at zero slip, or model a driver's intended movement.

## Sampling and correction timing

Correction runs before native physics; load sampling runs after it. The
`entity` and `world` hook options compare the surface callback with the global
physics invoker.

Cargo acceleration uses the native-step velocity difference captured after
the scripted correction. Native vehicle acceleration includes scripted writes
with a delay, so the trial compensates their known normal contribution in the
next controller input. Check this timing when using another native simulation.
Raw readings remain available in diagnostics.

Use the timing CSV to separate translation, rotation and surface motion.
A pre-step correction can eliminate slip while native integration/contact
restores relative movement; increasing the allowance alone may not remove creep.

## Optional holding investigation

`-DeckVelocityMatchTarget surface` compares the contact surface's point velocity
with the ship target. `-DeckHolding` adds a tangential force estimate within the
same load budget:

```text
|holding force| + mass * |velocity correction| / dt <= coefficient * usable load
```

The observer includes contact responses and is not an independent force sensor.
It clears history when support or sample continuity ends. Holding changes later
measurements and remains opt-in.
