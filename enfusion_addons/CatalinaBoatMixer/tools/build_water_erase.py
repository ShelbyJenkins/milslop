"""Build a closed, inward-facing water eraser inside a boat's visual hull.

    blender --background --python build_water_erase.py -- <boat.json> <model.fbx> [<out.fbx>] [--blend <x.blend>] [--export] [--port 5775]

Input is the original source FBX, not the scaled Enfusion export. The script applies
visual.scale and visual.lower_materials, then uses water_erase settings in Enfusion metres.
It checks topology, winding, intersections and the eraser's inset from the configured skin.

An open cockpit's eraser is lofted from the transom and capped by a flat lid. For enclosed
spaces, water_erase.from_centreline finds the side points by rays from the centreline outward
and steps each ring in under the side decks to the deckhouse walls, aft_cap "station" caps it
at the first station, and the eraser is also surveyed from above; survey rays through the
listed openings, closed in game by moving parts, are left out. water_erase.mesh selects the
visual mesh. collision_mesh adds a skin mesh from the sibling collision FBX. output overrides the destination.

Export requires the owning add-on open in Workbench with Net API enabled. The default
output is <visual.model>_WaterErase.fbx beside the visual model. FBX export precedes blend
saving to avoid local paths. See ../docs/authoring.md.
"""
import collections
import json
import math
import pathlib
import re
import statistics
import struct
import sys

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from cbm_resources import owning_addon

PLATFORMS = ("XBOX_ONE", "XBOX_SERIES", "PS4", "PS5", "HEADLESS")
MESH_COMMON = "{0877E7C4BB2B2C9A}Configs/System/ResourceTypes/PC/MeshObjectCommon.conf"
# A binary FBX string, a type byte and a u32 length before its text, that starts with a drive letter.
DRIVE_PATH_STRING = re.compile(rb"S(.{4})[A-Za-z]:[\\/]", re.DOTALL)
MARCH_STEP = 0.002
# A transom face whose normal lies within 60 degrees of astern; a flatter face, such as the underside of
# a step, is kept clear by the transom faces above and below it.
TRANSOM_FACING = 0.5
# A side point this close to the line between its kept neighbours is left out of its ring.
STRAIGHT_TOLERANCE = 0.004
# Workbench welds vertices closer than about 5 mm, which would collapse a shorter edge.
MIN_EDGE = 0.005
# EBT's export validation reports a face smaller than this, in square metres.
MIN_AREA = 1e-5
SURVEY_STEP = 0.02
SURVEY_HEIGHT_STEP = 0.01
# Offsets outboard of a deckhouse wall at which rays from above find the side deck; the lowest hit is
# the deck, so a fitting on it is passed over.
DECK_PROBES = (0.03, 0.08, 0.15)
# A wall point further than this from the wall found below the lid met something beyond an opening.
WALL_REACH = 0.1
# The furthest a deckhouse wall may run on below its side deck for the ring to step in under it.
DECK_DEPTH = 0.3
# A side deck face turns up within about 25 degrees of vertical.
DECK_FACING = 0.9


def to_enfusion(p):
    return (p[0], p[2], p[1])


class Skin:
    """The hull's outer skin in the scaled Blender frame, the faces of the visual model in the skin
    materials, and the search every ring point goes through."""

    def __init__(self, verts, polys, inset):
        self.tree = BVHTree.FromPolygons(verts, polys)
        self.inset = inset
        used = [verts[i] for poly in polys for i in poly]
        self.low = Vector([min(v[k] for v in used) for k in range(3)])
        self.high = Vector([max(v[k] for v in used) for k in range(3)])
        self.reach = max(abs(self.low.x), abs(self.high.x)) + 1.0

    def hit(self, origin, direction):
        """(location, normal) of the first skin face a ray meets, else None."""
        location, normal, _, _ = self.tree.ray_cast(Vector(origin), Vector(direction).normalized())
        return None if location is None else (location, normal)

    def distance(self, point):
        return self.tree.find_nearest(Vector(point))[3]

    def inside_point(self, origin, direction, limit, back=False):
        """The first point past a ray's hit on the skin, or back toward its origin when back, that lies
        at least inset from every skin face, at most limit from the hit; None when the ray misses or no
        such point lies within limit."""
        direction = Vector(direction).normalized()
        found = self.hit(origin, direction)
        if found is None:
            return None
        return self.clear_point(found[0], -direction if back else direction, limit)

    def clear_point(self, start, march, limit):
        """The first point from start along march that lies at least inset from every skin face, at most
        limit from start; None when no such point lies within limit."""
        t = 0.0
        while t <= limit:
            if self.distance(start + march * t) >= self.inset:
                low, high = max(t - MARCH_STEP, 0.0), t
                for _ in range(12):
                    middle = (low + high) / 2
                    if self.distance(start + march * middle) >= self.inset:
                        high = middle
                    else:
                        low = middle
                return start + march * high
            t += MARCH_STEP
        return None

    def side_point(self, y, z, side):
        """The ring point at height z of station y on a side, 1 starboard or -1 port, by a ray from
        outside toward the centreline; None when there is none on that side of the centreline."""
        point = self.inside_point((side * self.reach, y, z), (-side, 0, 0), self.reach)
        return point if point is not None and side * point.x > 0 else None

    def outward_point(self, y, z, side):
        """The ring point at height z of station y on a side, by a ray from the centreline outward, so
        that a fitting hung outside the hull is never met; None when there is none on that side."""
        point = self.inside_point((0, y, z), (side, 0, 0), self.reach, back=True)
        return point if point is not None and side * point.x > 0 else None

    def keel_point(self, y):
        """The ring point on the centreline of station y, by a ray from below."""
        return self.inside_point((0, y, self.low.z - 1), (0, 0, 1), self.high.z - self.low.z)

    def transom_y(self, z):
        """The y a ring point at height z needs to lie inset forward of the transom: the most forward
        hit from astern on the centreline, within inset above or below z, on a transom face, moved
        forward by the inset along the face's normal. None when no ray meets a transom face."""
        ys = []
        for dz in (-1.0, -0.5, 0.0, 0.5, 1.0):
            found = self.hit((0, self.low.y - 1, z + dz * self.inset), (0, 1, 0))
            if found is not None and abs(found[1].y) >= TRANSOM_FACING:
                ys.append(found[0].y + self.inset / abs(found[1].y))
        return max(ys) if ys else None


