# Static smoke color specification

## Generated files are tracked

Every generated smoke PTC (the chromatic palette swatches under `Generated/`
directories and the fixed-color bakes below) is committed to git. Swatch GUIDs
and filenames are deterministic, so the files are portable across checkouts: a
fresh worktree needs no Workbench materialization pass. Generation runs are
content-driven — a converged tree rewrites nothing — and only change files
when a master, an assigned color definition, or a manifest changes; commit whatever
they rewrite.

## Compile-time fixed-color smokes

Some consumers need exactly one color that is known at build time (the warm-up
team-selection smokes, for example) rather than the full canonical palette. A
`TW_StaticColorSmokeManifest` config declares those bakes: each request names
a source master PTC, one RGB color, an authored 16-hex output
GUID, and optional serialized EmitterDef setting overrides
(`TW_StaticColorSmokeSetting`: property name, type, value — e.g. Lifetime,
EmittingTime, SizeMultiplier, BirthRate). The manifest owns the addon-relative
output directory; outputs may overwrite the paths/GUIDs of previously
hand-authored PTCs so prefab references never churn. A request whose source is
a material (`.emat`) bakes a material instead: its `Color` and `Emissive` take
the color, converted to linear.

`TW_StaticColorSmokeGeneratorPlugin` ("TastyWax > Generate Static Color
Smokes") discovers every manifest in the project — manifest config file names
must contain `StaticColorSmoke` — and bakes each request. Unlike palette
swatches, a baked PTC keeps its source whole: nothing is stripped for runtime
replay and the source birth rate is kept. Outside a palette manifest it is a
complete standalone effect, and no TastyWax runtime component (or addon
dependency) is needed to play it. Saving a manifest
also regenerates it through the build hook. A commandline run
(`-wbModule=ResourceManager -plugin=TW_StaticColorSmokeGeneratorPlugin
-autoclose=1`) writes the same files.

A manifest with a palette definition expands its one template request into
every catalog color, named `<output name>_<index>` under the template GUID's
first eight hex digits. Its materials stay one file per color. Its PTCs hold
eight consecutive colors per file and are named after the first; each color is
a full copy of the source's emitters named `<source emitter>_c<position>`.
Spawned natively, such a file plays all its colors at once.
`TW_StaticColorSmokeManifest.SpawnOutput` spawns it and finishes the other
colors' emitters before they simulate, so the requested color plays exactly as
the source does, speed-driven births included.

The first consumer is `MilSlopCore/Configs/MS_StaticColorSmokes.conf`,
which bakes the three team-selection smokes from
`Particles/Teams/MS_TeamSelectionSmoke_Base.ptc` in place over their original
paths and GUIDs.

## Contract

TastyWax supports a configurable color definition per consumer, with the original
canonical set as the default. A logical smoke source is a composition of
member master PTCs (a "virtual PTC"). Generation recolors every emitter of a
member, and every source plays all of them. Each distinct master and
definition pair gets a generated PTC set. Callers provide arbitrary 8-bit RGB
and receive the nearest member of the assigned definition;
for a fixed-position smoke source, exactly one private PTC per member slot
emits at a time, all in the same selected color.

The checked-in definition allocates a separate hue count to each HSV variant.
The vivid boundary has 180 two-degree hues, matching the grenade picker's
native hue positions; hue density then falls with darkness and desaturation:

| HSV saturation | HSV value | Hue count |
| ---: | ---: | ---: |
| 100% | 100% | 180 |
| 85% | 100% | 90 |
| 70% | 100% | 72 |
| 70% | 90% | 72 |
| 70% | 70% | 60 |
| 70% | 50% | 48 |
| 70% | 30% | 36 |
| 70% | 20% | 24 |
| 55% | 100% | 60 |
| 40% | 90% | 36 |
| 40% | 60% | 24 |

Eleven achromatic entries at V100, V87, V74, V62, V50, V39, V28, V18, V9,
V1, and V0 generate once rather than once per hue. Their nonlinear HSV values
are approximately uniform in OKLab lightness, covering white, grays,
near-blacks, and black. The 702 chromatic and 11 neutral entries therefore
produce 713 resources under the 720-resource ceiling. The `S100/V100` tier is
the full-gamut boundary; the S70
ladder provides the main brightness range, and the two S40 members cover light
and mid-value muted requests. The full-brightness S85, S70 and S55 rings give
full-brightness requests below 100% saturation a close match at every hue;
without them the nearest match trades hue for lightness, and a hue sweep
switches tiers partway round. The tapered lattice omits low-saturation dark
combinations because those colors converge toward the same neutral and would
multiply nearly identical PTCs across a dense hue ring.

`Configs/TW_StaticSmokePalette.conf` is both the engine-native authoring panel
and export format. Its typed `TW_StaticSmokePaletteDefinition` owns a
base/maximum hue count and an ordered array of saturation steps; each step owns
its ordered value variants and each variant may inherit or reduce the base hue
count. A separate ordered neutral-value array owns the non-duplicated
achromatic ramp. Every variant's hue angles evenly sample the complete 360
degrees. The validated limits are 360 base hues, 32 saturation steps, 128
variants, and 720 total resources. At least one variant must use the base count
and no variant may exceed it. The checked-in values above are policy, not
hard-coded dimensions.

## Generation

`TW_StaticSmokePaletteGeneratorPlugin` is the Workbench generator. It:

1. loads and validates the consumer-assigned typed definition;
2. converts each authored HSV hue/saturation/value target through the shared
   six-sector `TW_RainbowColor` routine and rounds it to integer sRGB;
3. projects each member master PTC referenced by a
   `TW_ChromaticSmokeEmitterComponent` (single reference or composition list)
   down to its compile-time shell — on every emitter of the member, every
   parameter `TW_SmokeParameterRegistry` marks runtime-replayable is stripped,
   the Color lifecycle is replaced with the fixed RGB, and the emitter is
   written with no births and already finished (`BirthRate 0`,
   `EmittingTime 0`, `Repeat 0`);
4. writes stable GUID-backed PTCs under the adjacent `Generated/` directory
   for the default, or `Generated/Palette_<definition GUID>/` for a custom set.
   Each PTC holds eight consecutive swatches
   (`TW_ChromaticSmokeGeneratedResources.COLORS_PER_EFFECT`) and is named after
   the first. A swatch's copy of master emitter N is named
   `<master emitter>_c<position>` and sits at
   `position * member emitter count + N`;
5. serializes each PTC to a scratch file first and compares it with the
   existing output, so only content-changed files are written and submitted to
   Workbench as one rebuild batch; runtime-replayable member edits change no
   generated content and rebuild nothing.

The menu defaults to a chosen master PTC or consumer prefab, with the Resource
Manager's single selection used to pre-fill the target. **All Discovered** is
an explicit option. Missing-palette confirmation and stale-file reporting use
the same requested scope as generation. Prefab compositions override their
legacy single reference, including inherited references, just as at runtime.
Global discovery replaces its previous session inventory so removed references
do not keep participating in later global refreshes.

Independent consumer budgets are implemented end to end; see
[PALETTE_DEFINITIONS.md](PALETTE_DEFINITIONS.md). A definition edit refreshes
only discovered pairs assigned to it. A master edit refreshes its discovered
pairs across definitions. Prefab targets use their assignment; a manual master
target with multiple definitions requires an explicit choice. The build
confirmation lists pair-specific counts and the total generated-file budget.

Output saves have bounded retries. Chromatic generation also finishes the
current pass before retrying failed swatches, up to three passes, so a temporary
write failure does not immediately stop the entire palette. Retries keep each
swatch's canonical index and resource identity. An exhausted per-file retry is
logged as a warning while the caller can still recover; a red generation error
is reserved for the generator's final failure. If a save still fails, the
generator reports the failed path and partial counts and submits successfully
updated existing resources for rebuild before returning failure. A later run
can then resume without skipping the rebuilds of previously saved sources.

A member with no palette yet is built from the explicit menu action after a
confirmation dialog lists it, or from a commandline run with `-create=1`; the
build hook fails such members with `reason=palette_required`, as does a
commandline run without `-create=1`.

At runtime, `TW_SmokeProfileSnapshot` captures the replayable parameters from
each member and replays them onto that member's materialized colored shell
before the requested birth rate is applied.

The Workshop delivers every file as its own download fragment, so one PTC per
swatch made the add-on thousands of fragments. Eight swatches per PTC cuts the
file count eightfold. The swatches a live effect does not play stay finished
and never simulate; each still costs about 1.5 KB of memory per emitter in
every live effect.

Custom generated GUIDs and paths are namespaced by master GUID, definition
GUID and the PTC's first swatch index. The default preserves its original master/index identities
and paths for compatibility. Stable
index filenames let palette edits overwrite the same resource instead of
creating a second path with the same GUID. Hue, saturation, and value remain
available through the canonical palette name in runtime diagnostics. Canonical
index order is variant-major: configured saturation-step order, each step's
configured value order, then increasing hue within that variant. This keeps
each variable-density hue ring contiguous. The standalone neutral values
follow all chromatic entries in configured order.

## Selection

`TW_StaticSmokePalette.SelectClosest(red, green, blue)` clamps each channel to
`0..255`, converts the request to OKLab once, scans all configured swatches, and
minimizes squared Euclidean distance in OKLab:

```text
(candidate.L - requested.L)^2
+ (candidate.a - requested.a)^2
+ (candidate.b - requested.b)^2
```

The scan only replaces the current best on a strictly smaller distance, so
equal-distance ties resolve to the lower index within the assigned definition.
`TW_StaticSmokePaletteCatalog` caches RGB, names, target metadata and OKLab
per definition GUID. Static APIs retain default behavior and accept an optional
final definition resource argument. Selections and rings hold their original
catalog snapshot across cache resets; restart Play after definition edits.
There is no generated switch table.

`TW_StaticSmokeSelection` retains requested and resolved RGB, selected index,
perceptual squared distance, and the legacy squared-sRGB diagnostic. This keeps
diagnostics without pretending that an arbitrary request was exactly
represented.

### Hue rings

`SelectClosest` answers one point at a time, which is the wrong question for a
caller rendering a *sequence* of colors around a closed loop. Because the
lattice is tiered rather than a uniform grid, neighbouring requests near a tier
boundary resolve to different tiers, and those tiers differ in lightness and
chroma as well as hue. Independent per-point selection therefore destroys the
two properties that make a ring read as a gradient: monotonic hue progression
and constant lightness.

`TW_StaticSmokePalette.SelectHueRing(saturation, value, pointCount)` answers the
sequence question instead. It builds the `pointCount` requested colors from a
continuous HSV circle at the given saturation and value, then chooses the single
candidate whose evenly spaced ring minimizes total squared OKLab error over
every point. Each configured saturation/value variant competes as a ring of its
own hue count; the achromatic ramp competes as a one-color ring, so a request no
chromatic tier can represent resolves to an honest gray rather than to a rainbow
at the wrong saturation. The returned `TW_StaticSmokeHueRing` maps point index
to resource by `hueIndex = pointIndex * hueCount / pointCount`.

That integer division floors deliberately. `floor((n - 1) * k / n) < k` for
every `n`, so the last point can never wrap onto hue index zero and duplicate
the ring's opening color; rounding would wrap whenever `k / n < 0.5`. Flooring
also makes each color's run length even by construction when a ring carries more
points than the variant has hues.

Distance-based color sequences can instead call
`GetRGB255AtPhase(phase)` on that selected
ring. Phase is measured in turns: zero is red, one completes the cycle, and
whole turns wrap in either direction. This lookup chooses the nearest hue in
the selected variant, including wrapping at the red seam, without using the
ring's point count. Neutral rings return their single neutral.

Every ring color is a palette member, so passing either RGB lookup's output back through
`SetColorRGB` round-trips exactly: no palette entry shares another's RGB, and the
resolved color equals the requested one. Total error scales with `pointCount`,
but finite sampling and hue quantization can affect the selected variant.
Callers that need stable selection while resizing their occurrence set should
use a fixed selection sample count and the phase-based lookup.

## Runtime ownership

`TW_ChromaticSmokeEmitterComponent` owns one logical source: a composition of
member master PTCs (the ordered `m_aReferenceParticleEffects` list, or the
legacy single reference as a one-member composition). For the selected swatch
a fixed-position source materializes one effect per member slot, all in the
same color, each replaying its own member's captured runtime profile onto
the selected swatch's emitters; the PTC's other swatches stay finished. Slot
overrides and the slot birth rate drive the swatch's first emitter; the
member's other emitters keep their authored share of that rate. Selecting a new swatch sets every previous effect's
ordinary birth rate to zero and calls native `StopEmission()` to suppress
velocity-driven births, lets their live particles drain, starts the new slot
group, and deletes the old entities when their combined active-particle count
reaches zero.

A source with physics puffs may use multi-emitter members. Each puff spawns the
swatch's PTC and replays master emitter N onto the swatch's emitter N; the
color-transition drain above applies to fixed-position sources only.

Each member derives its generated PTC identities from its master, definition
and index, so compositions referencing the same member and definition share
its palette. Authored-only particle fields remain private to the member while
every consumer shares one color-selection contract.

## Picker boundary

Grenade selection remains HSV-derived RGB state. Hue look input now has 180
two-degree positions and uses an RGB30 replicated request, the smallest
integer-channel grid that preserves all 180 vivid positions. Saturation/value
wheel steps remain at 10%, and authority checks and held-to-projectile transfer
are unchanged. Only final deployed smoke resolution maps RGB to a palette member.
The palette is independent of `TW_IdentityColorGenerator`.

## Palette editor

The palette editor's `TW_PaletteColorWheel` presentation component renders the
draft definition as three active particle-free views. Its 4x4 atlas samples 16
hue targets. Each sparse saturation/value variant snaps a panel target to its
nearest actually-authored hue, places one saturation step on each row, and
moves monotonically from light to dark across that row; it does not flatten
unrelated rows, synthesize a cross-product, or draw gray placeholder cells. One
standalone row below the panels displays the actual achromatic entries. A
bounded 60-sample preview of the 180-hue vivid variant runs linearly and
repeats hue zero at the seam. The
paired 360-sample acceptance ring places the nearest palette result on the thick
inner ring and the exact HSV request on the thin outer rim. The atlas and strip
are bounded previews only; they do not remove resources from the
variable-density catalog.

The acceptance log reports unique selected resources, longest repeated band,
mean/maximum request error, and maximum adjacent jump in OKLab distance scaled
by 100. For the checked-in palette the 360-sample full-saturation/full-value
ring selects all 180 vivid resources, repeats one resource for at most three
samples, has mean error 0.283237, maximum error 1.120688, and maximum adjacent
jump 2.521473. The
exact reference ring's maximum adjacent jump is 1.4008.

`TW_StaticSmokePaletteDefinition` exposes programmatic setters and builders for
the base hue count, saturation steps, their value variants and per-variant hue
counts, and neutral values. After an in-memory change, reset
`TW_StaticSmokePalette` and rebuild the comparison views.

The editor world is `Worlds/Authoring/TW_PaletteEditor/TW_PaletteEditor.ent`
and can be opened with `Open-World-TW_PaletteEditor.cmd`.
