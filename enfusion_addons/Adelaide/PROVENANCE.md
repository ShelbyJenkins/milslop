# HMAS Adelaide asset credits

Shared asset sources are recorded in the [Catalina Boat Mixer asset credits](../CatalinaBoatMixer/PROVENANCE.md).

## HMAS Adelaide by Worst Case Scenario

The add-on depends on [HMAS Adelaide](https://reforger.armaplatform.com/workshop/5A78300A9F2D7A65)
by Worst Case Scenario, Workshop ID `5A78300A9F2D7A65`. The source assets described
here are from version 1.0.5, licensed under the
[Arma Public License Share Alike (APL-SA)](https://www.bohemia.net/en/licenses/arma-public-license-share-alike).

The add-on references the mod's hull, doors, fences, fittings, elevators, flood
lights and davit boats by GUID. The following files contain copied or adapted material:

- `Assets/Vehicles/Naval/Adelaide/data/adelaide_fittings_Material.emat`
  is copied unchanged at its original path and GUID. It registers a fittings
  material omitted from the Workshop resource database.
- `CBM_HMASAdelaide_Collision.xob` and its `.fbx` source adapt the `UTM_canberraHull`
  and `UTM_glass` collision meshes from `Assets/Vehicles/Naval/Adelaide/AdelaideHull.xob`,
  source SHA-256 `f91861d1d644504a983ea1217a34b20e955b723221bef5c1ec621d22cb7e5120`.
  CBM trims the colliders 0.2292 degrees bow-down, retaining about 0.6113 degrees
  of the source hull's bow-up slope to immerse the stern launch dock. It renames
  the hull, merges its coplanar faces, replaces its compact detached fittings with
  their convex hulls, adds keel colliders and adds bounds triangles. Visual
  meshes are excluded; the prefab applies the same trim to the Workshop hull
  and slotted parts.
- `CBM_HMASAdelaide_WaterErase.xob` and its `.fbx` source follow the visible hull
  in the same `AdelaideHull.xob`: an inward-facing shell 1 m inside its skin from
  the wet-dock ramp to the bow, closed by slabs across its aft end and top.
- `CBM_AdelaideFences.xob` and `CBM_AdelaideFence_Port*.xob` /
  `CBM_AdelaideFence_Starboard*.xob` derive from
  `Assets/Vehicles/Naval/Adelaide/AdelaideFences.xob`, source SHA-256
  `ef7f877ee93d2d4104785759f258bd4512b715a71bcbc60d9a5859b9b68ac739`.
  The parent retains the original netting, collision and volume data. Ten
  centred rail sections simplify the geometry using the stored shading,
  UV and colour attributes. Distant LODs also weld coincident vertices. Compatible
  parts are batched within each section.
- `CBM_HMASAdelaide_NettingCollision.xob` and its `.fbx` source adapt `UTM_cornerNet01`
  from the same `AdelaideFences.xob`. They retain the source positions, triangles
  and metal material, assign the `BuildingFireView` layer and add bounds triangles.
- `UI/Textures/EditorPreviews/Vehicles/Boats/HMAS_Adelaide/CBM_HMASAdelaide.tga` and
  its `.edds` adapt the Game Master image
  `UI/Textures/EditorPreviews/Auto/Props/Naval/Screenshot 2022-09-29 172924.edds`.
  It is upscaled to 800x600, with a Cessna and an Mi-8 added to the deck.

The doors, fence and both fittings parts inherit the Workshop part prefabs through
`Prefabs/Vehicles/Boats/HMAS_Adelaide/Parts/CBM_HMASAdelaide_Doors.et`,
`_Fence.et`, `_Fittings1.et` and `_Fittings2.et`. Their rigid bodies let the slots
merge collision into the moving ship. The Fence wrapper owns the independent
visual sections.

The files listed above stay under APL-SA. Adelaide's original work uses the
[Community Code License](license.txt). The horn keeps its separate recording licence.

## References and other Adelaide implementations

The following mods supplied configuration or placement references. Their
assets and scripts are excluded; they are not runtime dependencies:

- [HMAS Adelaide but swimming](https://reforger.armaplatform.com/workshop/68D352370DB6BF33)
  by kuka, version 0.0.9, under [APL](https://www.bohemia.net/community/licenses/arma-public-license):
  driveable ship configuration and assisted handling reference.
- [HMAS Adelaide Vietnam](https://reforger.armaplatform.com/workshop/650F47247AB56FD1),
  version 1.0.6: aft stair placement.
- [HMAS Adelaide MUREVLE](https://reforger.armaplatform.com/workshop/69752BCA6130833B),
  version 1.7.2: fixed forward elevator and stair arrangement.

Elevator meshes come from the Worst Case Scenario dependency. Buoyancy,
propulsion and damage tuning are authored for CBM.

## HMAS Adelaide horn, a recording by Jeff Rice

`CBM_HMASAdelaide_Horn.wav` is [Ferry boat horn](https://acousticatlas.org/item/2476)
by Jeff Rice, recorded for the Western Soundscape Archive. The project's review
recorded the Acoustic Atlas licence as [CC BY-NC-ND 3.0 US](https://creativecommons.org/licenses/by-nc-nd/3.0/us/).
The owner-supplied `aa0002476.wav` is trimmed and not otherwise edited.
The review closed with the following attribution in the [Workshop description](README.md).

**Ferry boat horn © 2011 Jeff Rice and the Western Soundscape Archive at the
University of Utah J. Willard Marriott Library, http://westernsoundscape.org,
licensed under CC BY-NC-ND 3.0 US.**