class Rings:
    """The ring layout the water_erase section describes: every ring point's key orders it around the
    ring, from the keel point up the starboard side, across the lid and down the port side."""

    def __init__(self, erase):
        self.levels = [float(h) for h in erase["levels"]]
        assert self.levels == sorted(self.levels), "water_erase.levels must rise"
        self.stations = [float(z) for z in erase["stations"]]
        assert self.stations == sorted(self.stations), "water_erase.stations must run forward"
        self.lid = erase["lid"]
        assert self.lid > self.levels[-1], "water_erase.lid must lie above every level"
        self.chine_rise = erase["chine_rise"]
        self.stepped = erase.get("from_centreline", False)
        self.aft_transom = erase.get("aft_cap", "transom") == "transom"
        n = len(self.levels)
        self.keel, self.starboard_chine, self.port_chine = 0, 1, 4 + 2 * n
        self.starboard = [2 + k for k in range(n)]
        self.port = [4 + 2 * n - 1 - k for k in range(n)]
        self.starboard_lid, self.port_lid = 2 + n, 3 + n
        self.end = 5 + 2 * n
        if self.stepped:
            # Each side runs chine, hull levels, deck edge, step, wall levels and lid; the port side
            # mirrors the starboard keys in reverse.
            self.starboard_deck, self.starboard_step = 2 + n, 3 + n
            self.starboard_wall = [4 + n + k for k in range(n)]
            self.starboard_lid = 4 + 2 * n
            self.end = 2 * self.starboard_lid + 1
            mirror = lambda key: self.end - key
            self.port_chine, self.port_deck, self.port_step = mirror(1), mirror(self.starboard_deck), mirror(self.starboard_step)
            self.port = [mirror(key) for key in self.starboard]
            self.port_wall = [mirror(key) for key in self.starboard_wall]
            self.port_lid = mirror(self.starboard_lid)

    def deck(self, skin, y, side):
        """(x, z) of the deckhouse wall's foot on a side of station y and the lowest point of the side
        deck outboard of it. The wall is the first skin face an outward ray meets at the highest level
        below the lid that meets one; rays from above find the deck at its foot, where an outward ray
        just above the deck meets the wall, and then out to the hull, passing over fittings on deck."""
        heights = [h for h in self.levels if h < self.lid - skin.inset] + [self.lid - skin.inset]
        for height in reversed(heights):
            found = skin.hit((0, y, height), (side, 0, 0))
            if found is not None:
                wall = abs(found[0].x)
                break
        else:
            raise AssertionError(f"no deckhouse wall at station z {y:.3f} on side {side}")
        near = [skin.hit((side * (wall + d), y, self.lid), (0, 0, -1)) for d in DECK_PROBES]
        near = [found[0].z for found in near if found is not None]
        assert near, f"no side deck outboard of the wall at station z {y:.3f} on side {side}"
        foot = skin.hit((0, y, min(near) + 2 * skin.inset), (side, 0, 0))
        hull = skin.hit((0, y, min(near) - DECK_DEPTH), (side, 0, 0))
        assert foot is not None and hull is not None, f"no deckhouse wall or hull at the side deck at station z {y:.3f} on side {side}"
        decks = near
        for x in frange(abs(foot[0].x) + DECK_PROBES[0], abs(hull[0].x), SURVEY_STEP):
            found = skin.hit((side * x, y, self.lid), (0, 0, -1))
            if found is not None and found[1].z > DECK_FACING and min(near) - DECK_DEPTH < found[0].z < min(near) + 2 * skin.inset:
                decks.append(found[0].z)
        return abs(foot[0].x), min(decks)

    def stepped_ring(self, skin, y):
        """(key, point) of every point of the ring at station y, in key order, for a ring that runs up
        the hull, in under the side deck to the deckhouse wall and up the wall to the lid, and a
        description of its steps."""
        keel = skin.keel_point(y)
        assert keel is not None, f"no keel point at station z {y:.3f}"
        chine_z = keel.z + self.chine_rise
        chines = {side: skin.outward_point(y, chine_z, side) for side in (1, -1)}
        assert None not in chines.values(), f"no chine points at station z {y:.3f}, height {chine_z:.3f}"
        decks = {side: self.deck(skin, y, side) for side in (1, -1)}
        edges, steps = {}, {}
        for side, (x, z) in decks.items():
            # The ring steps in under the deck, and under the wall where the wall runs on below it.
            under = z - skin.inset - MARCH_STEP
            while under > z - DECK_DEPTH:
                found = skin.hit((0, y, under), (side, 0, 0))
                if found is not None and abs(found[0].x) > x + skin.inset:
                    break
                under -= MARCH_STEP
            edges[side] = skin.outward_point(y, under, side)
            steps[side] = skin.clear_point(Vector((side * x, y, under)), Vector((-side, 0, 0)), x)
            assert edges[side] is not None and steps[side] is not None and abs(edges[side].x) > abs(steps[side].x), \
                f"no space under the side deck at station z {y:.3f} on side {side}"
        under = min(edge.z for edge in edges.values())
        high_deck = max(z for _, z in decks.values())
        hull, wall = [], []
        for k, height in enumerate(self.levels):
            if chine_z + self.chine_rise <= height < under - MARCH_STEP:
                points = {side: skin.outward_point(y, height, side) for side in (1, -1)}
                if None not in points.values():
                    hull.append((k, points))
            elif high_deck + skin.inset <= height < self.lid:
                points = {side: skin.outward_point(y, height, side) for side in (1, -1)}
                if all(point is not None and abs(abs(point.x) - decks[side][0] + skin.inset) < WALL_REACH
                       for side, point in points.items()):
                    wall.append((k, points))
        lids = {side: Vector(((wall[-1][1] if wall else steps)[side].x, y, self.lid)) for side in (1, -1)}
        keys = {1: (self.starboard_chine, self.starboard, self.starboard_deck, self.starboard_step, self.starboard_wall, self.starboard_lid),
                -1: (self.port_chine, self.port, self.port_deck, self.port_step, self.port_wall, self.port_lid)}
        points = [(self.keel, keel)]
        for side in (1, -1):
            # Each side keeps its own points: the caps are clipped into triangles, not paired across.
            chine_key, hull_keys, deck_key, step_key, wall_keys, lid_key = keys[side]
            kept_hull = kept_points([chines[side]] + [p[side] for _, p in hull] + [edges[side]], STRAIGHT_TOLERANCE)
            kept_wall = kept_points([steps[side]] + [p[side] for _, p in wall] + [lids[side]], STRAIGHT_TOLERANCE)
            points += [(chine_key, chines[side])] + [(hull_keys[k], p[side]) for i, (k, p) in enumerate(hull) if i + 1 in kept_hull]
            points += [(deck_key, edges[side]), (step_key, steps[side])]
            points += [(wall_keys[k], p[side]) for i, (k, p) in enumerate(wall) if i + 1 in kept_wall] + [(lid_key, lids[side])]
        points.sort(key=lambda item: item[0])
        return points, " ".join(f"{name} deck {decks[side][1]:.3f} wall {decks[side][0]:.3f} under {edges[side].z:.3f}"
                                for side, name in ((1, "starboard"), (-1, "port")))

    def ring(self, skin, y):
        """(key, point) of every point of the ring at station y, in key order, and the height of its
        highest level, which gives the lid its breadth and has no points of its own."""
        keel = skin.keel_point(y)
        assert keel is not None, f"no keel point at station z {y:.3f}"
        chine_z = keel.z + self.chine_rise
        starboard_chine, port_chine = skin.side_point(y, chine_z, 1), skin.side_point(y, chine_z, -1)
        assert starboard_chine is not None and port_chine is not None, f"no chine points at station z {y:.3f}, height {chine_z:.3f}"
        sides = []
        for k, height in enumerate(self.levels):
            if height < chine_z + self.chine_rise:
                continue
            starboard, port = skin.side_point(y, height, 1), skin.side_point(y, height, -1)
            if starboard is not None and port is not None:
                sides.append((k, starboard, port))
        top_k, top_starboard, top_port = sides.pop() if sides else (None, starboard_chine, port_chine)
        starboard_lid = Vector((top_starboard.x, y, self.lid))
        port_lid = Vector((top_port.x, y, self.lid))
        kept = (kept_points([starboard_chine] + [s for _, s, _ in sides] + [starboard_lid], STRAIGHT_TOLERANCE)
                | kept_points([port_chine] + [p for _, _, p in sides] + [port_lid], STRAIGHT_TOLERANCE))
        sides = [side for i, side in enumerate(sides) if i + 1 in kept]
        points = [(self.keel, keel), (self.starboard_chine, starboard_chine)]
        points += [(self.starboard[k], starboard) for k, starboard, _ in sides]
        points += [(self.starboard_lid, starboard_lid), (self.port_lid, port_lid)]
        points += [(self.port[k], port) for k, _, port in reversed(sides)]
        points.append((self.port_chine, port_chine))
        return points, chine_z if top_k is None else self.levels[top_k]

    def transom_ring(self, skin):
        """The first station's ring moved aft onto the transom: each point to the transom's inset y at
        its own height, the lid's edge to the transom's at the highest level."""
        points, top_z = self.ring(skin, self.stations[0])
        moved = []
        for key, point in points:
            y = skin.transom_y(top_z if key in (self.starboard_lid, self.port_lid) else point.z)
            assert y is not None, f"no transom astern of the ring point at height {point.z:.3f}"
            assert y <= point.y, f"the transom at height {point.z:.3f} lies forward of the first station"
            moved.append((key, Vector((point.x, y, point.z))))
        return moved


