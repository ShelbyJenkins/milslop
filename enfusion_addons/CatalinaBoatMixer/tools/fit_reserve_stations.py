"""Fit a boat's reserve-buoyancy stations and displacement to its hull collider.

    python fit_reserve_stations.py <Boat> <colliders.json> --waterline y [--from z] [--to z] [--spacing 0.6] [--deck y]

<Boat> names the boat's config, tools/boats/<Boat>.json. The input JSON supplies the collider
named by collision.hull_collider. The collider is measured in the frame
build_collision_scene.py levels it to, as measure_hull.py measures it. --waterline is the calm
waterline's height in that frame, the height the boat floats at in the engine, which the sea
trials' calm block measures.

CBM_ReserveBuoyancyComponent lifts at stations along the hull above the calm waterline, each a
slice of hull of a length, m_fLength, standing for the hull half way to its neighbours or to the
hull's end, whose section is a trapezium: m_fBeam wide where the hull begins, m_fRise above the
waterline (0 for a slice in the water, more under an overhanging bow), widening by m_fFlare per
metre of height up to the side's top, m_fFreeboard above the waterline, where the sea comes aboard.
The stations stand every --spacing metres on a lattice through z 0, by default along the whole
hull: from the first lattice point at least half a spacing forward of the transom, that station
standing for the hull to its end when its slice ends less than half a spacing from it, to the last one inside the stem. --from and --to narrow the run. The transom is
--aft, by default the z of real_ship.model.transom_top, since the collider runs on past it over a
motor bracket or boarding step that is not hull. The native lift points leave the hull above the
calm waterline out at every station, not only at the bow: a stern driven under on a steep face
meets no more lift than a stern at rest without its own stations.

Each station's section is the hull collider's at its z: its width at a height is the spread of the
section's outer points there, the hull begins at the lowest height from the waterline up at which
it has width, and its side's top is the highest height at which it keeps at least SIDE_SHARE of
its greatest width, so a console or a cabin on the centre line is not the side. The flare is the
least-squares slope of the width over the height from where the hull begins to the side's top, the
beam the width where it begins, and the freeboard the lesser of the side's top and --deck, the
gunwale cap's height, which real_ship.model.deck_y gives by default. The displacement is the
collider's volume below the waterline, from the same sections every SLICE metres, which
m_fDisplacement takes; a station lifts by the boat's weight times its covered volume over it.

The tool prints the component block to paste into the boat prefab under the inherited ID of
CBM_ReserveBuoyancyComponent, each station a CBM_ReserveStation block that needs an ID of its own
from the boat's GUID block, and the fit of every station beside the hull it stands for. Standard
library only.
"""
import argparse
import json
import math
import sys
from pathlib import Path

from build_collision_scene import Levelling, TriangleMesh
from measure_hull import load_colliders

#: Heights are sampled this far apart up a section, and sections this far apart along the hull
#: for the displacement.
STEP = 0.02
SLICE = 0.05
#: A height counts as the hull's side while the section keeps this share of its greatest width.
SIDE_SHARE = 0.8


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def load_hull(config, colliders_path):
    """The hull collider the config names, levelled as the prefab levels it."""
    name = config["collision"]["hull_collider"]
    levelling = Levelling.from_collision(config["collision"])
    for collider, verts, tris in load_colliders(colliders_path, levelling):
        if collider == name:
            return TriangleMesh(verts, tris)
    raise SystemExit(f"{colliders_path} has no collider {name}.")


def width_at(segments, y):
    """Spread of the section's points at height y, 0 where no segment crosses it."""
    xs = []
    for (x0, y0), (x1, y1) in segments:
        if (y0 - y) * (y1 - y) > 0:
            continue
        if y0 == y1:
            xs += [x0, x1]
        else:
            xs.append(x0 + (y - y0) / (y1 - y0) * (x1 - x0))
    return max(xs) - min(xs) if xs else 0.0


def fit_station(hull, z, waterline, deck):
    """(rise, beam, flare, freeboard, fit) of the section at z, or None where the section has no
    hull above the waterline. fit is the RMS error of the fitted width over the heights fitted."""
    segments = hull.section(z)
    if not segments:
        return None
    top = max(max(y0, y1) for (_, y0), (_, y1) in segments)
    heights = []
    y = waterline
    while y <= top + 1e-9:
        heights.append((y, width_at(segments, y)))
        y += STEP
    widest = max(width for _, width in heights)
    if widest <= 0:
        return None
    begin = next(y for y, width in heights if width > 0)
    side_top = max(y for y, width in heights if width >= SIDE_SHARE * widest)
    freeboard_y = min(deck, side_top) if deck is not None else side_top
    fitted = [(y - begin, width) for y, width in heights if begin <= y <= freeboard_y]
    beam = fitted[0][1]
    if len(fitted) > 1 and any(h > 0 for h, _ in fitted):
        # Least squares through the beam at the hull's beginning: width = beam + flare * height.
        flare = sum(h * (width - beam) for h, width in fitted) / sum(h * h for h, _ in fitted)
    else:
        flare = 0.0
    error = math.sqrt(sum((beam + flare * h - width) ** 2 for h, width in fitted) / len(fitted))
    return begin - waterline, beam, flare, freeboard_y - waterline, error


