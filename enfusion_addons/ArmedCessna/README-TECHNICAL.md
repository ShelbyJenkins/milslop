# Armed Cessna

The five versions of zboq0's Cessna 172 live in `Prefabs/Vehicles/Cessna172`.
`ACS_Cessna172.et` is the unarmed base. The four armed variants inherit from
`ACS_Cessna172Armed_Base.et`. Game Master lists a randomized prefab for each
version with its available stripe colors.

Tasty Wax supplies the smoke effects.

## Flight model

The 16.17 m² wing and tail respond to local airflow, including rotation and
sideslip. Clean aileron travel is 20° up and 15° down. Rudder travel is
16°10′ in plan view. The Robertson landing flaps extend to 40° in nine seconds
and lower both ailerons by an estimated 13°. Full pedal or parking brake holds the
aircraft at full throttle on dry pavement. Both brake only the main wheels.
[FAA 172S type data](https://data.ntsb.gov/Docket/Document/docBLOB?FileExtension=.PDF&FileName=FAA+Type+Certificate+Data+Sheet+No.+3A12-Master.PDF&ID=40338401#page=29) ·
[F172M wing geometry](https://vliegclubhilversum.nl/documents/2021/10/PH-JBC-manual.pdf) ·
[Cessna 172 stability data](https://kasnakoglu.wordpress.com/wp-content/uploads/2013/09/ck_timc_1011770142331216661760.pdf#page=6)

At 1,105 kg and 3,000 ft in still air, neutral trim balances the aircraft at
110 knots indicated with flaps up and about 57% throttle.

The racing tune models the Franklin 6AS-350-A conversion from the 172B–M on
this 172S-style body. At 94% throttle it delivers 235 hp continuous to
15,000 ft. Full throttle gives 250 hp to 12,500 ft, with a five-minute rating
observed by the pilot. Both ratings govern at 2,800 RPM. The 78-inch propeller
uses an estimated 153 kW of disk power at takeoff. The cockpit airspeed gauge
reads equivalent airspeed. Cruise and climb performance for this combination
are estimates. [FAA installation certificate](https://drs.faa.gov/browse/excelExternalWindow/BBD3D41C80F8523985256CC10083D5DD.0001) ·
[Franklin engine ratings](https://openairdocs.org/files/sha256/a1/d5/a1d572a4597f172e57ca724f47a97b3d6b76ad4377a3e4c7748a5345fdf0b6ec) ·
[McCauley propeller guide](https://mccauley.txtav.com/-/media/mccauley/files/mag.pdf)

Robertson's short-field figures at 2,300 lb on dry pavement in still air are
82 m of rollout and 242 m from 50 ft. The handling trial uses 46 knots
equivalent at 50 ft and 39 at touchdown, accounting for the supplement's
airspeed correction. It measures rollout from first main-wheel contact to a
sustained stop. [Robertson R/STOL supplement](https://www.lsvr.de/de/wp-content/uploads/2019/10/POH-Cessna-172-P-D-EKRM.pdf)

The separate [ArmedCessnaTrials](Trials/ArmedCessnaTrials.gproj) project contains `ACS_CessnaHandling`.
Open it from [Trials/tools](Trials/tools), play it in Workbench and filter the log on `ACS_FLIGHT` for dive recovery,
loops, lift and glide, turns, climb, hands-off cruise and rated level speed. A 114-knot
aileron test compares roll rate with the measured 18.3°/s. The landing runs
check full and half braking, excess approach speed and full-power brake holds
on pavement and a static Adelaide deck section.
[Cessna 172 flight-test data, tables C.57 and C.58](https://etd.auburn.edu/bitstream/handle/10415/10282/Harper_AutomatedCalibrationMethodology_Final.pdf?isAllowed=y&sequence=4#page=264) ·
[Stock 172S handbook benchmarks](https://www.flygoodyear.com/images/downloads/Cessna%20CE-172SP%20POH.pdf)

## Aircraft systems

A player who takes over a seated pilot can fly by mouse. The trim and flap hints show
only to Cessna pilots, and the Workshop prefab's duplicate gauge handler and
per-frame exhaust log are gone.

Each aileron, elevator half, flap and the rudder is a hit zone that keeps less
of the pilot's deflection as it is damaged and none once it is destroyed
(`ACS_CessnaControlSurface.conf`). Crash damage reaches the surface nearest the
contact, so a wing tip in a tree damages that aileron.

Fire is the base game's vehicle fire on the Hull, which lights more easily
(**Incendiary Reduction** 0) and burns at one fixed rate (**Min** and **Max Fire
Burning Time**). The fire also damages random parts, including flight controls.
`ACS_CessnaFireComponent` applies steady engine damage at the rate set by
**Engine Burn Time**. With the engine off, the fire has an **Extinguish Chance**
each second. With it running, the pilot sees the **Engine Fire Hint**. Seated
occupants are immune to fire damage and can still be hurt by the wreck's explosion.

`ACS_CessnaColorComponent` paints the red livery stripe and the steady fin
beacon in its **Color**; a transparent color keeps the original red, and each
colourway in `Variants/` sets only this color. The beacon's glow is capped so
it keeps that color at night, and a color darker than **Minimum Beacon
Brightness** is brightened on it.

The pilot uses the turret fire binding (left mouse). The NSVs and pods fire
in turn and the KPVTs fire together. The pods sit above the wings, clear of
the flaps. The two weapon slots on the `ACS_WingGuns` hardpoint spawn and
position the models. The guns and pods have no collision shapes: on the
pilot's client the plane's own body struck them. A shape defined in the
hardpoint prefab and merged into the airplane crashes the game when the
wreck model is swapped in.

With a color, the tracers and rocket flames
take the nearest color in `ACS_CessnaTracerPalette.conf`, whose colors are all
at half value or brighter; a darker color glows at half value in its own hue
and saturation. **Color Tracers** and **Color Flames** bake them from
`ACS_Tracer_emit.emat` and `Particles/Weapons/ACS_RocketFlame.ptc`; after editing
either, run **TastyWax > Generate Static Color Smokes**. **Rounds Per Gun** on
`ACS_CessnaGunMountsComponent` loads each belt at spawn and when Game Master
rearms the turrets; its rocket pod rearm reloads the pods. The gunship HUD names
the gun and its ammunition or next rocket, shows both counts, amber below
**Low Ammo Fraction** on `ACS_CessnaWeaponInfo` and red when empty, and marks
where the rounds cross (**Gun Cross First Person**, **Gun Cross Third
Person**). A gun whose box is destroyed (**Size** on
`ACS_CessnaHitBoxComponent`, health in `ACS_CessnaHitBox.et`) loses its belt,
so the other gun fires every cycle; a pod whose box is destroyed loses its
rockets.

The **Horn** binding (middle mouse) turns smoke on and off. The supply refills
while the smoke is off and shows as a bar under the gun label; leaving the
seat, or destroying the airplane or the tail's `ACS_SmokeEmitter` box, stops
it. **Capacity**, **Recharge Time**, **Outlet** and **Particle** are on
`ACS_CessnaSmokeComponent`. With a color the trail is the nearest Tasty Wax
swatch; after editing `ACS_CessnaSmoke.ptc`, run **TastyWax > Generate Static
Color Smokes**. `Worlds/Testing/ACS_CessnaTest` parks the stock, unarmed and
armed airplanes side by side.

## Asset credits

[Cessna 172](https://reforger.armaplatform.com/workshop/69BAEE0D439966FE) is by
zboq0 under the [Arma Public License](https://www.bohemia.net/community/licenses/arma-public-license).
`ACS_Cessna172_Base.et` removes obsolete wheel data and an unused sound
reference for Reforger 1.9. `ACS_Cessna172_CockpitPanel.et` updates the
animation bindings and shows the combined fuel level of both tanks.
`ACS_Cessna172_Engine.acp` lowers propeller gain with distance and routes the
pilot's propeller and motor through `VEH_Animations` to keep them out of the
five voices shared by nearby engines on `VEH_Engine`.
The revised control-surface animation
and `ACS_Cessna172_Stripe_Mask.edds` also derive from the Workshop aircraft
and its burgundy livery. This add-on is published under
the APL. Propeller Flight Core by PandaMods is a dependency only.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Armed Cessna |
| Summary | Five Cessna 172 variants, four armed with wing guns or rocket pods and a smoke trail, with retuned flight, quieter audio, stripe colours and Game Master placement. |
| Description | [Workshop description](README.md) |
| Preview Image | [armed-cessna-workshop.jpg](docs/art/workshop/armed-cessna-workshop.jpg) |
| Screenshots | None |
| Contributors | None |
| Category | Vehicles |
| Tags | cessna airplane aircraft aviation game-master |
| Visibility | Unlisted |
| Version | 1.0.1 |
| License | [Arma Public License](https://www.bohemia.net/community/licenses/arma-public-license) |
| Change notes | Prevented aircraft self-collisions on the pilot's client and reduced particle file counts with the new Tasty Wax palette layout. |
