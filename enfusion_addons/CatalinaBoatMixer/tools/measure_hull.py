"""Measure a boat's hull collider as the boat prefab levels it, and level a prefab's slots and points.

    python measure_hull.py <Boat> <colliders.json> [<part colliders.json> ...] [--spacing 4] [--waterline y] [--com-y y] [--deck-below y]
    python measure_hull.py <Boat> <colliders.json> --at=x,z[,ymax] [--at=x,z[,ymax] ...]
    python measure_hull.py <Boat> level [--prefab <unlevelled.et>] [--point name=x,y,z ...] [--slot name=x,y,z[,pitch,yaw,roll] ...]

<Boat> names the boat's config, tools/boats/<Boat>.json. Supply the collision JSON for the hull
that contains collision.hull_collider, then any part collision JSON files. The part models sit
at the model origin, as they do in the source part prefabs.
Every value is in the model frame levelled by collision.level_slope about collision.level_pivot,
as build_collision_scene.py levels the colliders. A negative number is passed as --at=-7.5,0.

Sections cut the hull at constant z every --spacing metres. The keel of a section is its lowest
point within a metre of the centre line, and the deck its highest, below --deck-below for a hull
with superstructure on its centre line. The median of the slopes between stations is each line's
rise per metre toward the bow, which ignores the rising bow and stern, and gives the level_slope
that would level it. Amidships is z 0, where the trials probe loads the deck.

The waterline is the keel amidships plus the middle of real_ship.draught_m, or --waterline. The
waterplane corners are the bounds of the hull's horizontal section at the waterline, and the deck
edge is the outermost x of the section amidships within half a metre of the deck. Given the
centre of mass height --com-y, the settle depth is how far the centre of mass floats below the
waterline. The part colliders' lowest point over the keel segments is the height keel_top_y stays
below.

--at gives each point's surface height, the highest height at which the vertical line through it
meets the hull, below ymax if given, and every height at which it meets the hull.

The water effects component takes its hull values from the waterline. Each bow point is the
outermost point of the hull on its side at the waterline, --bow-aft (default 0.1) of the
waterline length aft of the stem, moved out level, along the hull's normal there with its
vertical part taken away, until it lies SPRAY_STANDOFF metres off the hull's surface. That clears
the emitter ellipses of CBM_BowSpray.ptc, 0.5 m across, and their offset, so every particle is
born outside the hull, and keeps the point on the waterline. The spray throws up the slope of the bow, the steepest way up
the hull's surface at the point, turned out from the surface by half --spray-cone (default 30)
and --spray-out (default 5) degrees: --spray-cone is the outer value of the emitters' ConeAngle,
the full angle of the fan they throw around their axis, so the fan's inner edge runs --spray-out
degrees off the bow's slope. The stern point is the aftmost point of the
waterplane on its centre line, and the waterline beam is the waterplane's width. Pass --waterline
at the height the boat floats at in the engine, its trials draught above the keel, when the
config's draught is the real vessel's or another scale's.

The level mode turns values authored on the unlevelled source model into the levelled prefab's.
Each slot of a slot manager turns with the hull, its Offset and its Angles. Every other Offset in
the prefab, where a character boards, sits or looks from or a sound plays, moves with the hull
and keeps its Angles, so a character stays upright. --point and --slot add single values. Angles
are Enfusion's pitch, yaw and roll, with AnglesToMatrix = Ry(yaw) Rx(-pitch) Rz(-roll). Levelling
a prefab twice tilts it twice, so input whose slots already lean by the levelling angle is refused.
Thrust points are buoyancy settings chosen for the levelled hull and are not levelled.
"""
import argparse
import json
import math
import statistics
import sys
from pathlib import Path

from build_collision_scene import Levelling, TriangleMesh
from cbm_resources import number

CENTRE_BAND = 1.0
DECK_EDGE_BAND = 0.5
AMIDSHIPS_Z = 0.0
SPRAY_STANDOFF = 0.35