def kept_points(chain, tolerance):
    """Indices of the points of a chain that stay when every point within tolerance of the straight
    line between its kept neighbours is dropped, by Douglas-Peucker; both ends always stay."""
    keep = {0, len(chain) - 1}
    spans = [(0, len(chain) - 1)]
    while spans:
        first, last = spans.pop()
        a, b = chain[first], chain[last]
        worst, worst_index = 0.0, None
        for i in range(first + 1, last):
            t = min(max((chain[i] - a).dot(b - a) / (b - a).length_squared, 0.0), 1.0)
            off = (a + (b - a) * t - chain[i]).length
            if off > worst:
                worst, worst_index = off, i
        if worst_index is not None and worst > tolerance:
            keep.add(worst_index)
            spans += [(first, worst_index), (worst_index, last)]
    return keep


def split_quad(skin, verts, a, b, c, d):
    """The quad a b c d as two triangles, split along the diagonal whose midpoint lies further from the skin."""
    if skin.distance((verts[a] + verts[c]) / 2) >= skin.distance((verts[b] + verts[d]) / 2):
        return [(a, b, c), (a, c, d)]
    return [(a, b, d), (b, c, d)]


def ear_clip(flat):
    """Index triples triangulating a simple counter-clockwise polygon of 2D points, clipping at each step
    the ear whose smallest angle is largest, so that no triangle is a sliver along a straight run."""
    def turn(o, a, b):
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x)

    remaining = list(range(len(flat)))
    triangles = []
    while len(remaining) > 3:
        best = None
        for i, b in enumerate(remaining):
            a, c = remaining[i - 1], remaining[(i + 1) % len(remaining)]
            if turn(flat[a], flat[b], flat[c]) <= 1e-9:
                continue
            if any(turn(flat[a], flat[b], flat[p]) >= 0 and turn(flat[b], flat[c], flat[p]) >= 0 and turn(flat[c], flat[a], flat[p]) >= 0
                   for p in remaining if p not in (a, b, c)):
                continue
            smallest = min((flat[q] - flat[p]).angle(flat[r] - flat[p]) for p, q, r in ((a, b, c), (b, c, a), (c, a, b)))
            if best is None or smallest > best[0]:
                best = (smallest, i)
        assert best is not None, "a cap of the eraser has no ear to clip"
        i = best[1]
        triangles.append((remaining[i - 1], remaining[i], remaining[(i + 1) % len(remaining)]))
        del remaining[i]
    return triangles + [tuple(remaining)]


