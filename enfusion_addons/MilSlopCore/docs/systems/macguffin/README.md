# MacGuffin

A carried objective for capture-style rules. Players equip it from the ground
and drop it from the inventory screen like any worn item. Argent's Timed Team
Deathmatch uses it.

## Authoring

- `MS_MacGuffinConfigurator.et` spawns one MacGuffin where it stands and holds
  the item, its particle effects, the win rule, the defending faction and
  whether defenders may pick it up. By default the item smokes both on the
  ground and while carried. Clear **Ground Smoke Effect** to disable the
  ground smoke.
- `MS_MacGuffinCaptureZone.et` is a box in its own local space. Parented to a
  vehicle or ship it rides along; on its own it is a fixed position. Every zone
  in the world applies to every MacGuffin.
- `AL_MacGuffinModifier.et` is the configurator for a two-team matchup. Place
  it beneath the defending team where the MacGuffin should spawn. It spawns
  when the round goes live and leaves with the round, and the other team wins
  the round when it is captured or destroyed.
- Health belongs to the item prefab. `MS_MacGuffin.et` carries a stock
  destruction component whose hit zone ignores kinetic damage, so bullets do
  nothing. A direct PG-7VM takes about 1000 of its 1500 health, so the second
  destroys it. Another item can bring its own.
- The item prefab's **Light Effect** casts light from inside the shell while
  the item is on the ground or carried. Tune its colour, radius and **Max LV**
  in the Particle Editor. The emitter uses Enfusion's **Relative LV** setting.
  The ground effect is one bright particle inside the shell.

Settings live on the configurator rather than the item because a client builds
a spawned item from its prefab. The configurator hands them to the item as
replicated state, so two MacGuffins can differ.

## Carrying

- The MacGuffin has a worn slot of its own, `MS_LoadoutMacGuffinArea`. Core's
  `Character_Base.et` override gives every character that slot, so carrying it
  never displaces a backpack or clothing.
- It has no mesh while carried. Hiding it the way the stock identity item is
  hidden did not last: the engine shows it again when its carrier boards a
  vehicle. The slot's position on the body, authored in that override, is
  where the carried effect plays.
- Pickup is the stock Equip action. Removal is the stock inventory drop, which
  places the item in front of the carrier at the same spot on every peer.
- The stock inventory screen lists a worn item only when the base inventory
  config has a row for its area. Rather than override that config, the item's
  common type is `HAND_SLOT_ITEM`, which puts it in the stock carried-item row.
- Its authored size is larger than any storage, so it can only be in its slot
  or on the ground, never inside a backpack that is then dropped.
- A body keeps what it wears, so the server drops the MacGuffin when its
  carrier dies.
- The engine freezes a dropped item where it places it. The server wakes the
  MacGuffin a frame later, so it falls to the ground, and its buoyancy floats
  it to the surface when it is dropped in water. A fresh one settles the same
  way where its configurator stands.
- A defender who may not pick it up is refused by the character storage itself,
  which covers the Equip action and the inventory screen.

## Winning

The server settles a MacGuffin once, as captured or destroyed.

- Captured: a carrier who is not a defender is inside a capture zone.
- Destroyed: the item's health ran out. Under the capture-only rule it takes no
  damage. A carried MacGuffin cannot be hit; killing the carrier drops it.

A plain configurator spawns its MacGuffin at world start and only logs the
outcome. The matchup modifier turns the outcome into the round's result; a
time-out with the MacGuffin intact is still decided by the matchup's rules.

## Testing

`MS_MacGuffinTest` in Mil Slop Test Content has a configurator beside the
spawn point, a zone on the ground and a zone on a jeep.