def displacement(hull, waterline, z_min, z_max):
    """The collider's volume below the waterline, m3, from sections SLICE apart."""
    volume = 0.0
    z = z_min + SLICE / 2
    while z < z_max:
        segments = hull.section(z)
        if segments:
            bottom = min(min(y0, y1) for (_, y0), (_, y1) in segments)
            y = bottom + STEP / 2
            area = 0.0
            while y < waterline:
                area += width_at(segments, y) * STEP
                y += STEP
            volume += area * SLICE
        z += SLICE
    return volume


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("boat", help="the boat's config, tools/boats/<boat>.json")
    parser.add_argument("colliders", help="the hull collision geometry in JSON")
    parser.add_argument("--waterline", type=float, required=True, help="height of the calm waterline in the levelled model frame")
    parser.add_argument("--from", dest="z_from", type=float, help="z of the aftmost station (by default the first lattice point at least half a spacing forward of the transom)")
    parser.add_argument("--to", dest="z_to", type=float, help="z of the foremost station (the last lattice point inside the stem)")
    parser.add_argument("--aft", type=float, help="z where the hull ends aft, the transom (real_ship.model.transom_top)")
    parser.add_argument("--spacing", type=float, default=0.6, help="metres between stations (0.6)")
    parser.add_argument("--deck", type=float, help="height of the gunwale cap, the top of the open hull (real_ship.model.deck_y)")
    args = parser.parse_args()

    config = read_json(Path(__file__).resolve().parent / "boats" / f"{args.boat}.json")
    hull = load_hull(config, args.colliders)
    z_min = min(v[2] for v in hull.verts)
    z_max = max(v[2] for v in hull.verts)
    deck = args.deck
    if deck is None:
        deck = config.get("real_ship", {}).get("model", {}).get("deck_y")
    aft_end = args.aft
    if aft_end is None:
        transom = config.get("real_ship", {}).get("model", {}).get("transom_top", {}).get("value")
        aft_end = transom[2] if transom else z_min
    z_from = args.z_from
    if z_from is None:
        z_from = args.spacing * math.ceil((aft_end + args.spacing / 2) / args.spacing - 1e-6)
    z_to = args.z_to
    if z_to is None:
        z_to = z_from + args.spacing * math.floor((z_max - 1e-6 - z_from) / args.spacing)
    zs = []
    z = z_from
    while z <= z_to + 1e-6:
        zs.append(round(z, 4))
        z += args.spacing
    stations = []
    for index, z in enumerate(zs):
        fit = fit_station(hull, z, args.waterline, deck)
        if fit is None:
            print(f"z {z:g}: the collider has no hull above the waterline there; left out", file=sys.stderr)
            continue
        aft = (zs[index - 1] + z) / 2 if index > 0 else z - args.spacing / 2
        if index == 0 and aft - aft_end < args.spacing / 2:
            # No station could stand between this one and the transom: it stands for the hull to its end.
            aft = aft_end
        fore = (zs[index + 1] + z) / 2 if index + 1 < len(zs) else min(z_max, z + args.spacing / 2)
        stations.append((z, fore - aft) + fit)
    volume = displacement(hull, args.waterline, z_min, z_max)

    cap = f"gunwale cap y {deck:g}" if deck is not None else "no gunwale cap given, so each freeboard is its side's top"
    print(f"{config['boat']}: {config['collision']['hull_collider']} from z {aft_end:.2f} to {z_max:.2f} at the calm "
          f"waterline y {args.waterline:g}, {cap}, displacement below the waterline {volume:.3f} m3.")
    print()
    print("      z  length    rise    beam   flare  freeboard  fit rms")
    for z, length, rise, beam, flare, freeboard, error in stations:
        print(f"  {z:5.2f}  {length:6.3f}  {rise:6.3f}  {beam:6.3f}  {flare:6.3f}  {freeboard:9.3f}  {error:7.3f}")
    print()
    print("Paste into the boat prefab, under its ancestry's CBM_ReserveBuoyancyComponent ID, and give each station")
    print("an ID from the boat's GUID block; the shared boat prefab authors no station, since lists add up across prefabs.")
    print()
    print(" CBM_ReserveBuoyancyComponent \"{ID}\" {")
    print(f"  m_fDisplacement {volume:.3f}")
    print("  m_aStations {")
    for z, length, rise, beam, flare, freeboard, _ in stations:
        print("   CBM_ReserveStation \"{ID}\" {")
        print(f"    m_vWaterline 0 {args.waterline:g} {z:g}")
        print(f"    m_fLength {length:.3f}")
        if rise > 1e-4:
            print(f"    m_fRise {rise:.3f}")
        if beam > 1e-4:
            print(f"    m_fBeam {beam:.3f}")
        print(f"    m_fFlare {flare:.3f}")
        print(f"    m_fFreeboard {freeboard:.3f}")
        print("   }")
    print("  }")
    print(" }")


if __name__ == "__main__":
    main()