def stepped_cap(verts, indices, aft):
    """Triangles of a stepped ring's flat cap, turned into the eraser."""
    polygon = [index for _, index in indices]
    cap = []
    for a, b, c in ear_clip([Vector((verts[i].x, verts[i].z)) for i in polygon]):
        triangle = (polygon[a], polygon[b], polygon[c])
        normal = (verts[triangle[1]] - verts[triangle[0]]).cross(verts[triangle[2]] - verts[triangle[0]])
        cap.append(triangle if (normal.y > 0) == aft else tuple(reversed(triangle)))
    return cap


def build_eraser(skin, rings):
    """Vertices and triangles of the eraser, each ring's y range and its steps, lofted through the
    transom ring, or the first station's ring, and every station's ring and capped at both ends."""
    verts, tris, spans = [], [], []
    ring_indices = []
    ring = rings.stepped_ring if rings.stepped else rings.ring
    for y in rings.stations:
        if y == rings.stations[0] and rings.aft_transom:
            points, described = rings.transom_ring(skin), None
        else:
            points, described = ring(skin, y)
        if not rings.stepped:
            described = None
        indices = []
        for key, point in points:
            indices.append((key, len(verts)))
            verts.append(point)
        ring_indices.append(indices)
        spans.append((min(p.y for _, p in points), max(p.y for _, p in points), len(points), described))
    for a, b in zip(ring_indices, ring_indices[1:]):
        a, b = a + [(rings.end, a[0][1])], b + [(rings.end, b[0][1])]
        i = j = 0
        while i < len(a) - 1 or j < len(b) - 1:
            next_a = a[i + 1][0] if i < len(a) - 1 else math.inf
            next_b = b[j + 1][0] if j < len(b) - 1 else math.inf
            if next_a == next_b:
                tris += split_quad(skin, verts, a[i][1], a[i + 1][1], b[j + 1][1], b[j][1])
                i, j = i + 1, j + 1
            elif next_a < next_b:
                tris.append((a[i][1], a[i + 1][1], b[j][1]))
                i += 1
            else:
                tris.append((a[i][1], b[j + 1][1], b[j][1]))
                j += 1
    for indices, aft in ((ring_indices[0], True), (ring_indices[-1], False)):
        if rings.stepped:
            tris += stepped_cap(verts, indices, aft)
            continue
        index = dict(indices)
        starboard = [index[rings.starboard_chine]] + [index[k] for k in rings.starboard if k in index] + [index[rings.starboard_lid]]
        port = [index[rings.port_chine]] + [index[k] for k in rings.port if k in index] + [index[rings.port_lid]]
        cap = [(index[rings.port_chine], index[rings.keel], index[rings.starboard_chine])]
        for k in range(len(starboard) - 1):
            cap += split_quad(skin, verts, starboard[k], starboard[k + 1], port[k + 1], port[k])
        tris += [tuple(reversed(t)) for t in cap] if aft else cap
    return verts, tris, spans


