# Propeller spin

Propeller presentation follows signed propulsion demand, not engine RPM or phantom-wheel
speed: the part turns at the speed that gives the boat's push, the square root of its push
share. Ahead rotation is clockwise seen from astern; astern reverses it. The visual timing
is deliberately slow enough to read.

## The propeller bone and part

Keep the propeller in a separate part prefab with `CBM_PropellerComponent`. Put its pivot
on the hub and local X along the shaft, pointing ahead. Attach it through a boat slot on
a skeleton bone with the same frame. For a steering outboard, make that bone a child of
the motor bone so steering carries the spinning propeller.

Do not extend root collision-model bounds to include the propeller: native buoyancy uses
those bounds. Boats without a rendered part still use shared propulsion reversal timing.

## The spin

Set **Propeller** spin-up, spin-down and full-spin judder on `CBM_HelmComponent`. Set blade
count and visible distance on the part. Inspect the boat's resolved timing overrides.

Below full spin, the displayed turn stays below half a blade spacing per frame to avoid
reading as backward rotation. At full spin it shows random angular offsets around its
settled angle. This approximates fast rotation without motion blur; it is not shaft RPM.
At rest, at full spin without judder, and beyond visible distance, the part is not moved.

An opposite propulsion order waits for spin-down to zero before thrust reverses. Simulation
keeps this timing independently of rendering, including on dedicated servers. Dry motors
retain the presentation rule even though they supply no water thrust.

## Who spins it

Rendering peers animate their own angles from replicated push share, including remote
proxies. Dedicated servers do not animate the part. The simulation owner supplies push
share through the server; player, AI and scripted input use the same path. Angles need
not match frame-for-frame between peers.

Check ahead, astern, closed throttle, reversal, remote observation and helm transfer in a
hosted session. Confirm steering carries the part, rotation stays about its shaft, and
the mesh settles at rest. See [engine checks](checks.md).
