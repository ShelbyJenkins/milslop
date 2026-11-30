# Moving-wall terrain regression capture

This isolated world inherits Everon's terrain and city assets. It uses the
islanded in a stream of stars arena's diagonal heading and a 724 m movement path, independent of
edits to the playable arena. Normal-height walls expose terrain-driven rebuilds
that a flat world cannot detect.

Run `./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_StraightWallTerrainValidation`
from the repository root.
The prebuilt wall is sampled for 20 seconds of movement; `-Quick` uses a
3-second warm-up and a 5-second sample.

It checks fixed route clearance and height reuse, then zero rebuilds and
native collision alignment while moving.

`RV_TRAVEL_TEST event=complete result=pass` confirms these functional checks.
