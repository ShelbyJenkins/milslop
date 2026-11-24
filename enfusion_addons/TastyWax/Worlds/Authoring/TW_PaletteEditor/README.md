# TastyWax palette editor

`TW_PaletteEditor.ent` is the graphical authoring surface for the canonical
static-smoke palette. It is not a validation fixture and contains no TastyWax
test suites or particle emitters.

Open it with `Open-World-TW_PaletteEditor.cmd`, start graphical Play, and
inspect the three generated object views from above:

- The 4x4 target-hue atlas samples 16 evenly distributed angles around the
  complete catalog. Each sparse saturation/value variant snaps that target to
  its nearest actually-authored hue, puts one saturation step on each row, and
  moves light-to-dark within the row. It does not flatten separate rows,
  invent missing cross-product combinations, or display gray placeholders. The
  standalone row below the panels is the actual white-to-black neutral ramp.
- The hue strip previews 60 evenly distributed samples from the 180-hue vivid
  tier and repeats hue zero at the far edge to expose the wrap seam. Its
  preview limit does not remove colors from the catalog.
- The paired acceptance ring recreates the static rainbow test without smoke.
  Its thick inner ring is the nearest palette result for each of the 360 exact
  HSV requests; its thin outer rim is the request itself. A neutral separator
  makes mismatches and bands visible without placing unrelated variants next
  to one another.

All three views are projections only. They do not add palette variants or
particle resources. The log's `rainbow_acceptance` and `rainbow_metrics` events
are the quantitative acceptance record.

Graphical Play first completes Workbench's normal player-spawn handshake at an
offscreen FFA spawn point, then activates an input-disabled camera 55 metres
directly above the comparison-board center. The helper body remains outside the
camera frustum; it is present only because Workbench otherwise leaves graphical
Play at 99% while waiting for a player-spawn completion signal.

Open `Configs/Authoring/TW_PaletteEditorDraft.conf` in Config Editor. Its native
side inspector exposes the base hue count, the saturation-step array, each
step's value/brightness array and per-variant hue counts, and the standalone neutral-value array; no in-game
dialog is used. Save the draft with Ctrl+S,
then restart graphical Play to refresh all three views. Draft saves never
regenerate particle resources.

When the draft is ready, run
`Plugins > TastyWax > Palette Editor > Publish Palette Editor Draft`. That
explicit action copies the draft into `Configs/TW_StaticSmokePalette.conf`. The
canonical resource rebuild then regenerates the discovered chromatic-smoke
masters. `Plugins > TastyWax > Palette Editor > Reset Palette Editor Draft`
copies the last published canonical values back into the draft without
regenerating smoke resources.
