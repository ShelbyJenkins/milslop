# Outstanding handling work

Use [trials and tuning](trials.md) for measurements and the boat configs for
reference bands and approval state. Preserve native buoyancy and the authored
sea templates when investigating these issues.

- **Ocean-query flat patches:** compare the rendered surface with probe readings,
  including partial-hull and single-point faults. Whole-hull rejection can miss
  short or local patches; inspect isolated burial spikes before changing a tune.
  Verify the waterplane's held-reading recovery in head, beam and quartering seas.
- **Fleet sampling:** compare a `-Solo` control with the normal fleet before
  accepting a hull comparison. Resolve inconsistent native and scripted water
  readings independently of tuning.
- **Crest departure and landings:** check Catalina's bow-down response, physical
  airtime and landing severity under sustained power. Separate crest launches
  from water-query faults and engine shutdown. Observe full-hull reserve response
  without sacrificing calm trim or increasing repeated landings.
- **Native reserve and recovery:** compare finite-depth and moving-recovery
  screens with actual calm and wave response. Report Adelaide's native heave
  mismatch without weakening required submerged lift to match a period.
- **Adelaide in waves:** validate the native-only recipe in hosted play,
  including pilot ownership, launch-dock clearance and independent aft flight
  deck freeboard. Model trim changes need matching collision, visual, anchor,
  compartment, interaction and probe geometry.
- **Remote multiplayer duration and scale:** the local 1/2/4-client matrix does
  not establish long-session capacity on separate machines or real internet
  links. Reuse the existing multiplayer checks when qualifying those conditions,
  particularly while rapid cargo motion raises the pose update rate.
- **Water-entry effects:** inspect splash height and scale during crest and
  trough landings. Confirm the effect follows the actual water surface.
- **Measurement interpretation:** distinguish dry-point proxies and body
  acceleration from physical flight. Validate short wet acceleration episodes
  and landings alongside rendered contact; a relative rank alone does not
  explain the force change.

## Deferred deck performance work

Start with work that also helps awake vehicles. Measure each change against the
same loaded-deck scenario, separating script time from native physics time;
being stationary does not establish that a vehicle is asleep.

- **Send timer guard:** return before `NeedsFastPoses()` when even the shortest
  possible send interval has not elapsed. Preserve timer accumulation and the
  selected interval's remainder. Measure above and below the fast send rate;
  there is little benefit when every frame is already eligible to send.
- **Reference pose reuse:** decode each reference body pose once and reuse it in
  `SameDeckPose()`. Preserve the eight-corner tolerance test, reference lifetime
  and body roster changes; keep reading bounds unless their validity is assured.
- **Lock-check transform reuse:** share physics transforms within a lock check
  instead of reading them repeatedly. Preserve centre-of-mass coordinates,
  teleport detection and immediate rise, slip, turn and tilt release.
- **Deck search bounds:** narrow candidate queries to the authored deck regions
  with approach margins. Cover every deck level and arriving aircraft; verify
  discovery at edges and during landing before replacing the whole-hull query.
- **Parked vehicle wake source:** defer the
  [live-hull wake investigation](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/vehicle-automation/README.md).
  Localize wake transitions around script and native physics, isolate deck carry
  and hull motion, then measure the cost before changing sleep behavior. Verify
  wake on control input, impacts and ship movement.
- **Reduced check and send frequency:** consider only after the work above.
  Running lock checks every N steps can delay release. Suppressing unchanged
  ship snapshots or restricting fast poses to occupied decks needs multiplayer
  checks for observers, boarding, joining, packet loss and reference refresh;
  deck-relative body poses already use tolerance-based updates.

## Accepted deck limitations

These remain unresolved by choice. Preserve their regression thresholds; an
accepted limitation is not a passing result.

- **Native boarding:** entry can intermittently time out with `SeatObstructed`.
  Cancellation near seating completion can also leave an observer's character
  about 1.2 to 1.3 m from the acting client's position. Reproduce through the
  helicopter UI with a second observing client; manually cancel near completion.
- **Severe network impairment:** delayed/lost updates can produce roughly 2 m of
  observer disagreement, late native seat changes and ship playback pauses.
  A clean local pass does not qualify these conditions. Client frame stalls and
  transport delay are separate disturbances.
- **Deck player respawns:** moving Adelaide respawns can settle 1.7 to 1.9 m from
  the marker, exceeding the 1.5 m tolerance while healthy and attached. This is
  acceptable only while spawning on deck is not production-ready. Correct the
  offset before promoting deck spawning to production.

Runtime mechanisms belong in [boat runtime](boat-runtime.md). Reproduce a
problem before changing settings, inspect invalid-session diagnostics, and
record run outcomes in the task or pull request.