def triangle_area(a, b, c):
    return (b - a).cross(c - a).length / 2


def ray_hits(tree, origin, direction):
    """How many faces of a closed mesh a ray crosses."""
    count, t = 0, 0.0
    while True:
        location, _, _, distance = tree.ray_cast(origin + direction * t, direction)
        if location is None:
            return count
        count += 1
        t += distance + 1e-5


def check_mesh(verts, tris):
    """Asserts the module docstring's mesh checks and prints the eraser's size and bounds."""
    directed = collections.Counter((t[k], t[(k + 1) % 3]) for t in tris for k in range(3))
    unpaired = [(a, b) for (a, b), n in directed.items() if n != 1 or directed.get((b, a)) != 1]
    assert not unpaired, f"the eraser is open or not consistently wound at edges {[(tuple(verts[a]), tuple(verts[b])) for a, b in unpaired[:4]]}"
    edges = {tuple(sorted(e)) for e in directed}
    used = {v for t in tris for v in t}
    euler = len(used) - len(edges) + len(tris)
    assert euler == 2, f"the eraser's Euler characteristic is {euler}, not 2"
    volume = sum(verts[a].dot(verts[b].cross(verts[c])) for a, b, c in tris) / 6
    assert volume < 0, f"the eraser's faces turn outward, signed volume {volume:.3f}"
    assert len({frozenset(t) for t in tris}) == len(tris), "the eraser repeats a face"
    shortest = min((verts[a] - verts[b]).length for a, b in edges)
    smallest = min(triangle_area(verts[a], verts[b], verts[c]) for a, b, c in tris)
    sharpest = min(math.degrees((verts[t[(k + 1) % 3]] - verts[t[k]]).angle(verts[t[(k + 2) % 3]] - verts[t[k]])) for t in tris for k in range(3))
    assert shortest >= MIN_EDGE, f"the eraser has an edge of {shortest * 1000:.1f} mm"
    assert smallest >= MIN_AREA, f"the eraser has a face of {smallest:.2e} m2"
    tree = BVHTree.FromPolygons(verts, tris)
    crossing = [(i, j) for i, j in tree.overlap(tree) if i < j and not set(tris[i]) & set(tris[j])]
    assert not crossing, f"the eraser intersects itself at faces {crossing[:5]}"
    # A face turned inward sends a ray along its normal through the volume, out across an odd number of faces.
    # A ray that grazes a face edge-on can count it twice, so a face is outward only when every jitter says so.
    jitters = (Vector((1.3e-3, 0.7e-3, 0.9e-3)), Vector((-0.8e-3, 1.1e-3, -1.4e-3)), Vector((0.6e-3, -1.5e-3, 1.2e-3)))
    outward = 0
    for a, b, c in tris:
        centre = (verts[a] + verts[b] + verts[c]) / 3
        face_normal = (verts[b] - verts[a]).cross(verts[c] - verts[a]).normalized()
        for jitter in jitters:
            normal = (face_normal + jitter).normalized()
            if ray_hits(tree, centre + normal * 1e-4, normal) % 2 == 1 and ray_hits(tree, centre - normal * 1e-4, -normal) % 2 == 0:
                break
        else:
            outward += 1
    assert outward == 0, f"{outward} faces of the eraser turn outward"
    low = [min(to_enfusion(verts[v])[k] for v in used) for k in range(3)]
    high = [max(to_enfusion(verts[v])[k] for v in used) for k in range(3)]
    print(f"ERASER {len(tris)} triangles, {len(used)} vertices, {len(edges)} edges, Euler {euler}, every edge on two faces, "
          f"signed volume {volume:.3f} m3, all {len(tris)} faces inward by ray parity, no self-intersection")
    print(f"ERASER shortest edge {shortest * 1000:.1f} mm, smallest face {smallest * 1e4:.2f} cm2, sharpest angle {sharpest:.2f} deg")
    print(f"BOUNDS Enfusion x {low[0]:+.3f}..{high[0]:+.3f} y {low[1]:+.3f}..{high[1]:+.3f} z {low[2]:+.3f}..{high[2]:+.3f}")
    return tree