class Hull(TriangleMesh):
    """A levelled hull collider, measured for the trials probe and the boat config."""

    def centre_line(self, z, deck_below):
        """Lowest point of the section at z within CENTRE_BAND of the centre line, and its highest
        at or below deck_below; None where the section misses the band."""
        keel = deck = None
        for (x0, y0), (x1, y1) in self.section(z):
            if x0 > x1:
                x0, y0, x1, y1 = x1, y1, x0, y0
            if x1 < -CENTRE_BAND or x0 > CENTRE_BAND:
                continue
            for x in (max(x0, -CENTRE_BAND), min(x1, CENTRE_BAND)):
                y = y0 if x1 == x0 else y0 + (y1 - y0) * (x - x0) / (x1 - x0)
                keel = y if keel is None else min(keel, y)
                if y <= deck_below:
                    deck = y if deck is None else max(deck, y)
        return keel, deck

    def deck_edges(self, z, deck_y):
        """Lowest and highest x of the section at z within DECK_EDGE_BAND of deck_y."""
        low, high = deck_y - DECK_EDGE_BAND, deck_y + DECK_EDGE_BAND
        xs = []
        for (x0, y0), (x1, y1) in self.section(z):
            xs += [x for x, y in ((x0, y0), (x1, y1)) if low <= y <= high]
            for bound in (low, high):
                if (y0 - bound) * (y1 - bound) < 0:
                    xs.append(x0 + (bound - y0) / (y1 - y0) * (x1 - x0))
        return min(xs), max(xs)

    def waterplane(self, y):
        """Bounds (x_min, z_min, x_max, z_max) of the hull's horizontal section at height y."""
        xs, zs = [], []
        for tri in self.tris:
            for p, q in ((tri[0], tri[1]), (tri[1], tri[2]), (tri[2], tri[0])):
                p, q = self.verts[p], self.verts[q]
                if (p[1] - y) * (q[1] - y) > 0 or p[1] == q[1]:
                    continue
                t = (y - p[1]) / (q[1] - p[1])
                xs.append(p[0] + (q[0] - p[0]) * t)
                zs.append(p[2] + (q[2] - p[2]) * t)
        return min(xs), min(zs), max(xs), max(zs)

    def heights_at(self, x, z):
        """Every height at which the vertical line through (x, z) meets the hull, lowest first."""
        heights = []
        for a, b, c in self.tris:
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = self.verts[a], self.verts[b], self.verts[c]
            if min(ax, bx, cx) > x or max(ax, bx, cx) < x or min(az, bz, cz) > z or max(az, bz, cz) < z:
                continue
            det = (bx - ax) * (cz - az) - (cx - ax) * (bz - az)
            if abs(det) < 1e-12:
                continue
            u = ((x - ax) * (cz - az) - (cx - ax) * (z - az)) / det
            v = ((bx - ax) * (z - az) - (x - ax) * (bz - az)) / det
            if u >= -1e-9 and v >= -1e-9 and u + v <= 1 + 1e-9:
                heights.append(ay + u * (by - ay) + v * (cy - ay))
        return sorted(heights)

    def outermost(self, y, z, side):
        """The outermost point of the hull at height y and station z on one side, side 1 for
        starboard and -1 for port, and the unit normal of the hull there turned to that side; None
        where the line misses the hull."""
        best = None
        for a, b, c in self.tris:
            (ax, ay, az), (bx, by, bz), (cx, cy, cz) = self.verts[a], self.verts[b], self.verts[c]
            if min(ay, by, cy) > y or max(ay, by, cy) < y or min(az, bz, cz) > z or max(az, bz, cz) < z:
                continue
            det = (by - ay) * (cz - az) - (cy - ay) * (bz - az)
            if abs(det) < 1e-12:
                continue
            u = ((y - ay) * (cz - az) - (cy - ay) * (z - az)) / det
            v = ((by - ay) * (z - az) - (y - ay) * (bz - az)) / det
            if u < -1e-9 or v < -1e-9 or u + v > 1 + 1e-9:
                continue
            x = ax + u * (bx - ax) + v * (cx - ax)
            if best is None or x * side > best[0][0] * side:
                e, f = (bx - ax, by - ay, bz - az), (cx - ax, cy - ay, cz - az)
                normal = (e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0])
                length = math.copysign(math.hypot(*normal), normal[0] * side)
                best = ((x, y, z), tuple(n / length for n in normal))
        return best


