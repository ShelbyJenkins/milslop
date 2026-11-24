# Veil modifiers

Veil modifiers are prefabs dragged directly beneath a zone polygon. They
change the veil the zone publishes without touching the polygon itself: a
line modifier cuts it. With nothing dragged in a zone behaves exactly as
before.

## The decisions

1. **An arena is its Rainbow Veil geometry.** The zone polygon entity
   (`RV_ZonePolygonEntity`, or `MS_ArenaEntityClosed` in Aggressive Loitering)
   is the one authored geometry of a venue. There is no arena without a veil,
   and no veil without an arena. Reusing one geographic location with two
   different veil shapes means authoring two arenas.
2. **Matchups never carry geometry.** Everything on this page hangs beneath
   the zone polygon entity. Rulesets, teams, time and weather stay on the
   matchup and read the zone through the play zone component exactly as today.
3. **The closed polygon is the rules boundary.** It is the bound every veil
   must stay inside; the compiler rejects a line that leaves it. The play zone
   component exposes it separately from the veil (`GetRulesBoundaryShape`,
   `AcquireRulesBoundaryQuery`) for consumers that need the static extent, such
   as spawn placement. Everything that reacts to the veil, which is every
   present consumer, keeps reading the published shape and therefore follows a
   line cut.
4. **Division of labour is unchanged.** RainbowVeil owns the entities, the
   compiler rules and the compiled descriptor. Aggressive Loitering and
   VoroDeploy consume the play zone component and never learn the modifier
   types. Each addon still runs stand-alone.
5. **Closed zones do not move.** A closed polygon's veil is static. The only
   wall that moves is a straight one: a straight-wall zone, or the wall a
   Movement Path sends through a path zone. See
   [Straight walls](STRAIGHT_WALL.md).

## Authoring shape

```text
Arena layer
|-- Zone polygon            RV_ZonePolygonEntity (the arena), closed, rules boundary, default veil
    |-- Zone settings       RV_ZoneSettingsEntity, as today
    |-- Line veil           RV_LineVeilEntity, optional shape modifier
    |-- (matchups, teams, markers: owned by the consuming addon, no geometry)
```

The prefab is `Prefabs/Authoring/RV_LineVeil.et`. It carries
`RV_VeilModifierLinkComponent`, enabled by default. Ownership is hierarchy
alone, resolved by the nearest ancestor zone. Dropping the prefab in is what
turns it on; untick the link to park it without deleting it.

At most one line veil per zone.

## Shape modifier: straight line

`RV_LineVeil.et` below is a clipped closed-polygon modifier; a world-spanning
wall is `RV_StraightWall.et` ([Straight walls](STRAIGHT_WALL.md)).

- `RV_LineVeilEntity` is an *open* two-point polyline plus an **Inside Side**
  attribute: left or right of the line, looking from its first point toward
  its second on the map.
- The compiled veil is the rounded zone polygon clipped by that half-plane.
  The result is an ordinary polygon: finite, with a centre, bounding radius
  and straight boundary segments, so walls, markers, smoke and collision need
  no new code paths. The cut edge and the polygon edges on the kept side all
  carry the curtain.
- The static shadow caster tiles the band between the cut veil and its outer
  wall like any other closed loop, with no new code path.
- The line must cross the polygon, and the cut must leave one piece. A line
  that would split a concave polygon into two is rejected.
- The closed polygon is untouched and is still the rules boundary.

## Compiler rules

`RV_AuthoringContractCompiler` has the node kinds `LINE_VEIL` and
`MOVEMENT_PATH`, checked after zones:

- Nearest ancestor of an enabled modifier must be a requested zone, otherwise
  `orphan_veil_modifier:<label>`; beneath an unrequested typed zone it fails
  as `veil_modifier_parent_zone_not_enabled`.
- More than one enabled line veil under one zone fails as
  `duplicate_shape_modifier:<zoneId>`; more than one enabled Movement Path as
  `duplicate_motion_modifier:<zoneId>`.
- Wrong entity types and duplicate link components fail as
  `veil_modifier_owner_wrong_type` and `duplicate_veil_modifier_link_owner`.
- Disabled modifiers, and every modifier beneath a disabled zone, are ignored.
- Geometry is compiled per zone once ownership is settled and fails as
  `invalid_veil_modifier_geometry:<zoneId>:<reason>`. Reasons include
  `line_does_not_cross_polygon` and `line_cut_invalid`.

`RV_CompiledZoneAuthoring` carries the result as `m_Veil`, an
`RV_CompiledVeilDescriptor`: shape kind, the polygon control points and
roundness, the line, and a straight wall's movement. `RV_ZoneQuery` and
`RV_BoundaryQuery` are untouched.

## What consumers see

The play zone component still publishes one shape. Selecting a zone builds
the veil from its descriptor: the polygon, or the polygon cut by the line.
`GetRulesBoundaryShape` returns the frozen uncut polygon of the active zone;
for a zone without a line it is the same geometry as the published shape at
selection. Consumers that must never follow the veil should switch to it; none
does yet, because every present consumer is a veil consumer.

Constraints that keep the API open remain in force: consumers ask the play
zone component for a shape and never reach for the polygon entity or its
points; nothing assumes the published shape shares the authored polygon's
vertex count, winding or segment list; geometry is passed as `RV_ZoneShape`,
never as point lists; and consuming addons bind to zone IDs and the play zone
component only.

## Validation

- `RV_AuthoringCompilerTestSuite`: line and movement-path ownership through a
  group, reparenting, orphan, duplicate shape, duplicate motion, disabled
  modifier and disabled zone subtree, wrong owner type, unrequested ancestor,
  invalid geometry.
- `RV_VeilModifierTestSuite`: the line cut and its rejections.
- `RV_GeometryValidation` world: `registry_b` carries a line veil and the
  registry check proves the published veil is cut while the rules boundary
  is not.
