# River current

Place one [NS_RiverCurrentController](../Prefabs/NS_RiverCurrentController.et) for each
native `RiverEntity` that should have current. Give the river a unique entity name in
World Editor and set that exact **River Entity Name** on the controller. A missing,
empty, duplicate, or wrong-class reference cannot apply current and reports a warning.
There is no nearest-river fallback. A mapped river split into separate native entities
needs a controller for each selected segment.

Set **River Speed** in metres per second and **Reverse Flow** to choose direction along
the river's centreline. Speed is a gameplay target; width, depth, weather, and ocean sea
state do not set it, and slope varies it only with [Scale With
Elevation](#speed-from-elevation). The River Generator's own Reverse Flow changes texture
direction, so author its visual flow and this physical current consistently. Controller
placement does not create a river volume.

Only dynamic buoyant bodies touching native `WST_RIVER` water inside the selected river's
footprint receive force, on their simulation owner; pond-authored river meshes stay
ponds to the engine and get none. Swimmers are optional through **Affect Swimming
Characters**. The controller does not pull bodies toward the centreline; direction
follows nearby spline segments. A game mode can call `SetRiverSpeed(speed)` or
`SetReverseFlow(reverse)` on the component; the change replicates and affects only that
river. NS_RiverTest's playground and river suites exercise the controller; see [test
worlds](testing.md) and [validation](validation.md).

Mil Slop arenas and matchups can override individual controllers with
`MS_RiverCurrentOverride.et`; see [Core authoring](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/README.md).
The controller remains the river's default, including **Enabled**. Disabled river
controllers still prepare their geometry so a match can enable them. On the authority,
`SetRiverCurrent(enabled, speed, reverse)` changes all three replicated values, and
`RestoreRiverCurrent()` restores their authored defaults.

## Speed from elevation

With **Scale With Elevation** on, the speed varies along the river with its fall. Each
centreline point takes the fall of the spans on either side as a multiple of the river's
average fall from end to end, blended along each span. The local speed is **River
Speed** times the square root of that multiple, held between **Minimum River Speed** and
**Maximum River Speed** (0 and 3 m/s by default). A span four times steeper than average
runs at twice River Speed. Level spans and spans that rise against the fall run at the
minimum; at a minimum of 0 they push nothing. Reverse Flow keeps the pattern. River Speed
0 still switches the current off, and `SetRiverSpeed` changes the speed the spans scale
from. The game stops at load with a FATAL log when the river's ends are at the same
height or the minimum is above the maximum. A negative speed stops it with or without
Scale With Elevation.