def bow_point(hull, waterline, z, side, tilt_degrees):
    """The bow point on one side, outside the hull, and the direction its spray throws: up the
    slope of the bow turned tilt_degrees out from the hull's surface."""
    found = hull.outermost(waterline, z, side)
    assert found is not None, f"the waterline misses the hull at z {z:.2f} on side {side}"
    point, normal = found
    up_slope = tuple(axis - n * normal[1] for axis, n in zip((0.0, 1.0, 0.0), normal))
    length = math.hypot(*up_slope)
    assert length > 0.1, f"the hull at z {z:.2f} on side {side} is too flat to have a slope up the bow"
    tilt = math.radians(tilt_degrees)
    direction = tuple(math.cos(tilt) * s / length + math.sin(tilt) * n for s, n in zip(up_slope, normal))
    level = (normal[0], 0.0, normal[2])
    reach = SPRAY_STANDOFF / (normal[0] ** 2 + normal[2] ** 2)
    return tuple(p + reach * n for p, n in zip(point, level)), direction


def median_slope(stations):
    """Median of the slopes between every two (z, y) stations."""
    return statistics.median((y1 - y0) / (z1 - z0) for i, (z0, y0) in enumerate(stations) for z1, y1 in stations[i + 1:])


def fmt(values, digits=4):
    """Values as prefab text: fixed decimals, trailing zeros and negative zeros dropped."""
    return " ".join(number(value, digits) for value in values)


def load_colliders(path, levelling):
    """Every trimesh collider of a colliders JSON as (name, levelled vertices, triangles)."""
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    return [(col["name"], [levelling.point(v) for v in col["verts"]], col["tris"]) for col in data["colliders"]]