def frange(start, stop, step):
    count = int(math.floor((stop - start) / step + 1e-9)) + 1
    return [start + i * step for i in range(count)]


class Survey:
    """Rays cast from outside at the skin and at the eraser: along each, how far inside the skin the
    eraser lies (gap) and the eraser point's distance from the skin (clearance), negative outside. A ray
    that grazes a face far from its hit gives a large gap, which the 95th percentile leaves out."""

    def __init__(self, name, skin, eraser, openings=()):
        self.name, self.skin, self.eraser, self.openings = name, skin, eraser, openings
        self.samples = []
        self.eraser_only = []
        self.skin_only = 0
        self.through = 0

    def cast(self, origin, direction, label, height):
        origin, direction = Vector(origin), Vector(direction)
        on_skin = self.skin.hit(origin, direction)
        on_eraser, _, _, _ = self.eraser.ray_cast(origin, direction)
        if on_eraser is None:
            self.skin_only += on_skin is not None
            return
        if through_opening(origin, on_eraser, self.openings):
            self.through += 1
            return
        if on_skin is None:
            self.eraser_only.append(label)
            return
        gap = (on_eraser - on_skin[0]).dot(direction)
        clearance = math.copysign(self.skin.distance(on_eraser), gap)
        self.samples.append((gap, clearance, label, height))

    def report(self, bands=()):
        """Prints the survey, one line for all its rays and one for the rays in each band of heights,
        and asserts no part of the eraser outside the skin."""
        def line(title, samples):
            gaps = sorted(s[0] for s in samples)
            clearances = sorted(s[1] for s in samples)
            worst = min(samples, key=lambda s: s[0])
            print(f"{title}: {len(samples)} rays, inside the skin by min {gaps[0] * 100:.2f} median {statistics.median(gaps) * 100:.2f} "
                  f"p95 {gaps[int(0.95 * (len(gaps) - 1))] * 100:.2f} max {gaps[-1] * 100:.2f} cm, "
                  f"clearance min {clearances[0] * 100:.2f} median {statistics.median(clearances) * 100:.2f} cm, least at {worst[2]}")

        assert self.samples, f"the {self.name} survey met the eraser nowhere"
        line(f"SURVEY {self.name}", self.samples)
        for low, high in bands:
            banded = [s for s in self.samples if low <= s[3] < high]
            if banded:
                line(f"  heights {low:.2f}..{high:.2f}", banded)
        through = f", {self.through} reached it through an opening" if self.openings else ""
        print(f"  {self.name}: {self.skin_only} rays met the skin and not the eraser, {len(self.eraser_only)} the eraser and not the skin{through}")
        assert not self.eraser_only, f"the eraser lies outside the skin along {self.name} rays {self.eraser_only[:5]}"
        worst = min(self.samples, key=lambda s: s[0])
        assert worst[0] > 0 and min(s[1] for s in self.samples) > 0, f"the eraser lies outside the skin along the {self.name} ray {worst[2]}"


