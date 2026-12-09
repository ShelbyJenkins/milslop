# Montique asset credits

- **Arma 2 Fishing Boat by Bohemia Interactive a.s.** The hull, fittings, propeller and rudder are adapted from `fishing_boat.p3d` in the [Arma 2 Sample Models](https://community.bohemia.net/wiki/Arma_2_Sample_Models). The paint, deck, window and instrument textures come from `water2.pbo` in the [Arma Licensed Data Pack](https://community.bohemia.net/wiki/Arma_Licensed_Data_Pack). The adapted model and textures are licensed for noncommercial use in Arma games with attribution under the [Arma Public License](addon/LICENSE-ARMA-PUBLIC-LICENSE.txt).
- **Dieselpunk Compass by ChickenHatMan.** The [model](https://www.fab.com/listings/ec41d19c-1618-4b79-81da-ea355649e015) uses [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Montique scales the housing and lens to an 11 cm dial, replaces the dial and pointer, adds a tapered support and packs the maps into BCR and NMO textures.
- **Compass rose by Razorbliss, based on Ed Stevenhagen's compass rose.** The [public-domain artwork](https://commons.wikimedia.org/wiki/File:Compass_rose_nesw.svg) was adapted for the compass face. See the [shared compass artwork](../CatalinaBoatMixer/tools/source-assets/compass/README.md).
- **Distressed Painted Planks by Rob Tuytel.** The [CC0 texture set](https://polyhaven.com/a/distressed_painted_planks) supplies the paint-chip shapes from the diffuse and roughness maps in the aft work deck textures.

The project's review closed with the following credits in the [Workshop description](README.md#credits).

Fishing Boat model and textures © Bohemia Interactive a.s., adapted for Montique under APL.

Dieselpunk Compass by ChickenHatMan, licensed under CC BY 4.0, adapted for Montique.

## Arma 2 source files

The model is Bohemia Interactive's `Water/CA/Water2/FISHING_BOAT/fishing_boat.p3d`
from the [Arma 2 Sample Models](https://community.bohemia.net/wiki/Arma_2_Sample_Models)
archive `A2SM_Data_DPL_APL.zip`. The copy at
`tools/source-assets/Arma2/CA/Water2/FISHING_BOAT/fishing_boat.p3d` has SHA-256
`20e1e2087873cae529f3fd1c15dd8ae0f0b955fe26d97297e8a4a7d5888acaaf`. Its
textures come from `water2.pbo` in the
[Arma Licensed Data Pack](https://community.bohemia.net/wiki/Arma_Licensed_Data_Pack)
archive `ALDP_A2_PBOs_APL_part3.zip`. The archives also contain the source `config.cpp`, `model.cfg`, RVMATs and PAAs.

The source archive's [Arma Public License](tools/source-assets/Arma2/Arma_Public_License.txt)
is kept with the model.

### Source textures

The PAA textures have PNG copies in `tools/source-assets/Converted/Textures/`.

| PNG | Original material | Montique use |
| --- | --- | --- |
| `fishboat_001_co.png` | `fishboat_001.rvmat` | `Montique_Paint01`, `Montique_DeckWood` |
| `fishboat_002_co.png` | `fishboat_002.rvmat` | `Montique_Paint02`, `Montique_CabinPaint` |
| `fishboat_003_ca.png` | `lode_skla.rvmat` | `Montique_Glass` |
| `fishboat_clock_ca.png` | dial atlas | gauges (`Montique_GaugeFace`) |

`fishboat_001_co.png` has SHA-256
`0c4390a4fc13ce382c22fc87277af424ad0c551a9faa910d173c4ef5c149a61a` and
`fishboat_002_co.png` has SHA-256
`69154ad6e526c03648bfbc1f34893bfe883ed554eeb8ff8ef13eff50d56ecdda`.
The canonical model packs a copy of `fishboat_002_co.png` with one painted
detail removed.
The two paint RVMATs use Arma's Super shader with `_nohq` normal and `_smdi`
specular-gloss maps, which Montique does not use. The `_damage` and `_destruct`
RVMATs are damage stages. The `bis_klan` clan-sign faces map to
`Montique_Clan` and the mast lamp's flare faces to `Montique_Flare`; neither
is drawn.

The original `model.cfg` animations are listed below. Montique's wheel,
propeller and rudder pivots come from their Memory-LOD axes.

| Animation | Selection and axis | Source | Range (rad) |
| --- | --- | --- | --- |
| `fuel_1` | `fuel`, `fuel_osa` | fuel | -2.356 to 2.356 |
| `rpm_1` | `rpm`, `rpm_osa` | speed | -2.356 to 2.356 |
| `kompas_1` | `kompas`, `kompas_osa` | direction | -pi to pi |
| `volant_1` (wheel) | `volant`, `volant_osa` | drivingWheel | -2 to 2 |
| `kormidlo_1` (rudder) | `kormidlo`, `kormidlo_osa` | drivingWheel | 1.309 to -1.309 |
| `vrtule_1` (propeller) | `vrtule`, `vrtule_osa` | rotor, looped | 0 to 62.83 |

The original does not animate the cabin door.

### APL-derived content

All original geometry, including the propeller and rudder, carries APL, as do
these maps. All but the `.edds` textures are packed in the canonical model:

- `Montique_ExteriorDeckHeight.png` and `Montique_ExteriorDeckGrayBrownColor.png`,
  from `fishboat_001_co.png`;
- the three `Montique_AftWorkDeck` maps, reprojected from `fishboat_002_co.png`;
- `Montique_ExtinguisherPaintLook.png` and `Montique_ExtinguisherRoughness.png`,
  from a crop of `fishboat_002_co.png`;
- `Montique_Paint01_BCR.edds`, from `fishboat_001_co.png`, and
  `Montique_Paint02_BCR.edds` and `Montique_CabinPaint_BCR.edds`, from the
  packed `fishboat_002_co.png`, CabinPaint with a procedural roughness mottle;
- `Montique_DeckWood_BCR.edds` and `_NMO.edds`, from the two exterior deck maps;
- `Montique_AftDeck_BCR.edds` and `_NMO.edds`, from the three
  `Montique_AftWorkDeck` maps, the NMO with a procedural non-skid grit;
- `Montique_Extinguisher_BCR.edds`, from the two extinguisher maps;
- `Montique_Glass_BCR.edds`, from `fishboat_003_ca.png`;
- `Montique_GaugeFace_BCR.edds`, which packs `fishboat_clock_ca.png`.