def measure(boat, args):
    collision = boat["collision"]
    levelling = Levelling.from_collision(collision)
    by_name = {name: (verts, tris) for name, verts, tris in load_colliders(args.inputs[0], levelling)}
    hull = Hull(*by_name[collision["hull_collider"]])
    print(f"{boat['boat']}: {collision['hull_collider']} levelled by slope {levelling.slope} about {fmt(levelling.pivot)}")

    if args.at:
        for point in args.at:
            x, z, *limit = (float(part) for part in point.split(","))
            y_max = limit[0] if limit else math.inf
            heights = hull.heights_at(x, z)
            below = [y for y in heights if y <= y_max]
            surface = f"{below[-1]:.2f}" if below else "none"
            print(f"x {x:g} z {z:g}: surface y {surface}; the hull at y {' '.join(f'{y:.2f}' for y in heights)}")
        return

    xs, ys, zs = zip(*hull.verts)
    print(f"Bounds x {min(xs):.2f}..{max(xs):.2f} y {min(ys):.2f}..{max(ys):.2f} z {min(zs):.2f}..{max(zs):.2f}")
    print()
    print("      z    keel    deck")
    keel_line, deck_line = [], []
    first = math.ceil(min(zs) / args.spacing)
    for z in (i * args.spacing for i in range(first, math.floor(max(zs) / args.spacing) + 1)):
        keel, deck = hull.centre_line(z, args.deck_below)
        cells = ["" if y is None else f"{y:.2f}" for y in (keel, deck)]
        print(f"{z:7.1f} {cells[0]:>7} {cells[1]:>7}")
        if keel is not None:
            keel_line.append((z, keel))
        if deck is not None:
            deck_line.append((z, deck))
    print()
    for name, line in (("keel", keel_line), ("deck", deck_line)):
        rise = median_slope(line)
        suggested = math.tan(math.atan(levelling.slope) + math.atan(rise))
        print(f"The {name} line rises {rise:.5f} per metre toward the bow; level_slope {suggested:.5f} levels it (configured {levelling.slope}).")

    keel_y, deck_y = hull.centre_line(AMIDSHIPS_Z, args.deck_below)
    assert keel_y is not None and deck_y is not None, "the section amidships misses the centre line"
    model = boat.get("real_ship", {}).get("model", {})
    print(f"Amidships: keel_y {keel_y:.2f}, deck_y {deck_y:.2f} (real_ship.model keel_y {model.get('keel_y')}, deck_y {model.get('deck_y')}).")
    if args.waterline is None:
        if "draught_m" not in boat.get("real_ship", {}):
            sys.exit("The boat config has no real_ship.draught_m; pass --waterline.")
        draught = boat["real_ship"]["draught_m"]["value"]
        draught = sum(draught) / len(draught) if isinstance(draught, list) else draught
        waterline = keel_y + draught
        print(f"Waterline y {waterline:.2f}: the keel plus the real draught of {draught:.2f} m.")
    else:
        waterline = args.waterline
        print(f"Waterline y {waterline:.2f}, a draught of {waterline - keel_y:.2f} m.")
    x_min, z_min, x_max, z_max = hull.waterplane(waterline)
    print(f"Waterplane x {x_min:.2f}..{x_max:.2f} z {z_min:.2f}..{z_max:.2f}.")
    port, starboard = hull.deck_edges(AMIDSHIPS_Z, deck_y)
    print(f"Deck edge amidships: port x {port:.2f}, starboard x {starboard:.2f}.")
    settle = None
    if args.com_y is not None:
        settle = waterline - args.com_y
        print(f"Settle depth: the waterline less the centre of mass y {args.com_y:g} is {settle:.3f}.")

    reach = (min(segment["z_min"] for segment in collision["keel_segments"]), max(segment["z_max"] for segment in collision["keel_segments"]))
    for path in args.inputs[1:]:
        lowest = min(((v[1], v, name) for name, verts, _ in load_colliders(path, levelling) for v in verts if reach[0] <= v[2] <= reach[1]), default=None)
        if lowest is None:
            print(f"{Path(path).name}: no collider over the keel's z {reach[0]:g}..{reach[1]:g}.")
            continue
        y, v, name = lowest
        verdict = "stays below it" if collision["keel_top_y"] < y else "reaches it and must be lowered"
        print(f"{Path(path).name}: {name} reaches down to y {y:.2f} at x {v[0]:.2f} z {v[2]:.2f} over the keel's z {reach[0]:g}..{reach[1]:g}; keel_top_y {collision['keel_top_y']} {verdict}.")

    print()
    print("CBM_TrialProbeComponent:")
    print(f" m_vWaterplaneMin {fmt((x_min, 0, z_min), 2)}")
    print(f" m_vWaterplaneMax {fmt((x_max, 0, z_max), 2)}")
    print(f" m_fKeelY {fmt([keel_y], 2)}")
    print(f" m_fDeckY {fmt([deck_y], 2)}")
    print(f" m_fDeckEdgeX {fmt([starboard], 2)}")
    if settle is not None:
        print(f" m_fSettleDepth {fmt([settle], 2)}")

    bow_z = z_max - args.bow_aft * (z_max - z_min)
    print()
    print(f"CBM_HullWaterEffectsComponent, bow points at z {bow_z:.2f}, port then starboard:")
    for side in (-1, 1):
        point, direction = bow_point(hull, waterline, bow_z, side, args.spray_cone / 2 + args.spray_out)
        print(f" m_vOffset {fmt(point, 3)}")
        print(f" m_vSprayDirection {fmt(direction, 3)}")
    print(f" m_vSternPoint {fmt(((x_min + x_max) / 2, waterline, z_min), 3)}")
    print(f" m_fWaterlineBeam {fmt([x_max - x_min], 2)}")


def rotation(axis, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    if axis == 0:
        return ((1, 0, 0), (0, c, -s), (0, s, c))
    if axis == 1:
        return ((c, 0, s), (0, 1, 0), (-s, 0, c))
    return ((c, -s, 0), (s, c, 0), (0, 0, 1))


def product(a, b):
    return tuple(tuple(sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)) for i in range(3))


def angles_to_matrix(angles):
    """Enfusion's AnglesToMatrix of prefab Angles (pitch, yaw, roll) in degrees; the columns are the
    frame's x, y and z axes."""
    pitch, yaw, roll = angles
    return product(product(rotation(1, yaw), rotation(0, -pitch)), rotation(2, -roll))