def through_opening(origin, end, openings):
    """Whether the segment from origin to end crosses one of the openings, each a (low, high) box."""
    for low, high in openings:
        near, far = 0.0, 1.0
        for k in range(3):
            span = end[k] - origin[k]
            if abs(span) < 1e-12:
                if not low[k] <= origin[k] <= high[k]:
                    break
                continue
            a, b = (low[k] - origin[k]) / span, (high[k] - origin[k]) / span
            near, far = max(near, min(a, b)), min(far, max(a, b))
            if near > far:
                break
        else:
            return True
    return False


def survey(skin, eraser, survey_top, openings=(), from_above=False):
    """The side, bottom, transom and bow surveys, up to survey_top, and from_above the top survey; each
    asserts the eraser inside, leaving out rays that reach it through the openings."""
    ys = frange(skin.low.y + SURVEY_STEP / 2, skin.high.y, SURVEY_STEP)
    zs = frange(skin.low.z, survey_top, SURVEY_HEIGHT_STEP)
    xs = frange(skin.low.x + SURVEY_STEP / 2, skin.high.x, SURVEY_STEP)
    if from_above:
        top = Survey("top", skin, eraser, openings)
        for y in ys:
            for x in xs:
                top.cast((x, y, skin.high.z + 1), (0, 0, -1), f"Enfusion z {y:+.2f} x {x:+.2f}", None)
        top.report()
    sides = Survey("sides", skin, eraser, openings)
    for y in ys:
        for z in zs:
            for side in (1, -1):
                sides.cast((side * skin.reach, y, z), (-side, 0, 0), f"Enfusion z {y:+.2f} y {z:.2f} {'starboard' if side > 0 else 'port'}", z)
    sides.report([(min(skin.low.z, 0.0), 0.1), (0.1, 0.3), (0.3, 0.5), (0.5, survey_top + 1e-6)])
    bottom = Survey("bottom", skin, eraser, openings)
    for y in ys:
        for x in xs:
            bottom.cast((x, y, skin.low.z - 1), (0, 0, 1), f"Enfusion z {y:+.2f} x {x:+.2f}", None)
    bottom.report()
    ends = [Survey("transom", skin, eraser, openings), Survey("bow", skin, eraser, openings)]
    for x in xs:
        for z in zs:
            ends[0].cast((x, skin.low.y - 1, z), (0, 1, 0), f"Enfusion x {x:+.2f} y {z:.2f}", z)
            ends[1].cast((x, skin.high.y + 1, z), (0, -1, 0), f"Enfusion x {x:+.2f} y {z:.2f}", z)
    for end in ends:
        end.report()


def write_xob_meta(meta_path, resource_name, common_id):
    """A .meta that fixes the model's GUID before its first export, with the common import settings
    Workbench asks for."""
    lines = ["MetaFileClass {", f' Name "{resource_name}"', " Configurations {", "  FBXResourceClass PC {",
             f'   Common TXOCommonClass "{{{common_id}}}" : "{MESH_COMMON}" {{', "   }", "  }"]
    for platform in PLATFORMS:
        lines += [f"  FBXResourceClass {platform} : PC {{", "  }"]
    lines += [" }", "}"]
    meta_path.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")


