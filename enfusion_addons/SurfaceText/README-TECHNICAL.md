# Surface Text authoring and validation

Place `Prefabs/ST_SurfaceText.et` and edit its **Surface Text** component:

- **Surface Mode** selects **Flat** (the default) or **Projected Paint**.
  Projected Paint follows the receiving geometry, including raised boards and
  curved surfaces. Clients paint props that load after the label automatically.
  **Parent Mesh Only** paints the nearest ancestor mesh once and skips nearby
  surface scans. Use it for signs attached to moving parts.
  On some props the lettering disappears at a shorter viewing distance than the prop.
- **Projection Depth** is the total depth centered on the label plane, in metres
  before entity scale. Start with **0.5** and keep it just deep enough to cover
  the intended surface, without reaching nearby rails or surfaces behind it.
- **Text** accepts up to 2,048 visible characters across multiple lines;
  `\n` also inserts a line break.
- **Detail** defaults to **Standard** (128-pixel cells). **High** uses
  512-pixel cells for basic Latin/Cyrillic, digits, arrows and block symbols;
  other supported Unicode characters retain Standard detail within the label.
- **Color** uses Workbench's color picker, including opacity.
- **Hex Color** overrides the picker with sRGB `#RRGGBB` or `#RRGGBBAA`.
  Clear it to use the picker again.
- **Emission Strength** blends from non-emissive paint at **0** (the default)
  to the original glow at **1**, using the text color.
- **Gloss** (Projected Paint only) runs from matte paint at **0** (the default)
  to mirror smooth at **1**, so headlights and other lights shine off it.
  Enfusion has no retroreflective material, so the shine is an ordinary
  highlight rather than a sign's bright return.
- **Paint Grain** adds uneven ink coverage; **Overspray** adds fine paint dust
  fading away from each letter. Both run from **0** (off) to **1**. High keeps
  spray fine, with a fixed feather width, for letters taller than about 30 cm.
- **Width** and **Height** set the text area in metres. Text fits without
  stretching, with each line centered; the entity transform controls placement,
  rotation and scale.
- **Repeat** cycles each line's characters across Width at the size Height
  sets, so a pattern such as a checker strip runs to any length.

Text faces local **-Z**; projection travels into local **+Z**. In Projected
Paint mode, place the label at the receiving surface. Flat mode needs a small
offset to avoid overlapping the underlying surface. Neither mode has collision.
For a vehicle, author the label inside the vehicle prefab, through a slot
or as a child with **Hierarchy > Auto Transform**
enabled. A world-only child is not included when the vehicle replicates.
`Prefabs/ST_DemoVehicle.et` shows the prefab-child setup.
An `ST_SurfaceTextSlotInfo` slot sets Text and Scale per vehicle. Its prefab
holds the label as a child, because the slot resets its own entity's transform
after attaching it.

`Prefabs/ST_FinishLine.et` is an eight-metre projected checker stripe made from
alternating Unicode half-blocks. Place it at the road surface and resize with
Width/Height. Its white squares alternate with unpainted surface; the existing
color and paint controls still apply. It defaults to Standard detail.

The shared atlas contains DejaVu Sans Mono Bold glyphs; its licence is in
`Assets/LICENSE_DEJAVU.txt`. Unsupported characters display `?`. Labels
use shared textures and lit decal materials with
optional emission. Flat mode uses one mesh; Projected Paint creates native
decals on receiving geometry. Both preserve grain and overspray without child
entities. Their variations stay fixed when the label moves or reloads.
Dedicated servers create no rendering resources. Authored labels
need no additional replication component.

High textures load in shared pages only when selected. Each PC page mask uses
8 MiB before engine overhead, up to 24 MiB with all three masks. Repeated labels
reuse those textures. Flat labels using multiple pages need more submeshes.
Standard Projected Paint creates up to three decals per character per receiving
object with both effects enabled. Large High letters replace the baked overspray
pass with a shared fine spray texture along their outlines. Its feather extends about
1 cm outside the ink regardless of letter size. Small labels keep the cheaper
baked masks. Grain inside the letters still scales with the lettering.

Projected fine spray uses native decals along the outline to follow the visible
geometry. This costs more decals than baked spray, with a limit of 1,024 spray
decals per label. Flat fine spray uses a mesh capped at 8,192 segments. Labels
exceeding either budget fall back to baked overspray. Hiding a label or its
layer in Workbench clears its preview. Showing it rebuilds the current text.

## Demo

The demo world contains white repair text, yellow road text, a blue label
attached to an M151, and projected text and a finish stripe across a wooden
bridge's raised boards. In a standalone checkout, add `SurfaceText.gproj` in
Workbench and open `Worlds/ST_SurfaceTextDemo/ST_SurfaceTextDemo.ent` in the
World Editor.
In Mil Slop, open it with `Open-World-ST_SurfaceTextDemo.cmd`, or use
`Run-SurfaceTextDemo.cmd` for a host and connected observer.

Use the demo to check live edits, multiline text, picker and hex colors, and
opacity. The bridge shows projection across board edges, grain, and overspray.
The M151 shows how labels follow a vehicle.

## Workshop listing

| Workbench field | Value |
| --- | --- |
| Project name | Surface Text |
| Summary | Paint custom signs, graffiti, race markings, and vehicle labels in Workbench with flat or projected text. |
| Description | [Workshop description](README.md) |
| Preview Image | [surface-text-bridge.jpg](docs/art/workshop/surface-text-bridge.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Category | Miscellaneous |
| Tags | `text decals signage graffiti racing` |
| Visibility | Unlisted |
| Version | `1.0.0` |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with flat and projected lettering, adjustable paint effects, vehicle-mounted labels, and a reusable finish stripe. |

## Release build

Generate the source TIFFs with `tools/Generate-Font.py` on a fresh checkout.
The PC build reads the generated TIFFs when packaging the texture atlases.
Build `SurfaceText.gproj` for PC in an empty output directory. Confirm the
output contains the label prefabs, materials and all glyph atlases. Verify the
font license notice in the packed `Assets/ST_Font.conf`.

Other add-ons use project dependency `BA4A831D755A49F3`. Surface Text depends
only on the base game.

## Font assets

`tools/Generate-Font.py` regenerates both detail levels, High materials and the
glyph index using NumPy, Pillow, fontTools and Matplotlib's bundled font.
Reimport the generated `ST_Font*_A.tif` and `ST_SprayEdge_A.tif` files in Workbench;
the compiled `.edds` files and their `.meta` files are shipped. Keep mip
generation and texture tiling disabled for the atlases. The small shared spray
texture uses mipmaps.