def matrix_to_angles(matrix):
    forward = [row[2] for row in matrix]
    pitch = math.degrees(math.asin(max(-1.0, min(1.0, forward[1]))))
    yaw = math.degrees(math.atan2(forward[0], forward[2]))
    rest = product(product(rotation(0, pitch), rotation(1, -yaw)), matrix)
    angles = (pitch, yaw, -math.degrees(math.atan2(rest[1][0], rest[0][0])))
    assert all(abs(p - q) < 1e-9 for r, s in zip(angles_to_matrix(angles), matrix) for p, q in zip(r, s))
    return angles


def prefab_blocks(text):
    """Every block of prefab text as (path of headers, {property: value}), in file order."""
    blocks, stack = [], [((), {})]
    for line in text.splitlines():
        line = line.strip()
        if line.endswith("{"):
            block = (stack[-1][0] + (line[:-1].strip(),), {})
            blocks.append(block)
            stack.append(block)
        elif line == "}":
            stack.pop()
        elif line:
            key, _, value = line.partition(" ")
            stack[-1][1][key] = value
    return blocks


def level(boat, args):
    levelling = Levelling.from_collision(boat["collision"])
    if levelling.slope == 0:
        sys.exit("collision.level_slope is 0: the hull is not levelled.")
    tilt = ((1, 0, 0), (0, levelling.cos, -levelling.sin), (0, levelling.sin, levelling.cos))
    lean = math.degrees(math.atan(levelling.slope))
    print(f"{boat['boat']}: levelled {lean:.4f} degrees bow-down about {fmt(levelling.pivot)}")

    slots, points = [], []
    if args.prefab:
        for path, properties in prefab_blocks(Path(args.prefab).read_text(encoding="utf-8")):
            if path[-1].startswith("EntitySlotInfo ") and len(path) > 1 and path[-2] == "Slots":
                offset = [float(v) for v in properties.get("Offset", "0 0 0").split()]
                angles = [float(v) for v in properties.get("Angles", "0 0 0").split()]
                slots.append((" > ".join(path[2:]), offset, angles))
            elif "Offset" in properties:
                points.append((" > ".join(path[2:]), [float(v) for v in properties["Offset"].split()]))
    for text in args.slot:
        name, _, values = text.partition("=")
        values = [float(v) for v in values.split(",")]
        slots.append((name, values[:3], values[3:] or [0.0, 0.0, 0.0]))
    for text in args.point:
        name, _, values = text.partition("=")
        points.append((name, [float(v) for v in values.split(",")]))

    levelled = []
    for name, _, angles in slots:
        up = [row[1] for row in angles_to_matrix(angles)]
        if abs(math.degrees(math.atan2(up[2], up[1])) - lean) < 0.01:
            levelled.append(name.split(" > ")[-1])
    if levelled:
        sys.exit(f"Refused: these slots already lean {lean:.4f} degrees bow-down, as a levelled prefab's do; "
                 f"pass the unlevelled source values: {', '.join(levelled)}")

    for name, offset, angles in slots:
        print(name)
        print(f" Offset {fmt(levelling.point(offset))}")
        print(f" Angles {fmt(matrix_to_angles(product(tilt, angles_to_matrix(angles))))}")
    for name, offset in points:
        print(name)
        print(f" Offset {fmt(levelling.point(offset))}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("boat")
    parser.add_argument("inputs", nargs="+", help="the source colliders JSON then any part colliders JSONs, or level")
    parser.add_argument("--spacing", type=float, default=4.0)
    parser.add_argument("--waterline", type=float)
    parser.add_argument("--com-y", type=float)
    parser.add_argument("--deck-below", type=float, default=math.inf)
    parser.add_argument("--at", action="append", default=[])
    parser.add_argument("--bow-aft", type=float, default=0.1)
    parser.add_argument("--spray-out", type=float, default=5.0)
    parser.add_argument("--spray-cone", type=float, default=30.0)
    parser.add_argument("--prefab")
    parser.add_argument("--point", action="append", default=[])
    parser.add_argument("--slot", action="append", default=[])
    args = parser.parse_args()
    boat = json.loads((Path(__file__).resolve().parent / "boats" / f"{args.boat}.json").read_text(encoding="utf-8"))
    if args.inputs == ["level"]:
        level(boat, args)
    else:
        measure(boat, args)


if __name__ == "__main__":
    main()
