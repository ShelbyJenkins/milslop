# Identity color laboratory

`TW_IdentityColorLaboratory.ent` is the dedicated `MpTest_Basic` test area for
the process-lifetime identity color generator. It uses the same production
`TW_IdentityColorGenerator` a real consumer uses, and paints each issued color
onto a flat material-colored square built from the same swatch material and
mutable per-object material instance as the palette editor's color wheel
(`Materials/Palette/TW_PaletteSwatch.emat` on
`Prefabs/Authoring/Parts/TW_PaletteSwatch.et` hosts). No smoke is involved.

The checked-in test world issues one fake identity color every 111 milliseconds
and retains 1,000 sample cards in a centered 32-column grid. The fixture treats
the authored size, spacing, and gap as preferences, then automatically fits the
complete grid inside a 224-by-224-metre play area. With the checked-in values,
the resolved spacing is 7 metres and each card is 6.5 metres wide. Generation
stops when all 1,000 slots are full, preserving the complete palette for review.

## Running visual mode

1. Open
   `Worlds/Testing/TW_IdentityColorLaboratory/TW_IdentityColorLaboratory.ent`
   in World Editor, or use `Open-World-TW_IdentityColorLaboratory.cmd`.
2. Start a graphical authoritative Play session. Workbench completes its
   normal player-spawn handshake at an offscreen helper spawn, then the same
   input-disabled fixed camera used by the palette editor frames the complete
   card area from above.
3. Watch for `TW_IDENTITY_COLOR_LAB event=generator_built` and
   `event=layout_resolved`, followed by one
   `event=issued` line per visible issuance.

Graphical clients do not construct a second generator. A dedicated/headless
authority continues issuing and replicating the packed color plus grid index;
each connected graphical peer creates or recolors its local sample square. The
headless authority itself creates no presentation entities and can also run
the independent generator-only stress pass.

## Editing the fixture

Select `TW_IdentityColorLaboratory` and edit its
`TW_IdentityColorLaboratoryComponent`. The prefab exposes:

- sample prefab, sample material, square half-size, and square height;
- saturation and brightness ranges;
- visual enablement and issuance interval;
- visible sample count, grid width, preferred spacing, play-area half-extents,
  and preferred card gap;
- independent stress enablement and issuance count.

The laboratory origin is `(128, 0.05, 128)`. Card rows and columns are centered
around that origin. The resolver clamps the visible count to 1,024, computes
the required row count, and reduces spacing/card size when necessary so no card
edge crosses either configured play-area boundary. A partially populated last
row is centered independently rather than hanging off one side.

## Stress mode

Enable **Stress Mode** to request the configured number of colors immediately
without spawning a sample per request. Visual and stress modes are
independent, but when both are enabled the stress pass intentionally runs
first; the visible sequence therefore begins after those colors have already
been burned.

Stress logging is aggregated approximately every 500 requests and reports the
completed count, total measured generator time, rolling average, maximum
individual request duration, current Oklab distance times 100, and remaining
candidate colors. Timing brackets only `RequestColor()`.

## Validation boundary

This world intentionally contains no OPZO component or
`AA_OPZOIdentityAdapterComponent`; consumer event/reset validation belongs in
the separate Arma Arcade validation fixture. This area is for palette
progression and generator-only stress behavior. It inherits the prefab's
generator defaults, including the full neutral range.

Validate uniqueness, authored bounds, and maximum selection score independently,
including after releases. Compare nearest-neighbor distances and closest pairs
with random palettes at early and full-board counts. Inspect the rendered board
in issuance order: lighting can change its composition and reduce separation.
An all-pairs average alone does not establish either correctness or appearance.
