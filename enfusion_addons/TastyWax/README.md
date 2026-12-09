I got nerd-sniped into making dynamically colored smoke. The prefabs for carryable smokes and flares with field settable color are quite nice. So are the workbench authorable mortars. Implementing your own smoke with its own ptc settings is a PITA though. Requires a ptc for each color in the palette which can be anywhere from 8 up to 720 if you want. The plugin will update or create them for you, but it's still slow and every time you change a setting it needs to be re-run.

Randomized color picking feature is also nice if you need a randomized color for assigning a unique color to a player like milslop does.

HANDHELD ITEMS
- Chromatic M18 and Chromatic RDG-2 smoke grenades. Each keeps its own model, throw, fuse and sound, and both burn for 90 seconds in the color you chose.
- Chromatic Flare (M127A1) and Chromatic Flare (RSP-30). The color is locked when you fire and holds through the whole descent.
- Every casing glows faintly in its selected color, so you can tell them apart at night.

PICKING A COLOR
With the item in hand:
- Hold Freelook and look around to choose one of 180 hues.
- Keep holding Freelook and use the mouse wheel to change saturation.
- Also hold Sprint while scrolling to change brightness.
Smoke uses the nearest of 713 prebuilt colors. The server checks every color change, and all players see the same color.

GAME MASTER
All four items can be placed as inventory items. Search for "Chromatic" with modded content shown, place one, pick it up and choose a color.

FOR SCENARIO MAKERS (WORKBENCH)
- Colored HE mortar lines and creeping barrages: draw a spline, then set shell count, spacing, timing, hue sweep, saturation and brightness. A damage scale goes from full native damage down to 0, which spares characters, vehicles and buildings but can still fell trees and knock off helmets. An optional shell glow is also available.
- Sequential smoke screens laid along a spline in any color.
- Single colored smoke shells and illumination flares fired from server script with an RGB color.
- Flare drop zone: draw a polygon and it keeps dropping randomly colored illumination flares inside it.
- A colored smoke emitter prefab with a script API for color, birth rate, lifetime, size and wind. Assign its smoke layers first; the M18 smoke layers already come in all 713 colors.

FOR MODDERS
Tasty Wax can be used as a dependency. Workbench plugins generate color palettes for your own smoke particle effects, and a script-side identity color generator hands out visually distinct colors. The mod includes test worlds for smoke, flares, mortar patterns and identity colors.

REQUIREMENTS
Arma Reforger only. No other mods are needed.

The source repository is private.

LICENSE
Community Code License
