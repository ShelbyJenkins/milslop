# Veil modifiers

The arena owns the geometry. A line modifier clips the published veil of a
closed polygon. Spawn placement can query the original boundary through
`GetRulesBoundaryShape` or `AcquireRulesBoundaryQuery`. A Movement Path
moves a straight wall. See [straight-wall authoring](STRAIGHT_WALL.md).

## Authoring shape

```text
Arena layer
|-- Zone polygon            RV_ZonePolygonEntity (the arena), closed, rules boundary, default veil
    |-- Zone settings       RV_ZoneSettingsEntity
    |-- Line veil           RV_LineVeilEntity, optional shape modifier
    |-- (matchups, teams, markers: owned by the consuming addon, no geometry)
```

`Prefabs/Authoring/RV_LineVeil.et` binds to its nearest ancestor zone.
Untick its `RV_VeilModifierLinkComponent` to disable it.

## Shape modifier: straight line

Draw an open, two-point line across the polygon. **Inside Side** selects the
half-plane to keep, looking from the first point toward the second. The cut
must leave one connected polygon after corner rounding. The curtain follows
its perimeter, including the cut edge. Shadows fill the band to the outer wall.

## Compiler rules

- An enabled Movement Path belongs beneath a straight wall. To run it from a
  [path zone](STRAIGHT_WALL.md#moving-wall-in-a-path-zone), set **Path Zone Id**
  to that zone's ID in the same world.
- More than one enabled line veil under one zone fails as
  `duplicate_shape_modifier:<zoneId>`; more than one enabled Movement Path as
  `duplicate_motion_modifier:<zoneId>`.
- Wrong entity types and duplicate link components fail as
  `veil_modifier_owner_wrong_type` and `duplicate_veil_modifier_link_owner`.
- Disabled modifiers, and every modifier beneath a disabled zone, are ignored.
- Geometry is compiled per zone once ownership is settled and fails as
  `invalid_veil_modifier_geometry:<zoneId>:<reason>`. Reasons include
  `line_does_not_cross_polygon` and `line_cut_invalid`.

## What consumers see

Select the zone by ID and query its published `RV_ZoneShape` through the
play zone component. A line cut can change the vertex count, winding and
boundary segments.

## Validation

- `RV_AuthoringCompilerTestSuite`: line and movement-path ownership through a
  group, reparenting, orphan, duplicate shape, duplicate motion, disabled
  modifier and disabled zone subtree, wrong owner type, unrequested ancestor,
  invalid geometry.
- `RV_VeilModifierTestSuite`: the line cut and its rejections.
- `RV_GeometryValidation` world: `registry_b` carries a line veil and the
  registry check proves the published veil is cut while the rules boundary
  is not.
