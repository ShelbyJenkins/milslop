# Vanilla

Vanilla covers Transformer and Montignac, a nod to where everyone ends up
fighting in vanilla Reforger.

Vanilla is the arena entity in `Vanilla.layer`. It owns the canonical stable
ID `vanilla`, the display metadata, the
editable border, and its RainbowVeil `Settings` child.

The bot convene child belongs to the arena through ancestry. Bot waypoints are
scattered around its authored position and projected back into the selected
playable interior when necessary.

The matchups use authored US, USSR, and FIA spawn zones, with overflow falling
back to random placement in the arena. The enabled matchup `vanilla-ttdm`
rotates at order `0`.

`vanilla-fort-koth` adds a hill-scoring modifier to the same TTDM rules, teams,
spawn zones, 15-minute timer, and warm-up area `1`. It is enabled at rotation
order `1`. In Workbench,
expand `Vanilla > Vanilla_Fort_KOTH > Fort_Hill_Zone` to position and reshape
the rough central square around the fort. Its defaults award 1 extra point per
living member per second, count humans and bots, and pause zone scoring while
multiple teams occupy it. The component's scoring mode, rate, participant,
and contest controls remain editable. Damage and elimination scoring continue
normally; the hill points update the same team totals and HUD.

RainbowVeil derives presentation from the selected logical border and its
configured outer bounds.

See [validation](VALIDATION.md).
