# Physics puffs

`TW_ChromaticSmokeEmitterComponent` can emit independent, client-local moving
puffs that carry effects from the selected palette. Enable **Physics Puffs** on
the component or call `SetPhysicsPuffs(true)` before initialization. A puff
plays every emitter in its selected swatch; changing color affects later births,
while existing puffs retain their color. Stopping emission lets them fade;
deleting the source removes them and their effects.

## Authoring

Puffs use the component's flight settings, including launch rate, speed, cone,
spawn box, gravity, air resistance, lifetime, collision radius and bounce.
The component's **Maximum Physics Puffs** limits simultaneous emitting puffs per
member and color; fading puffs do not count. The optional colored point light
uses the component's radius and brightness and fades with attached particles.
Named swatch emitters can be excluded; an empty exclusion list plays all.

Each palette swatch must contain the same emitters in the same order as its
master. Regenerate the palette after changing the master or a baked particle
property, including local space. A mismatch fails emission with
`reason=swatch_emitters_differ_from_master`.

Particle Editor settings control the particles within a puff. An emitter compiled
with `LocalTransform 1` keeps particles attached to the carrier; with
`LocalTransform 0` it leaves a world-space trail. Emitters repeat until the
puff's flight lifetime ends, then stop birthing and fade. World-space emitters
add the puff's current speed to their authored velocity. Trail particles are
not swept against scenery, so tune their air resistance to limit travel past a
surface.

The carrier sweeps against terrain, static and foliage geometry. It has no
rigid body and does not collide with characters or vehicles. Contact redirects
motion along the surface, with the component's bounce setting controlling the
share reflected away. Its motion does not reproduce native wind, inherited
parent velocity, spring, friction or restitution. Prefab particles remain under
the native simulation and its collision distance limit; using a moving carrier
is a separate implementation.

Rainbow Veil uses this mode for RGB Plasma; its **Puff Motion** and **Puff
Light** controls configure the carrier. See [Curtain plasma and smoke](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/RainbowVeil/docs/CURTAIN_SMOKE.md).