def drive_paths(fbx_path):
    """Every string of a binary FBX that is an absolute path on a drive letter."""
    data = open(fbx_path, 'rb').read()
    found = []
    for match in DRIVE_PATH_STRING.finditer(data):
        size = struct.unpack('<I', match.group(1))[0]
        raw = data[match.start() + 5:match.start() + 5 + size]
        try:
            text = raw.decode('utf-8')
        except UnicodeDecodeError:
            continue
        if len(raw) == size and text.isprintable():
            found.append(text)
    return found


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    config_path = pathlib.Path(args[0]).resolve()
    config = json.load(open(config_path, encoding='utf-8'))
    visual, erase = config.get("visual", {}), config["water_erase"]
    addon = owning_addon(config, config_path)
    default = addon / erase["output"] if "output" in erase else addon / visual["folder"] / f"{visual['model']}_WaterErase.fbx"
    fbx = pathlib.Path(args[2]).resolve() if len(args) > 2 and not args[2].startswith('--') else default
    blend = args[args.index('--blend') + 1] if '--blend' in args else None
    port = int(args[args.index('--port') + 1]) if '--port' in args else None
    export = '--export' in args

    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    model = pathlib.Path(args[1])
    sources = [(model, erase.get("mesh"))]
    if "collision_mesh" in erase:
        sources.append((model.with_name(config["collision"]["model"] + ".fbx"), erase["collision_mesh"]))
    hulls = []
    for path, name in sources:
        before = set(bpy.data.objects)
        bpy.ops.import_scene.fbx(filepath=str(path))
        matches = [obj for obj in bpy.data.objects if obj not in before and obj.type == "MESH"
                   and (name is None or obj.name == name)]
        if len(matches) != 1:
            raise ValueError(f"Expected one {name or 'mesh'} in {path}, found {len(matches)}")
        hulls.append(matches[0])
    for obj in list(bpy.data.objects):
        if obj not in hulls:
            bpy.data.objects.remove(obj, do_unlink=True)
    for obj in hulls:
        obj.select_set(True)
    hull = hulls[0]
    bpy.context.view_layer.objects.active = hull
    if len(hulls) > 1:
        bpy.ops.object.join()
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    hull.data.transform(Matrix.Scale(visual.get("scale", 1.0), 4))
    if "lower_materials" in visual:
        from blender_import_model import lower_material_vertices

        lower_material_vertices(hull, visual["lower_materials"])
    skin_materials = set(erase["skin_materials"])
    names = [slot.material.name if slot.material else None for slot in hull.material_slots]
    assert skin_materials <= set(names), f"the model has no materials {sorted(skin_materials - set(names))}"
    skin = Skin([v.co.copy() for v in hull.data.vertices],
                [tuple(p.vertices) for p in hull.data.polygons if names[p.material_index] in skin_materials], erase["inset"])
    hull_mesh = hull.data
    bpy.data.objects.remove(hull, do_unlink=True)
    bpy.data.meshes.remove(hull_mesh)

    rings = Rings(erase)
    verts, tris, spans = build_eraser(skin, rings)
    for low, high, count, described in spans:
        print(f"RING Enfusion z {low:+.3f}..{high:+.3f}: {count} points" + (f", {described}" if described else ""))

    mesh = bpy.data.meshes.new(f"{fbx.stem}_LOD0")
    mesh.from_pydata(verts, [], tris)
    assert not mesh.validate(verbose=True), "Blender changed the eraser mesh on validation"
    for polygon in mesh.polygons:
        polygon.use_smooth = False
    uv = mesh.uv_layers.new(name="UVMap")
    size = max(skin.high[k] - skin.low[k] for k in range(3))
    for polygon in mesh.polygons:
        axis = max(range(3), key=lambda k: abs(polygon.normal[k]))
        plane = [k for k in range(3) if k != axis]
        for loop in polygon.loop_indices:
            co = mesh.vertices[mesh.loops[loop].vertex_index].co
            uv.data[loop].uv = ((co[plane[0]] - skin.low[plane[0]]) / size, (co[plane[1]] - skin.low[plane[1]]) / size)
    resource = erase["material"]
    material = bpy.data.materials.new(f"{pathlib.PurePosixPath(resource.split('}')[1]).stem}_{resource[1:17]}")
    if not material.node_tree:
        material.use_nodes = True
    if hasattr(material, "ebt_resource_name"):
        material.ebt_resource_name = resource
        material.ebt_enfusion_shader_type = "MatWaterErase"
    print(f"MATERIAL {material.name} bound to {resource}" if hasattr(material, "ebt_resource_name") else
          f"MATERIAL {material.name}; Enfusion Blender Tools is not loaded, so it is not bound to {resource}")
    mesh.materials.append(material)
    eraser = bpy.data.objects.new(mesh.name, mesh)
    bpy.context.scene.collection.objects.link(eraser)

    built_verts = [v.co.copy() for v in mesh.vertices]
    built_tris = [tuple(p.vertices) for p in mesh.polygons]
    assert len(mesh.uv_layers) == 1 and len(mesh.materials) == 1 and not any(p.use_smooth for p in mesh.polygons)
    tree = check_mesh(built_verts, built_tris)
    openings = [(Vector(to_enfusion(o["min"])), Vector(to_enfusion(o["max"]))) for o in erase.get("openings", [])]
    survey(skin, tree, erase["survey_top"], openings, rings.stepped)

    eraser.select_set(True)
    bpy.context.view_layer.objects.active = eraser
    if export:
        assert hasattr(material, "ebt_resource_name"), "the export needs Enfusion Blender Tools loaded in Blender"
        if port:
            bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = port
        xob_meta = fbx.with_suffix(".xob.meta")
        if not xob_meta.exists():
            write_xob_meta(xob_meta, f"{{{erase['guid']}}}{fbx.with_suffix('.xob').relative_to(addon).as_posix()}", erase["common_id"])
        result = bpy.ops.ebt.export_fbx(filepath=str(fbx), use_selection=False, validation_level='CRITICAL',
                                        update_surface_materials=False, force_guid_usage=False,
                                        export_as_single_simple_collider=False, global_scale=1.0)
        print("EXPORT", result, fbx)
        assert result == {"FINISHED"}, f"the export of {fbx} did not finish; the Workbench on the port must have the boat's add-on loaded"
        local = drive_paths(str(fbx))
        assert not local, f"{fbx} records local paths {local}"
    if blend:
        bpy.ops.wm.save_as_mainfile(filepath=blend)


if __name__ == "__main__":
    main()
