# HMAS Adelaide reference scope

The [Adelaide boat config](../../CatalinaBoatMixer/tools/boats/HMAS_Adelaide.json) owns reference dimensions, speed and motion bands.
Published particulars and naval-architecture estimates have different evidential weight.
Estimated periods, damping, deck-load response, sea-state motion and stopping distances
are calibration targets, not measured Adelaide trials.

Use waterline beam for hydrostatics rather than flight-deck overhang. Sister-ship data
from Juan Carlos I or Anadolu describe a related design and must remain labeled as such.
The Workshop hull's keel-to-deck height differs from the real ship; matching draught does
not also match freeboard. Fin-stabilizer effects depend on speed and cannot be represented
by one constant stopped/underway roll damping.

Sea-state bands describe the reference model and its assumed heading, speed and spectrum.
Compare like conditions and keep Froude scaling separate from asset scale. Reduced game
mass changes response to deck loads and collision even where native flotation is unchanged.
[Trials](../../CatalinaBoatMixer/docs/trials.md) owns the comparison procedure.

## Sources

- [Royal Australian Navy ship particulars](https://www.navy.gov.au/capabilities/ships-boats-and-submarines/hmas-adelaide-iii).
- [Archived RAN LHD characteristics](https://web.archive.org/web/20161205063150id_/http://www.navy.gov.au/fleet/ships-boats-craft/lhd).
- [Juan Carlos I design particulars](https://sectormaritimo.es/wp-content/uploads/2016/05/Juan-Carlos-I.pdf).
- [Propulsion and stabilizers](https://armada.defensa.gob.es/archivo/rgm/2010/12/cap07.pdf).
- [USNA seakeeping and sea-state definitions](https://www.usna.edu/NAOE/_files/documents/Courses/EN400/02.08%20Chapter%208.pdf).
- [IMO intact-stability methods](https://assets.publishing.service.gov.uk/media/6441189f22ef3b000f66f5dc/MSIS43_Intact_Stability_R05.23.pdf).
- [IMO maneuvering definitions](https://wwwcdn.imo.org/localresources/en/KnowledgeCentre/IndexofIMOResolutions/MSCResolutions/MSC.137(76).pdf).
