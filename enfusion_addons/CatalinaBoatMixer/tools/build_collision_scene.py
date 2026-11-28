"""Build and check a boat collision scene; optionally export through Enfusion Blender Tools.

    blender --background --python build_collision_scene.py -- <boat.json> <colliders.json> <out.fbx> <out.blend> [--model <model.fbx>] [--export] [--port 5775]
    python build_collision_scene.py <boat.json> <colliders.json> --check

The collision section owns levelling, the convex colliders (keel stretches, or a shell that follows
the hull) and bounds. The input JSON supplies the collision geometry. --check validates that geometry
without Blender or Workbench.
Enfusion (X, Y up, Z forward) maps to Blender (X, Z, Y).

Helm geometry and bones use the scaled source model supplied by --model. Visual exports
must omit parts carried by the collision skeleton or separate motor slots.

Export requires the owning add-on open in Workbench with Net API enabled. Export the FBX
before saving the blend to avoid local paths. Material names must resolve existing emats;
the exporter rejects created or changed emats. See ../docs/authoring.md.
"""
import itertools
import json
import math
import os
import pathlib
import re
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from cbm_resources import owning_addon

# Near the bone length of Bohemia's sample car.
HELM_BONE_LENGTH = 0.1
KEEL_POINTS_PER_STATION = 8
# Section points are snapped to this grid, so nearly flat stretches of hull become exactly flat and
# the hull's faces can be found with a tolerance of rounding error only.
KEEL_GRID = 0.01
# Workbench welds nearby vertices of a collider and then finds it open, so no two keel points are
# closer than this.
KEEL_MIN_POINT_SPACING = 0.25
CONVEX_TOLERANCE = 1e-5
# A face whose normal is within about 18 degrees of vertical, either way round, is floor.
FLOOR_UP = 0.95
# A rounded chine's facets turn at most this far each, and its points keep this far from any other
# point of the piece; base-game convex colliders keep vertices much closer than point_spacing.
CHINE_FACET_TURN = math.radians(30)
CHINE_SPACING = 0.08
# An outline that turns less than this at a vertex runs straight on through it.
STRAIGHT_TURN = math.radians(5)
# A curved bow's facets turn at most this far each.
BOW_FACET_TURN = math.radians(10)
# A piece of a simplified collider becomes its convex hull when the hull stays this close to the collider,
# so the hull closes no gap a person fits through.
SIMPLIFY_HULL_REACH = 0.25
# Neighbouring faces of a piece that keeps its shape merge into one when they turn less than this.
SIMPLIFY_FLAT_TURN = math.radians(0.05)
# The same for the convex hulls, whose near-flat faces come out as slivers.
SIMPLIFY_HULL_TURN = math.radians(5)
# A triangle of a simplified collider lower than this is dissolved.
SIMPLIFY_SLIVER = 0.001
# The furthest the surface of a piece that keeps its shape may move.
SIMPLIFY_TOLERANCE = 0.01
# A binary FBX string, a type byte and a u32 length before its text, that starts with a drive letter.
DRIVE_PATH_STRING = re.compile(rb"S(.{4})[A-Za-z]:[\\/]", re.DOTALL)


def to_blender(p):
    return (p[0], p[2], p[1])


to_enfusion = to_blender


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def minus(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def norm(a):
    return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


class Levelling:
    """The rotation that levels a source hull modelled with its keel sloping: bow-down by the
    angle of slope, the rise per metre toward the bow that levelling removes, about pivot, the
    model-frame point it turns about."""

    def __init__(self, slope, pivot):
        self.slope = slope
        self.pivot = tuple(pivot)
        angle = math.atan(slope)
        self.cos, self.sin = math.cos(angle), math.sin(angle)

    @classmethod
    def from_collision(cls, collision):
        return cls(collision.get("level_slope", 0.0), collision.get("level_pivot", (0.0, 0.0, 0.0)))

    def point(self, p):
        """Rotates a model-frame point bow-down about the pivot."""
        y, z = p[1] - self.pivot[1], p[2] - self.pivot[2]
        return (p[0], self.pivot[1] + y * self.cos - z * self.sin, self.pivot[2] + y * self.sin + z * self.cos)

    def direction(self, d):
        """Rotates a model-frame direction bow-down."""
        return (d[0], d[1] * self.cos - d[2] * self.sin, d[1] * self.sin + d[2] * self.cos)

    def blender_matrix(self):
        """The levelling as a 4x4 matrix in Blender's frame, for a mesh levelled in Blender: Blender's
        x axis is Enfusion's, and its y and z are Enfusion's z and y, so the rotation runs the other
        way about it."""
        from mathutils import Matrix, Vector

        pivot = Matrix.Translation(to_blender(self.pivot))
        matrix = pivot @ Matrix.Rotation(-math.atan(self.slope), 4, 'X') @ pivot.inverted()
        probe = (0.3, 1.7, -2.9)
        # mathutils computes in single precision.
        assert (matrix @ Vector(to_blender(probe)) - Vector(to_blender(self.point(probe)))).length < 1e-5
        return matrix


class TriangleMesh:
    """A collider's vertices as model-frame tuples and its triangles as vertex index triples, cut
    into sections at constant z."""

    def __init__(self, verts, tris):
        self.verts = verts
        self.tris = tris
        zs = [v[2] for v in verts]
        self.z_spans = [(min(zs[a], zs[b], zs[c]), max(zs[a], zs[b], zs[c])) for a, b, c in tris]

    def section(self, z):
        """The section by the plane at z: an (x, y) segment for each triangle with exactly two
        edges crossing the plane."""
        segments = []
        for tri, (low, high) in zip(self.tris, self.z_spans):
            if not low <= z <= high:
                continue
            ends = []
            for p, q in ((tri[0], tri[1]), (tri[1], tri[2]), (tri[2], tri[0])):
                p, q = self.verts[p], self.verts[q]
                dz = q[2] - p[2]
                if dz == 0:
                    continue
                t = (z - p[2]) / dz
                if 0 <= t <= 1:
                    ends.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
            if len(ends) == 2:
                segments.append(ends)
        return segments

    def section_below(self, z, y_top):
        """(x, y) points of the section at z, kept at or below y_top: the ends of every section
        segment below it, and the point where a segment crosses it."""
        points = []
        for (x0, y0), (x1, y1) in self.section(z):
            if y0 <= y_top:
                points.append((x0, y0))
            if y1 <= y_top:
                points.append((x1, y1))
            if (y0 <= y_top) != (y1 <= y_top):
                points.append((x0 + (y_top - y0) / (y1 - y0) * (x1 - x0), y_top))
        return points


def hull_2d(points):
    """Convex hull of (x, y) points, counter-clockwise, by the monotone chain."""
    pts = sorted(set(map(tuple, points)))
    if len(pts) < 3:
        return pts

    def turn(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and turn(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and turn(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def clip_above(outline, y_min):
    """The part of a convex (x, y) outline at or above y_min, with the cut's two ends on y_min."""
    clipped = []
    for p, q in zip(outline, outline[1:] + outline[:1]):
        if p[1] >= y_min:
            clipped.append(p)
        if (p[1] >= y_min) != (q[1] >= y_min):
            t = (y_min - p[1]) / (q[1] - p[1])
            clipped.append((p[0] + t * (q[0] - p[0]), y_min))
    return clipped


def clip_polygon(polygon, a, b, c):
    """The part of a convex polygon where a x + b y <= c. Each vertex is (point, kind, own): own says
    the edge to the next vertex is the polygon's own rather than an earlier cut's. A vertex the cut
    makes is of kind "edge" on an own edge and "cut" on a cut; the polygon's own vertices keep theirs."""
    clipped = []
    for (p, kind, own), (q, _, _) in zip(polygon, polygon[1:] + polygon[:1]):
        fp, fq = a * p[0] + b * p[1] - c, a * q[0] + b * q[1] - c
        if (fp <= 0) != (fq <= 0):
            t = fp / (fp - fq)
            crossing = (p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]))
        if fp <= 0:
            clipped.append((p, kind, own))
            if fq > 0:
                clipped.append((crossing, "edge" if own else "cut", False))
        elif fq <= 0:
            clipped.append((crossing, "edge" if own else "cut", own))
    return clipped


def above(z_a, y_a, z_b, y_b):
    """(normal, offset) of the half-space above the line through (z_a, y_a) and (z_b, y_b) in a side view."""
    rise = (y_b - y_a) / (z_b - z_a)
    length = math.hypot(1.0, rise)
    return (0.0, -1.0 / length, rise / length), (rise * z_a - y_a) / length


def without_points_between(points):
    """Drops every point lying on the straight segment between two others. Such a point adds
    nothing to the hull but lands in the middle of a face edge, and Workbench then finds the
    collider open."""
    keep = []
    for i, p in enumerate(points):
        rel = [minus(q, p) for k, q in enumerate(points) if k != i]
        lengths = [norm(r) for r in rel]
        if not any(dot(rel[a], rel[b]) < 0 and norm(cross(rel[a], rel[b])) <= 1e-6 * (lengths[a] * lengths[b])
                   for a, b in itertools.combinations(range(len(rel)), 2)):
            keep.append(points[i])
    return keep


def convex_hull_faces(points):
    """Faces of the convex hull of points, as point indices counter-clockwise seen from outside.
    Every plane through three points with no point more than CONVEX_TOLERANCE outside it is a face
    plane; the points on it are joined into one polygon by their 2D hull. A point set of a few
    hundred is quick, and unlike an incremental hull this never leaves a face turned inward where
    many points share a plane, as they do on the flat bottom."""
    pts = [tuple(map(float, p)) for p in points]
    n = len(pts)
    # Every eighth point first, so most planes find points on both sides within a few of them.
    spread = [pts[k] for k in sorted(range(n), key=lambda k: (k % 8, k))]
    planes = {}
    for i in range(n - 2):
        pi = pts[i]
        for j in range(i + 1, n - 1):
            a = minus(pts[j], pi)
            for k in range(j + 1, n):
                normal = cross(a, minus(pts[k], pi))
                length = norm(normal)
                if length <= 1e-6:
                    continue
                normal = (normal[0] / length, normal[1] / length, normal[2] / length)
                offset = dot(normal, pi)
                outside = inside = False
                for p in spread:
                    side = dot(p, normal) - offset
                    if side > CONVEX_TOLERANCE:
                        outside = True
                    elif side < -CONVEX_TOLERANCE:
                        inside = True
                    if outside and inside:
                        break
                if outside and inside:
                    continue
                on_plane = frozenset(m for m, p in enumerate(pts) if abs(dot(p, normal) - offset) <= CONVEX_TOLERANCE)
                if outside:
                    normal, offset = (-normal[0], -normal[1], -normal[2]), -offset
                planes.setdefault(on_plane, (normal, offset))
    faces = []
    seen = set()
    for on_plane, (normal, offset) in planes.items():
        axis_u = cross(normal, (0.0, 0.0, 1.0) if abs(normal[2]) < 0.9 else (1.0, 0.0, 0.0))
        length = norm(axis_u)
        axis_u = (axis_u[0] / length, axis_u[1] / length, axis_u[2] / length)
        axis_v = cross(normal, axis_u)
        flat = {(round(dot(pts[k], axis_u), 6), round(dot(pts[k], axis_v), 6)): k for k in sorted(on_plane)}
        ring = [flat[q] for q in hull_2d(list(flat))]
        if len(ring) >= 3 and frozenset(ring) not in seen:
            seen.add(frozenset(ring))
            faces.append(ring)
    # A corner of one face can lie on an edge of its neighbour; put every such point into the edge
    # too, so neighbouring faces share their edges and the collider is closed.
    corners = sorted({k for ring in faces for k in ring})
    for f, ring in enumerate(faces):
        closed = []
        for a, b in zip(ring, ring[1:] + ring[:1]):
            closed.append(a)
            edge = minus(pts[b], pts[a])
            length_sq = dot(edge, edge)
            on_edge = []
            for k in corners:
                if k in (a, b):
                    continue
                t = dot(minus(pts[k], pts[a]), edge) / length_sq
                if 0 < t < 1:
                    foot = (pts[a][0] + t * edge[0], pts[a][1] + t * edge[1], pts[a][2] + t * edge[2])
                    if norm(minus(foot, pts[k])) <= CONVEX_TOLERANCE:
                        on_edge.append((t, k))
            closed += [k for _, k in sorted(on_edge)]
        faces[f] = closed
    return faces


def newell_normal(loop):
    nxt = loop[1:] + loop[:1]
    normal = (sum((p[1] - q[1]) * (p[2] + q[2]) for p, q in zip(loop, nxt)),
              sum((p[2] - q[2]) * (p[0] + q[0]) for p, q in zip(loop, nxt)),
              sum((p[0] - q[0]) * (p[1] + q[1]) for p, q in zip(loop, nxt)))
    length = norm(normal)
    return (normal[0] / length, normal[1] / length, normal[2] / length)


def worst_convex_error(points, faces):
    """Largest distance of any point outside any face plane, with Newell face normals."""
    worst = 0.0
    for ring in faces:
        loop = [points[k] for k in ring]
        normal = newell_normal(loop)
        centre = tuple(sum(p[i] for p in loop) / len(loop) for i in range(3))
        worst = max(worst, max(dot(p, normal) for p in points) - dot(normal, centre))
    return worst


def is_closed(faces):
    """Whether every edge of the face rings is used once in each direction, as on a closed surface
    whose faces all turn the same way."""
    directed = {}
    for ring in faces:
        for a, b in zip(ring, ring[1:] + ring[:1]):
            directed[(a, b)] = directed.get((a, b), 0) + 1
    return all(count == 1 and directed.get((b, a)) == 1 for (a, b), count in directed.items())


def enclosed_volume(points, faces):
    """Signed volume inside the face rings, positive when they turn counter-clockwise seen from outside."""
    volume = 0.0
    for ring in faces:
        first = points[ring[0]]
        for a, b in zip(ring[1:-1], ring[2:]):
            volume += dot(first, cross(points[a], points[b]))
    return volume / 6


def convex_collider(name, points, label, note=""):
    """(name, points, faces) of the convex collider on points, checked convex, closed and turned
    outward, and reported on a label line with its extents."""
    faces = convex_hull_faces(points)
    error = worst_convex_error(points, faces)
    assert error < 0.01, f"UCX_{name} is not convex: a point lies {error:.3f} m outside a face"
    assert is_closed(faces), f"UCX_{name} is not closed: an edge is not shared by exactly two faces"
    assert enclosed_volume(points, faces) > 0, f"UCX_{name} is turned inside out"
    used = sorted({k for ring in faces for k in ring})
    ys, zs = [points[k][1] for k in used], [points[k][2] for k in used]
    print(f"{label} UCX_{name}: {len(used)} verts {len(faces)} faces, worst {error:.4f} m, "
          f"y {min(ys):.2f}..{max(ys):.2f}, z {min(zs):.2f}..{max(zs):.2f}{note}")
    return name, points, faces


class Keel:
    """The convex keel colliders the collision section of a boat config describes, built from the
    levelled hull collider."""

    def __init__(self, collision):
        # Top of the keel colliders, below anything else that collides on the hull's sides.
        self.top_y = collision["keel_top_y"]
        # Rise of the bow collider's ramp from the flat bottom to the stem, degrees above horizontal.
        self.bow_ramp_degrees = collision.get("keel_bow_ramp_degrees", 20.0)
        # Stretches of the hull along z, overlapping, each bounded by one convex keel collider, with the
        # spacing of the sections it is built from. A stretch of one constant cross-section needs only its
        # two end sections; more would put points in near-straight lines along z, which make sliver faces.
        self.segments = [(segment["name"], segment["z_min"], segment["z_max"], segment["spacing"], segment.get("bow_ramp", False),
                          self.segment_top(segment, self.top_y))
                         for segment in collision["keel_segments"]]
        self.preset = collision.get("keel_preset", "VehicleSimple")
        self.material = collision["keel_material"]

    @staticmethod
    def segment_top(segment, keel_top_y):
        """The height of a keel segment's top at z: its top_y, one height or the heights at its z_min
        and its z_max joined by a straight line, else keel_top_y."""
        top = segment.get("top_y", keel_top_y)
        low, high = (top, top) if isinstance(top, (int, float)) else top
        z_min, span = segment["z_min"], segment["z_max"] - segment["z_min"]
        return lambda z: low + (high - low) * (z - z_min) / span

    def points(self, hull, z_min, z_max, spacing, bow_ramp, top):
        """Outline points of the hull below the segment's top at stations from z_min to z_max and at
        the hull's own ends within them: each station's convex outline, thinned to
        KEEL_POINTS_PER_STATION points and its lowest point. With bow_ramp, every outline is cut off
        below the ramp that rises at the bow ramp angle to the top at the foremost point of the hull
        below it."""
        under = [v for v in hull.verts if v[1] <= top(v[2]) and z_min <= v[2] <= z_max]
        stations = {z_min + i * spacing for i in range(math.ceil((z_max + 0.01 - z_min) / spacing))}
        ramp_front = max(v[2] for v in under)
        stations |= {min(v[2] for v in under) + 0.05, ramp_front - 0.05}
        ramp_rise = math.tan(math.radians(self.bow_ramp_degrees))
        if bow_ramp:
            stations.add(ramp_front - (top(ramp_front) - min(v[1] for v in under)) / ramp_rise)
        points = []
        for z in sorted(stations):
            below = hull.section_below(z, top(z))
            if len(below) < 3:
                continue
            outline = hull_2d([(round(x * 1000.0) / 1000.0, round(y * 1000.0) / 1000.0) for x, y in below])
            if len(outline) > KEEL_POINTS_PER_STATION:
                keep = {int(i * (len(outline) / KEEL_POINTS_PER_STATION)) for i in range(KEEL_POINTS_PER_STATION)}
                lowest = min(range(len(outline)), key=lambda i: outline[i][1])
                outline = [outline[i] for i in sorted(keep | {lowest})]
            ramp_y = top(ramp_front) - (ramp_front - z) * ramp_rise if bow_ramp else -math.inf
            if ramp_y > min(p[1] for p in outline):
                outline = clip_above(outline, ramp_y)
            if len(outline) < 3:
                continue
            # Points on the ramp or on the top keep their exact height so a ramp or a sloping top stays one plane.
            points += [(round(x / KEEL_GRID) * KEEL_GRID, y if y in (ramp_y, top(z)) else round(y / KEEL_GRID) * KEEL_GRID, z)
                       for x, y in outline]
        kept = []
        for p in sorted(set(points)):
            if all(math.dist(p, q) >= KEEL_MIN_POINT_SPACING for q in kept):
                kept.append(p)
        return without_points_between(kept)

    def colliders(self, hull):
        """(name, points, faces) of every keel collider, each checked convex and closed and
        reported on a KEEL line with its extents."""
        return [convex_collider(name, self.points(hull, z_min, z_max, spacing, bow_ramp, top), "KEEL", f" of {z_min}..{z_max}")
                for name, z_min, z_max, spacing, bow_ramp, top in self.segments]


class Shell:
    """Convex colliders that cover the hull's skin from the keel to the sheer, as on any vehicle, built
    from the levelled hull collider raised by lift, so the hull sinks that far into what it rests on.
    The forefoot is curved in side view, so an obstacle at the waterline meets a slope that lifts the
    bow instead of the steep stem. A seam pushes the boat along its pieces' cut faces, so a cut across
    the hull that reaches the skin brakes the boat on whatever it scrapes; here every cut that reaches
    the skin runs level or along the hull, and neighbouring pieces overlap. One piece holds the hull
    below the floor, its chines rounded: pressed into the ground, a sharp chine is pushed out through
    the steep side beside it, sideways, where a round's facets push it up the slope. Above it,
    reaching a little under it, each side is covered by pieces whose inner
    face is one plane, fitted to the skin over a stretch of the side and set the thickness in, so each
    runs out along the skin beyond its stretch, under its neighbours, and the cockpit between them
    stays open. Solid blocks fill the decked stern and bow. The hull beyond the transom on either
    side, such as a boarding ladder, is a piece of its own, and a slab
    under a raised floor holds the bodies and dropped weapons that the walkable hull collider, which
    carries only characters and dynamic props, lets through."""

    SIDES = (("port", -1), ("starboard", 1))

    def __init__(self, collision):
        shell = collision["shell"]
        # The sheer: sections are cut here, and the open top between the two sheers is left out.
        self.top_y = shell["top_y"]
        # The top of the bottom piece, at or under the cockpit floor, and the blocks' default bottom.
        self.floor_y = shell["floor_y"]
        # How far the pieces sit above the hull; every height here is the boat's, not the raised hull's.
        self.lift = shell["lift"]
        # The radius the bottom piece's chines are rounded to.
        self.chine_radius = shell["chine_radius"]
        # The forefoot's curve in side view, from the keel at from_z up to the stem at to_y.
        self.bow_curve = shell["bow_curve"]
        # The least distance between a piece's points.
        self.spacing = shell["point_spacing"]
        # How far the side pieces reach in from the skin, and below floor_y under the bottom piece.
        self.thickness = shell["thickness"]
        self.overlap = shell["overlap"]
        assert self.thickness >= self.spacing, "a thinner side puts its points closer than point_spacing"
        # The sections the pieces are built from, from the transom forward.
        self.stations = shell["stations"]
        self.transom = self.stations[0]
        # The raked transom's aftmost z; the hull beyond it gets pieces of its own.
        self.transom_aft = shell["transom_aft"]
        # The stretches of the side, from the transom forward, that each side piece's inner face is fitted to.
        self.sides = shell["sides"]
        # Solid blocks over a z range, up to the sheer or their own top_y and down to floor_y or their own
        # bottom_y, across the hull or, with reach, to that far past the side pieces' inner faces.
        self.blocks = shell["blocks"]
        # A box (y and z ranges) round a raised floor's faces, and the depth of the slab under them.
        self.floor = shell["floor"]
        assert self.floor["thickness"] >= self.spacing, "a thinner slab puts its points closer than point_spacing"
        self.preset = collision.get("keel_preset", "VehicleSimple")
        self.material = collision["keel_material"]

    def section(self, hull, z):
        """The hull's convex outline at z cut at the sheer, counter-clockwise."""
        return hull_2d([(round(x * 1000.0) / 1000.0, round(y * 1000.0) / 1000.0) for x, y in hull.section_below(z, self.top_y)])

    def beam(self, outline, y, sign):
        """The x where the outline crosses height y on the side of sign: -1 port, 1 starboard."""
        crossings = []
        for p, q in zip(outline, outline[1:] + outline[:1]):
            if p[1] == q[1] == y:
                crossings += [p[0], q[0]]
            elif min(p[1], q[1]) <= y <= max(p[1], q[1]) and p[1] != q[1]:
                crossings.append(p[0] + (y - p[1]) / (q[1] - p[1]) * (q[0] - p[0]))
        return sign * max(sign * x for x in crossings)

    def side_plane(self, hull, stretch, sign):
        """(normal, offset) of a side piece's inner face, normal out through the side: the plane through
        the skin at floor_y and at the sheer at both ends of the stretch, set the thickness in."""
        corners = []
        for z in stretch:
            outline = self.section(hull, z)
            corners += [(self.beam(outline, y, sign), y, z) for y in (self.floor_y, self.top_y)]
        normal = newell_normal([corners[0], corners[1], corners[3], corners[2]])
        if normal[0] * sign < 0:
            normal = (-normal[0], -normal[1], -normal[2])
        return normal, sum(dot(normal, p) for p in corners) / len(corners) - self.thickness

    def piece_points(self, hull, planes, stations=()):
        """Point groups for collider_points of the hull within planes, half-spaces (n, d) holding
        n . p <= d. The hull's section at each station and at each of stations, such as where the
        facets of a curved cut meet, clipped to them, gives its own vertices first, with the hull's
        vertices beyond the end stations, then the points where a plane meets the skin, then the
        corners between planes; each section point carries the angle the section turns
        through there. Last come the hull's vertices and edge crossings between the stations, which
        shape a piece where it runs out along the skin. A thin piece cannot keep every point, so it
        keeps the skin's corners before the points on its cuts."""
        planes = planes + [((0.0, 1.0, 0.0), self.top_y), ((0.0, 0.0, -1.0), -self.transom_aft)]

        def within(p):
            return all(dot(normal, p) <= offset + 1e-9 for normal, offset in planes)

        def at_ends(p):
            return p[2] < self.stations[0] or p[2] > self.stations[-1]

        z_min = max(-offset for normal, offset in planes if normal == (0.0, 0.0, -1.0))
        z_max = min([math.inf] + [offset for normal, offset in planes if normal == (0.0, 0.0, 1.0)])
        stations = sorted({z for z in [*self.stations, *stations] if z_min <= z <= z_max}
                          | {z for z in (z_min, z_max) if self.stations[0] < z < self.stations[-1]})
        groups = {"skin": [], "edge": [], "cut": [], "between": []}
        for z in stations:
            outline = self.section(hull, z)
            polygon = [(p, "skin", not (p[1] >= self.top_y - 1e-6 and q[1] >= self.top_y - 1e-6))
                       for p, q in zip(outline, outline[1:] + outline[:1])]
            for normal, offset in planes:
                if len(polygon) < 3:
                    break
                polygon = clip_polygon(polygon, normal[0], normal[1], offset - normal[2] * z)
            if len(polygon) >= 3:
                for (o, _, _), (p, kind, _), (q, _, _) in zip(polygon[-1:] + polygon[:-1], polygon, polygon[1:] + polygon[:1]):
                    a, b = (p[0] - o[0], p[1] - o[1]), (q[0] - p[0], q[1] - p[1])
                    turn = abs(math.atan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1]))
                    groups[kind].append((p[0], p[1], z, turn))
        for v in hull.verts:
            if within(v):
                groups["skin" if at_ends(v) else "between"].append(v)
        for a, b in {tuple(sorted(edge)) for tri in hull.tris for edge in itertools.combinations(tri, 2)}:
            a, b = hull.verts[a], hull.verts[b]
            for normal, offset in planes:
                fa, fb = dot(normal, a) - offset, dot(normal, b) - offset
                if (fa < 0) != (fb < 0):
                    t = fa / (fa - fb)
                    crossing = tuple(a[k] + t * (b[k] - a[k]) for k in range(3))
                    if within(crossing):
                        groups["edge" if at_ends(crossing) else "between"].append(crossing)
        return groups["skin"], groups["edge"], groups["cut"], groups["between"]

    def collider_points(self, *groups, rounded=()):
        """Points on KEEL_GRID, point_spacing apart, none between two others. The rounded points, a
        rounded chine's, come first and keep only CHINE_SPACING from the rest. Each group's
        points win over the next's; within a group a point's turn, a fourth coordinate, if it has one,
        ranks the sharper corners of a section first, and the rest are taken in an order a mirror image
        shares, so mirrored pieces keep mirrored points."""
        def snap(p):
            return tuple(round(c / KEEL_GRID) * KEEL_GRID for c in p[:3])

        def order(points):
            snapped = {}
            for p in points:
                key = snap(p)
                snapped[key] = max(snapped.get(key, 0.0), p[3] if len(p) > 3 else 0.0)
            return sorted(snapped, key=lambda p: (-round(snapped[p], 3), -round(abs(p[0]), 4), round(p[1], 4), round(p[2], 4), p[0]))

        arcs = list(dict.fromkeys(snap(p) for p in rounded))
        kept = []
        for p in [p for group in groups for p in order(group)]:
            if all(math.dist(p, q) >= CHINE_SPACING for q in arcs) and all(math.dist(p, q) >= self.spacing for q in kept):
                kept.append(p)
        return without_points_between(arcs + kept)

    def chine_arcs(self, outline):
        """(centre, radius, points from the bottom up the side) of the arc rounding each chine of a
        convex outline below floor_y: each side's sharpest corner there, with any corner within
        CHINE_SPACING of it. The arc meets the bottom and the side at chine_radius, or at less where
        the bottom ends within CHINE_SPACING of that or the side pieces begin below it; a chine too
        short for KEEL_GRID stays sharp."""
        n = len(outline)

        def turn(ring, i):
            o, p, q = ring[i - 1], ring[i], ring[(i + 1) % n]
            a, b = (p[0] - o[0], p[1] - o[1]), (q[0] - p[0], q[1] - p[1])
            return abs(math.atan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1]))

        arcs = []
        for _, sign in self.SIDES if n >= 3 else ():
            # From the keel up this side, as the counter-clockwise outline runs on the starboard side.
            ring = outline if sign > 0 else outline[::-1]
            low = {i for i in range(n) if ring[i][1] < self.floor_y - 1e-6 and sign * ring[i][0] > 0}
            if not low:
                continue
            apex = max(sorted(low), key=lambda i: turn(ring, i))
            first = last = apex
            while (first - 1) % n in low and (first - 1) % n != last and math.dist(ring[(first - 1) % n], ring[apex]) < CHINE_SPACING:
                first = (first - 1) % n
            while (last + 1) % n in low and (last + 1) % n != first and math.dist(ring[(last + 1) % n], ring[apex]) < CHINE_SPACING:
                last = (last + 1) % n
            inner, outer = (first - 1) % n, (last + 1) % n
            # The corner is where the bottom's line meets the side's.
            bx, by = ring[first][0] - ring[inner][0], ring[first][1] - ring[inner][1]
            sx, sy = ring[outer][0] - ring[last][0], ring[outer][1] - ring[last][1]
            across = bx * sy - by * sx
            if abs(across) < 1e-9:
                continue
            s = ((ring[last][0] - ring[inner][0]) * sy - (ring[last][1] - ring[inner][1]) * sx) / across
            corner = (ring[inner][0] + s * bx, ring[inner][1] + s * by)
            to_bottom = (-bx / math.hypot(bx, by), -by / math.hypot(bx, by))
            up_side = (sx / math.hypot(sx, sy), sy / math.hypot(sx, sy))
            # How far the bottom and the side run straight on from the corner.
            end = inner
            while turn(ring, end) < STRAIGHT_TURN and (end - 1) % n != outer:
                end = (end - 1) % n
            bottom_run = math.dist(corner, ring[end])
            end = outer
            while turn(ring, end) < STRAIGHT_TURN and (end + 1) % n != inner:
                end = (end + 1) % n
            side_run = math.dist(corner, ring[end])
            bend = math.pi - math.acos(max(-1.0, min(1.0, to_bottom[0] * up_side[0] + to_bottom[1] * up_side[1])))
            if bend < CHINE_FACET_TURN / 2:
                continue
            # Up the side the arc ends where the side pieces begin, so neither leaves a corner standing proud of the other.
            reach = min(self.chine_radius * math.tan(bend / 2), bottom_run - CHINE_SPACING, side_run, (self.floor_y - self.overlap - corner[1]) / up_side[1])
            if reach < KEEL_GRID:
                continue
            radius = reach / math.tan(bend / 2)
            middle = (to_bottom[0] + up_side[0], to_bottom[1] + up_side[1])
            middle_length = math.hypot(*middle)
            centre_distance = radius / math.cos(bend / 2)
            centre = (corner[0] + middle[0] / middle_length * centre_distance, corner[1] + middle[1] / middle_length * centre_distance)
            start = math.atan2(corner[1] + reach * to_bottom[1] - centre[1], corner[0] + reach * to_bottom[0] - centre[0])
            stop = math.atan2(corner[1] + reach * up_side[1] - centre[1], corner[0] + reach * up_side[0] - centre[0])
            sweep = (stop - start + math.pi) % (2 * math.pi) - math.pi
            facets = math.ceil(bend / CHINE_FACET_TURN - 1e-9)
            arcs.append((centre, radius, [(centre[0] + radius * math.cos(start + sweep * k / facets),
                                           centre[1] + radius * math.sin(start + sweep * k / facets)) for k in range(facets + 1)]))
        return arcs

    def keel_y(self, hull, z):
        """The lowest height of the hull's section at z on the centre line, or None past the stem."""
        outline = self.section(hull, z)
        heights = []
        for p, q in zip(outline, outline[1:] + outline[:1]):
            if p[0] == q[0] == 0:
                heights += [p[1], q[1]]
            elif min(p[0], q[0]) <= 0 <= max(p[0], q[0]) and p[0] != q[0]:
                heights.append(p[1] - p[0] / (q[0] - p[0]) * (q[1] - p[1]))
        return min(heights) if heights else None

    def bow_planes(self, hull):
        """Half-spaces above the facets of the forefoot's curve in side view, and the z of the facets'
        ends: an arc tangent to the keel at from_z that meets the stem at to_y, cut into facets
        turning BOW_FACET_TURN at most."""
        z_from, y_to = self.bow_curve["from_z"], self.bow_curve["to_y"]
        y_from = self.keel_y(hull, z_from)
        start = math.atan((self.keel_y(hull, z_from + 0.05) - self.keel_y(hull, z_from - 0.05)) / 0.1)
        # The stem at to_y: the foremost section that reaches down to it on the centre line.
        low, high = z_from, max(v[2] for v in hull.verts)
        for _ in range(40):
            middle = (low + high) / 2
            keel = self.keel_y(hull, middle)
            low, high = (middle, high) if keel is not None and keel <= y_to else (low, middle)
        normal = (-math.sin(start), math.cos(start))
        chord = (low - z_from, y_to - y_from)
        radius = (chord[0] ** 2 + chord[1] ** 2) / (2 * (chord[0] * normal[0] + chord[1] * normal[1]))
        centre = (z_from + radius * normal[0], y_from + radius * normal[1])
        stop = math.atan2(low - centre[0], centre[1] - y_to)
        facets = math.ceil((stop - start) / BOW_FACET_TURN - 1e-9)
        ends = [(centre[0] + radius * math.sin(start + (stop - start) * k / facets), centre[1] - radius * math.cos(start + (stop - start) * k / facets))
                for k in range(facets + 1)]
        return [above(*a, *b) for a, b in zip(ends, ends[1:])], [z for z, _ in ends]

    def bottom_points(self, hull, bow, bow_stations):
        """collider_points of the hull below floor_y and above the bow's facets with its chines rounded:
        the arcs of each station take the chines' place, and every point beyond an arc of its own
        section, or beyond the end stations of theirs, is left out."""
        groups = self.piece_points(hull, [((0.0, 1.0, 0.0), self.floor_y)] + bow, bow_stations)
        arcs = {}

        def arcs_at(z):
            if z not in arcs:
                arcs[z] = self.chine_arcs(hull_2d(hull.section_below(z, self.floor_y)))
            return arcs[z]

        def beyond(p):
            if p[1] >= self.floor_y:
                return False
            # A section through a hull vertex leaves out the triangles that meet there, so cut just past it.
            for centre, radius, points in arcs_at(min(max(p[2], self.stations[0]), self.stations[-1]) + 1e-4):
                a, b, v = ((q[0] - centre[0], q[1] - centre[1]) for q in (points[0], points[-1], p))
                wedge = a[0] * b[1] - a[1] * b[0]
                if (a[0] * v[1] - a[1] * v[0]) * wedge >= 0 and (v[0] * b[1] - v[1] * b[0]) * wedge >= 0 and math.hypot(*v) > radius + 1e-3:
                    return True
            return False

        rounded = [(x, y, z) for z in self.stations for _, _, points in arcs_at(z) for x, y in points
                   if all(dot(normal, (x, y, z)) <= offset for normal, offset in bow)]
        return self.collider_points(*([p for p in group if not beyond(p)] for group in groups), rounded=rounded)

    def floor_points(self, hull):
        """The slab under the hull's floor faces within the floor box: their outline seen from above,
        at the lowest of them and again the floor's thickness below it."""
        (y_low, y_high), (z_low, z_high) = self.floor["y"], self.floor["z"]
        corners = []
        for tri in hull.tris:
            a, b, c = (hull.verts[k] for k in tri)
            normal = cross(minus(b, a), minus(c, a))
            if norm(normal) > 0 and abs(normal[1]) >= FLOOR_UP * norm(normal) and all(y_low <= p[1] <= y_high and z_low <= p[2] <= z_high for p in (a, b, c)):
                corners += [a, b, c]
        top = min(p[1] for p in corners)
        outline = hull_2d([(p[0], p[2]) for p in corners])
        return self.collider_points([(x, y, z) for x, z in outline for y in (top, top - self.floor["thickness"])])

    def colliders(self, hull):
        """(name, points, faces) of every shell collider, each checked convex and closed and reported
        on a SHELL line with its extents."""
        up = (0.0, 1.0, 0.0)
        skin = TriangleMesh([(x, y + self.lift, z) for x, y, z in hull.verts], hull.tris)
        bow, bow_stations = self.bow_planes(skin)
        built = [convex_collider("shell_bottom", self.bottom_points(skin, bow, bow_stations), "SHELL")]
        inner_faces = []
        for index, stretch in enumerate(self.sides, 1):
            for side, sign in self.SIDES:
                normal, offset = self.side_plane(skin, stretch, sign)
                inner_faces.append((normal, offset))
                planes = [((-normal[0], -normal[1], -normal[2]), -offset), ((0.0, -1.0, 0.0), self.overlap - self.floor_y)] + bow
                built.append(convex_collider(f"shell_side_{index}_{side}", self.collider_points(*self.piece_points(skin, planes, bow_stations)), "SHELL"))
        for block in self.blocks:
            z_min, z_max = block["z"]
            bottom = block.get("bottom_y", self.floor_y)
            planes = [((0.0, -1.0, 0.0), -bottom), (up, block.get("top_y", self.top_y)), ((0.0, 0.0, -1.0), -z_min), ((0.0, 0.0, 1.0), z_max)]
            if "reach" in block:
                planes += [(normal, offset + block["reach"]) for normal, offset in inner_faces]
            # The curve ends on the stem at to_y; the facets run on above it, so a block there keeps the stem.
            if bottom < self.bow_curve["to_y"]:
                planes += bow
            built.append(convex_collider(f"shell_{block['name']}", self.collider_points(*self.piece_points(skin, planes, bow_stations)), "SHELL"))
        # The hull beyond the transom on each side, carried forward to the transom so it meets the stern.
        for side, sign in self.SIDES:
            beyond = [v for v in skin.verts if v[2] < self.transom_aft and v[1] <= self.top_y and sign * v[0] > 0]
            if beyond:
                built.append(convex_collider(f"shell_stern_{side}", self.collider_points(beyond + [(x, y, self.transom) for x, y, _ in beyond]), "SHELL"))
        # The slab holds bodies at the visible floor, so it is cut from the hull where it stands.
        built.append(convex_collider("shell_floor", self.floor_points(hull), "SHELL"))
        return built


def cut_model_part(config, part_name, model_fbx, levelling, addon):
    """Imports the bought model model_fbx into the open Blender scene, scaled as the visual model is,
    cuts from it the part part_name of the config's parts section, levels the part and deletes the
    rest. Each of the part's materials is bound to the visual model's .emat in addon, the boat's
    add-on directory, and named after it, <model>_<material>, since Workbench's FBX import writes
    an empty .emat for a material name it finds none for. Returns the part's mesh object."""
    return cut_model_parts(config, [part_name], model_fbx, levelling, addon)


def cut_model_parts(config, part_names, model_fbx, levelling, addon):
    """cut_model_part for several parts of the config's parts section from one import of the bought
    model, joined into one mesh object, which it returns."""
    import bpy
    from mathutils import Matrix
    from EnfusionBlenderTools.core.materials import material_io

    from blender_import_model import ModelPart, meta_resource_name

    visual = config["visual"]
    # The bought model, imported, scaled and cut as blender_import_model.py does for the visual model.
    before = {obj.name for obj in bpy.data.objects}
    bpy.ops.import_scene.fbx(filepath=model_fbx)
    imported = [obj for obj in bpy.data.objects if obj.name not in before]
    meshes = [obj for obj in imported if obj.type == 'MESH']
    assert len(meshes) == 1, f"{model_fbx} holds {len(meshes)} meshes, not one"
    model = meshes[0]
    for obj in imported:
        if obj is not model:
            bpy.data.objects.remove(obj, do_unlink=True)
    for obj in bpy.context.selected_objects:
        obj.select_set(False)
    model.select_set(True)
    bpy.context.view_layer.objects.active = model
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    model.data.transform(Matrix.Scale(visual.get("scale", 1.0), 4))
    parts = [ModelPart.from_config(config, name).separate(model) for name in part_names]
    model_mesh = model.data
    bpy.data.objects.remove(model, do_unlink=True)
    bpy.data.meshes.remove(model_mesh)
    part = parts[0]
    if len(parts) > 1:
        with bpy.context.temp_override(object=part, active_object=part, selected_objects=parts, selected_editable_objects=parts):
            bpy.ops.object.join()
        assert len(part.data.polygons) == sum(ModelPart.from_config(config, name).faces for name in part_names), \
            f"the parts {part_names} joined into {len(part.data.polygons)} faces"
        # Each separation leaves only its own part selected, and removing unused slots acts on the selection.
        part.select_set(True)
        bpy.context.view_layer.objects.active = part
    part.data.transform(levelling.blender_matrix())
    with bpy.context.temp_override(object=part, active_object=part, selected_objects=[part]):
        bpy.ops.object.material_slot_remove_unused()
    for slot in part.material_slots:
        name = slot.material.name
        shader = visual["materials"][name].get("shader", "MatPBRBasic")
        material_io.create_new_material(slot.material, shader)
        emat_name = f"{visual['model']}_{name}"
        meta = addon / visual["folder"] / "Data" / f"{emat_name}.emat.meta"
        assert meta.with_suffix("").exists(), f"{meta.with_suffix('')} does not exist, so the export would create it empty"
        slot.material.ebt_resource_name = meta_resource_name(meta)
        slot.material.ebt_enfusion_shader_type = shader
        slot.material.name = emat_name
        assert slot.material.name == emat_name, f"another Blender material is already named {emat_name}"
    return part


def propeller_frame(hub, shaft):
    """The propeller bone's rest matrix in Blender's frame for a hub and a unit shaft in Enfusion's:
    its head on the hub, its local x along the shaft and its local y, the bone's own direction, as
    near the vertical as the shaft allows."""
    from mathutils import Matrix, Vector

    x = Vector(to_blender(shaft)).normalized()
    up = Vector((0.0, 0.0, 1.0))
    y = (up - up.dot(x) * x).normalized()
    frame = Matrix((x, y, x.cross(y))).transposed().to_4x4()
    frame.translation = Vector(to_blender(hub))
    return frame


class Helm:
    """The helm's animated parts that the boat config's helm section describes, levelled: the
    steering wheel, a part of the visual model in the config's parts section, its bone, the
    captain's seat point driver_idle and, on a boat with an outboard, the motor's bone and the
    propeller's. addon is the boat's add-on directory, which holds the visual model."""

    BONES = ("v_root", "v_body", "v_steering_wheel")
    SEAT = "driver_idle"

    def __init__(self, config, levelling, addon):
        helm = config["helm"]
        self.config = config
        self.levelling = levelling
        self.addon = addon
        self.part_name = helm["wheel_part"]
        part = config["parts"][self.part_name]
        self.hub = levelling.point(part["hub"])
        length = norm(part["shaft"])
        self.shaft = levelling.direction(tuple(c / length for c in part["shaft"]))
        self.seat = levelling.point(helm["driver_idle"])
        self.motor = helm.get("motor")
        self.motor_pivot = levelling.point(self.motor["pivot"]) if self.motor else None
        self.propeller = self.motor.get("propeller") if self.motor else None
        if self.propeller:
            spec = config["parts"][self.propeller["part"]]
            self.propeller_hub = levelling.point(spec["hub"])
            length = norm(spec["shaft"])
            self.propeller_shaft = levelling.direction(tuple(c / length for c in spec["shaft"]))

    def check(self, bmin, bmax):
        """Asserts that the hub and the seat lie inside the bounds and that the visual model leaves
        the wheel and the motor out, then prints the helm's HELM line."""
        for name, p in (("hub", self.hub), (self.SEAT, self.seat)):
            assert all(bmin[i] <= p[i] <= bmax[i] for i in range(3)), f"the helm's {name} {p} lies outside the bounds"
        assert self.part_name in self.config["visual"].get("remove_parts", []), \
            f"visual.remove_parts lacks {self.part_name}, which the collision model carries, so it would be drawn twice"
        print(f"HELM wheel {self.part_name}: hub {fmt(self.hub)}, shaft {fmt(self.shaft)}; {self.SEAT} {fmt(self.seat)}")
        if self.motor:
            assert self.motor["part"] in self.config["visual"].get("remove_parts", []), \
                f"visual.remove_parts lacks {self.motor['part']}, which the motor model carries, so it would be drawn twice"
            print(f"HELM motor {self.motor['part']}: bone {self.motor['bone']} at {fmt(self.motor_pivot)}, {self.motor['lock_degrees']} deg at either lock")
        if self.propeller:
            assert self.propeller["part"] in self.config["visual"].get("remove_parts", []), \
                f"visual.remove_parts lacks {self.propeller['part']}, which the propeller model carries, so it would be drawn twice"
            print(f"HELM propeller {self.propeller['part']}: bone {self.propeller['bone']} at {fmt(self.propeller_hub)}, shaft {fmt(self.propeller_shaft)}")

    def build(self, model_fbx, bmin, bmax):
        """Builds the skeleton, the seat and the skinned wheel in the open Blender scene and checks
        them against the bounds bmin and bmax, which the bounds anchors give the compiled model."""
        import bpy
        from mathutils import Quaternion, Vector

        scene = bpy.context.scene
        wheel = cut_model_part(self.config, self.part_name, model_fbx, self.levelling, self.addon)
        wheel.name = f"{self.part_name}_LOD0"

        armature = bpy.data.objects.new("Armature", bpy.data.armatures.new("Armature"))
        scene.collection.objects.link(armature)
        for obj in bpy.context.selected_objects:
            obj.select_set(False)
        armature.select_set(True)
        bpy.context.view_layer.objects.active = armature
        bpy.ops.object.mode_set(mode='EDIT')
        root_name, body_name, wheel_name = self.BONES
        root = armature.data.edit_bones.new(root_name)
        root.head, root.tail = (0.0, 0.0, 0.0), (0.0, HELM_BONE_LENGTH, 0.0)
        body = armature.data.edit_bones.new(body_name)
        body.head, body.tail = (0.0, 0.0, 0.0), (0.0, HELM_BONE_LENGTH, 0.0)
        body.parent = root
        hub, shaft = Vector(to_blender(self.hub)), Vector(to_blender(self.shaft))
        wheel_bone = armature.data.edit_bones.new(wheel_name)
        wheel_bone.head, wheel_bone.tail = hub, hub + HELM_BONE_LENGTH * shaft
        wheel_bone.roll = 0.0
        wheel_bone.parent = body
        if self.motor:
            # Pointing forward with no roll, as v_root and v_body do, the bone rests unrotated.
            pivot = Vector(to_blender(self.motor_pivot))
            motor_bone = armature.data.edit_bones.new(self.motor["bone"])
            motor_bone.head, motor_bone.tail = pivot, pivot + Vector((0.0, HELM_BONE_LENGTH, 0.0))
            motor_bone.roll = 0.0
            motor_bone.parent = body
        if self.propeller:
            frame = propeller_frame(self.propeller_hub, self.propeller_shaft)
            propeller_bone = armature.data.edit_bones.new(self.propeller["bone"])
            propeller_bone.head, propeller_bone.tail = frame.translation, frame.translation + HELM_BONE_LENGTH * frame.col[1].xyz
            propeller_bone.matrix = frame
            propeller_bone.parent = motor_bone
        bpy.ops.object.mode_set(mode='OBJECT')
        for name in (root_name, body_name):
            rest = armature.data.bones[name].matrix_local
            assert all(abs(rest[i][j] - (i == j)) < 1e-9 for i in range(4) for j in range(4)), f"{name} does not rest at the origin unrotated"
        rest = armature.data.bones[wheel_name].matrix_local
        assert (rest.col[1].xyz - shaft).length < 1e-5 and (rest.col[3].xyz - hub).length < 1e-5, f"{wheel_name} is not on the shaft"
        if self.motor:
            rest = armature.data.bones[self.motor["bone"]].matrix_local
            assert all(abs(rest[i][j] - (i == j)) < 1e-6 for i in range(3) for j in range(3)) and (rest.col[3].xyz - pivot).length < 1e-5, \
                f"{self.motor['bone']} does not rest unrotated on the motor's pivot"
        if self.propeller:
            rest = armature.data.bones[self.propeller["bone"]].matrix_local
            assert all(abs(rest[i][j] - frame[i][j]) < 1e-5 for i in range(4) for j in range(4)), \
                f"{self.propeller['bone']} does not rest on the propeller's hub with its x along the shaft"

        seat = bpy.data.objects.new(self.SEAT, None)
        scene.collection.objects.link(seat)
        seat.parent = armature
        seat.location = to_blender(self.seat)

        wheel.parent = armature
        group = wheel.vertex_groups.new(name=wheel_name)
        group.add([v.index for v in wheel.data.vertices], 1.0, 'REPLACE')
        wheel.modifiers.new("Armature", 'ARMATURE').object = armature

        # Every point of the wheel turned through a full circle about the shaft sweeps a circle about
        # it, whose extent along each axis is its centre's coordinate plus or minus its radius times
        # the sine of the angle between that axis and the shaft.
        points = [Vector(to_enfusion(v.co)) for v in wheel.data.vertices]
        hub_e, shaft_e = Vector(self.hub), Vector(self.shaft)
        swept_min, swept_max = [math.inf] * 3, [-math.inf] * 3
        rest_min, rest_max = [math.inf] * 3, [-math.inf] * 3
        for p in points:
            offset = p - hub_e
            along = offset.dot(shaft_e)
            radius = (offset - along * shaft_e).length
            centre = hub_e + along * shaft_e
            for i in range(3):
                reach = radius * math.sqrt(max(0.0, 1.0 - shaft_e[i] ** 2))
                swept_min[i] = min(swept_min[i], centre[i] - reach)
                swept_max[i] = max(swept_max[i], centre[i] + reach)
                rest_min[i] = min(rest_min[i], p[i])
                rest_max[i] = max(rest_max[i], p[i])
        assert all(bmin[i] <= swept_min[i] and swept_max[i] <= bmax[i] for i in range(3)), \
            f"the turning wheel leaves the bounds: swept {fmt(swept_min)}..{fmt(swept_max)}, bounds {fmt(bmin)}..{fmt(bmax)}"
        assert all(bmin[i] <= rest_min[i] and rest_max[i] <= bmax[i] for i in range(3))

        # Turning the bone must turn the wheel about the shaft: every vertex keeps its distance along
        # the shaft and from it, and the rim moves.
        pose = armature.pose.bones[wheel_name]
        pose.rotation_mode = 'QUATERNION'
        pose.rotation_quaternion = Quaternion((0.0, 1.0, 0.0), math.radians(90.0))
        bpy.context.view_layer.update()
        turned = wheel.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
        drift, travel = 0.0, 0.0
        for v, p in zip(turned.vertices, points):
            q = Vector(to_enfusion(v.co))
            a0, a1 = (p - hub_e).dot(shaft_e), (q - hub_e).dot(shaft_e)
            r0, r1 = ((p - hub_e) - a0 * shaft_e).length, ((q - hub_e) - a1 * shaft_e).length
            drift = max(drift, abs(a1 - a0), abs(r1 - r0))
            travel = max(travel, (q - p).length)
        wheel.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh_clear()
        pose.rotation_quaternion = Quaternion()
        bpy.context.view_layer.update()
        assert drift < 1e-4 and travel > 0.1, f"turning {wheel_name} moves the wheel off its shaft ({drift:.6f} m) or not at all ({travel:.3f} m)"

        print(f"HELM nodes {' > '.join(self.BONES)}, {self.SEAT} on {armature.name} at {fmt(self.seat)}")
        if self.motor:
            print(f"HELM nodes {self.BONES[1]} > {self.motor['bone']} at {fmt(self.motor_pivot)}")
        if self.propeller:
            print(f"HELM nodes {self.motor['bone']} > {self.propeller['bone']} at {fmt(self.propeller_hub)}, x along {fmt(self.propeller_shaft)}")
        print(f"HELM {wheel.name}: {len(wheel.data.polygons)} faces, materials {[s.material.ebt_resource_name for s in wheel.material_slots]}, "
              f"vertex groups {[g.name for g in wheel.vertex_groups]}, modifiers {[(m.type, m.object.name) for m in wheel.modifiers]}, parent {wheel.parent.name}")
        print(f"HELM wheel at rest {fmt(rest_min)}..{fmt(rest_max)}; turned through a full circle {fmt(swept_min)}..{fmt(swept_max)}; "
              f"bounds {fmt(bmin)}..{fmt(bmax)}; a 90 deg turn moves the rim {travel:.3f} m and the shaft distances {drift:.1e} m")
        return armature


def fmt(p):
    return "(" + ", ".join(f"{c:.4f}" for c in p) + ")"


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


def simplify_trimesh(mesh):
    """Simplifies a triangle-mesh collider in place. A collision query costs by the triangles near
    it, and the compiled model stores a search tree entry for every triangle. A connected piece
    whose convex hull stays within SIMPLIFY_HULL_REACH of the collider becomes that hull: a ceiling
    girder becomes a box. Every other piece, such as a deck shell, a propeller or a railing, keeps
    its shape: only faces that already lie in one plane merge."""
    import bmesh
    from mathutils.bvhtree import BVHTree

    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    before = len(bm.faces)
    source = BVHTree.FromBMesh(bm)
    pieces, seen = [], set()
    for face in bm.faces:
        if face in seen:
            continue
        seen.add(face)
        piece, stack = [], [face]
        while stack:
            piece.append(stack.pop())
            for neighbour in {f for v in piece[-1].verts for f in v.link_faces} - seen:
                seen.add(neighbour)
                stack.append(neighbour)
        pieces.append(piece)

    def within_reach(faces):
        for face in faces:
            a, b, c = (v.co for v in face.verts)
            steps = math.ceil(max((b - a).length, (c - a).length) * 4 / SIMPLIFY_HULL_REACH) or 1
            for i in range(steps + 1):
                for j in range(steps + 1 - i):
                    if source.find_nearest(a + (b - a) * (i / steps) + (c - a) * (j / steps))[3] > SIMPLIFY_HULL_REACH:
                        return False
        return True

    kept, hulls, hulled = [], [], 0
    for piece in pieces:
        verts = [bm.verts.new(p) for p in {v.co.copy().freeze() for face in piece for v in face.verts}]
        hull = [g for g in bmesh.ops.convex_hull(bm, input=verts)["geom"] if isinstance(g, bmesh.types.BMFace)]
        if hull and within_reach(hull):
            material = max({f.material_index for f in piece}, key=[f.material_index for f in piece].count)
            for face in hull:
                face.material_index = material
            bmesh.ops.delete(bm, geom=piece, context='FACES')
            hulls += hull
            hulled += 1
        else:
            bmesh.ops.delete(bm, geom=hull, context='FACES_ONLY')
            kept += piece
        bmesh.ops.delete(bm, geom=[v for v in verts if not v.link_faces], context='VERTS')
    kept_verts = list({v for face in kept for v in face.verts})
    kept_points = [v.co.copy() for v in kept_verts]
    bmesh.ops.dissolve_limit(bm, angle_limit=SIMPLIFY_FLAT_TURN, verts=kept_verts,
                             edges=list({e for face in kept for e in face.edges}), delimit={'MATERIAL'})
    bm.normal_update()
    # A merged face is cut into triangles again, which can lie as far from the source's as the face is from flat.
    warp = max(abs((v.co - face.calc_center_median()).dot(face.normal)) for face in bm.faces for v in face.verts)
    bmesh.ops.dissolve_limit(bm, angle_limit=SIMPLIFY_HULL_TURN, verts=list({v for face in hulls for v in face.verts}),
                             edges=list({e for face in hulls for e in face.edges}))
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bmesh.ops.dissolve_degenerate(bm, dist=SIMPLIFY_SLIVER, edges=bm.edges)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    built = BVHTree.FromBMesh(bm)
    moved = max([warp] + [built.find_nearest(p)[3] for p in kept_points])
    assert moved <= SIMPLIFY_TOLERANCE, f"simplifying {mesh.name} moves a piece that keeps its shape {moved:.4f} m"
    print(f"SIMPLIFY {mesh.name}: {before} to {len(bm.faces)} triangles, {hulled} of {len(pieces)} pieces as convex hulls, "
          f"the rest within {moved:.4f} m")
    bm.to_mesh(mesh)
    bm.free()


def build_scene(collision, data, levelled, keel, keel_colliders, fbx_path, blend_path, export, port, helm=None, model_fbx=None):
    """Builds the collision scene in Blender, with the helm's parts from the bought model model_fbx
    when the boat has a helm, exports it through EBT when asked, then saves the .blend."""
    import bpy
    from EnfusionBlenderTools.core.materials.material_io import create_game_material

    model = collision["model"]
    anchor_emat = collision["anchor_material"]
    hull_collider = collision["hull_collider"]
    name_map = collision["collider_names"]

    def game_material(resource):
        return create_game_material(collision.get("material_overrides", {}).get(resource, resource))

    def new_mesh_object(name, verts, faces, materials, face_material_indices):
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(verts, [], faces)
        mesh.validate(verbose=False)
        mesh.update()
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        for m in materials:
            mesh.materials.append(m)
        for poly, index in zip(mesh.polygons, face_material_indices):
            poly.material_index = index
        return obj

    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)

    bmin, bmax = data["bbox_min"], data["bbox_max"]
    for col in data["colliders"]:
        used = sorted(set(col["tri_mat"]))
        remap = {k: i for i, k in enumerate(used)}
        obj = new_mesh_object(name_map[col["name"]], [to_blender(v) for v in levelled[col["name"]]], [tuple(t) for t in col["tris"]],
                              [game_material(col["materials"][k]) for k in used], [remap[k] for k in col["tri_mat"]])
        obj["usage"] = col["preset"]
        if col["name"] in collision.get("simplify", ()):
            simplify_trimesh(obj.data)

    keel_material = game_material(keel.material)
    for name, points, faces in keel_colliders:
        used = sorted({k for ring in faces for k in ring})
        index = {k: i for i, k in enumerate(used)}
        # Enfusion to Blender swaps y and z, a reflection, so each face's winding is reversed.
        obj = new_mesh_object(f"UCX_{name}", [to_blender(points[k]) for k in used],
                              [tuple(index[k] for k in reversed(ring)) for ring in faces], [keel_material], [0] * len(faces))
        obj["usage"] = keel.preset

    # Eight millimetre-sized triangles at the visual bounds' corners keep the compiled bounds equal to the hull's.
    anchor = bpy.data.materials.new(os.path.splitext(os.path.basename(anchor_emat))[0])
    anchor.use_nodes = True
    anchor.ebt_resource_name = anchor_emat
    anchor.ebt_enfusion_shader_type = "MatPBRBasic"
    verts, faces = [], []
    d = 0.001
    for sx, sy, sz in itertools.product((0, 1), repeat=3):
        cx, cy, cz = bmax[0] if sx else bmin[0], bmax[1] if sy else bmin[1], bmax[2] if sz else bmin[2]
        ix, iy = -d if sx else d, -d if sy else d
        base = len(verts)
        verts += [to_blender((cx, cy, cz)), to_blender((cx + ix, cy, cz)), to_blender((cx, cy + iy, cz))]
        faces.append((base, base + 1, base + 2))
    anchors = new_mesh_object(f"{model}_LOD0", verts, faces, [anchor], [0] * len(faces))
    anchors.data.uv_layers.new(name="UVMap")

    if helm:
        helm.build(model_fbx, bmin, bmax)

    for obj in bpy.data.objects:
        obj.hide_set(False)
        obj.hide_viewport = False
        obj.select_set(True)
    bpy.context.view_layer.objects.active = bpy.data.objects[name_map[hull_collider]]

    if export:
        data_dir = pathlib.Path(fbx_path).resolve().parent / "Data"
        if helm:
            visual_data_dir = (helm.addon / helm.config["visual"]["folder"] / "Data").resolve()
            assert data_dir == visual_data_dir, f"the FBX must lie beside the visual model, whose wheel materials are in {visual_data_dir}"
        emats_before = {emat.name: emat.read_bytes() for emat in data_dir.glob("*.emat")}
        if port:
            bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = port
        result = bpy.ops.ebt.export_fbx(filepath=fbx_path, use_selection=False, validation_level='CRITICAL',
                                        update_surface_materials=False, force_guid_usage=False,
                                        export_as_single_simple_collider=False, global_scale=1.0)
        print("EXPORT", result, fbx_path)
        local = drive_paths(fbx_path)
        assert not local, f"{fbx_path} records local paths {local}"
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    if export:
        emats_after = {emat.name: emat.read_bytes() for emat in data_dir.glob("*.emat")}
        created = sorted(set(emats_after) - set(emats_before))
        changed = sorted(name for name, content in emats_before.items() if emats_after.get(name) != content)
        assert not created and not changed, f"the export created {created} and changed or removed {changed} in {data_dir}"
        print(f"EMAT {data_dir}: {len(emats_after)} .emat files, none created or changed")


def main():
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    check = '--check' in args
    config = json.load(open(args[0], encoding='utf-8'))
    collision = config["collision"]
    data = json.load(open(args[1]))
    levelling = Levelling.from_collision(collision)
    levelled = {col["name"]: [levelling.point(v) for v in col["verts"]] for col in data["colliders"]}
    hull = next(col for col in data["colliders"] if col["name"] == collision["hull_collider"])
    keel = Shell(collision) if "shell" in collision else Keel(collision)
    keel_colliders = keel.colliders(TriangleMesh(levelled[hull["name"]], hull["tris"]))
    helm = Helm(config, levelling, owning_addon(config, args[0])) if "helm" in config else None
    if helm:
        helm.check(data["bbox_min"], data["bbox_max"])
    if check:
        return
    port = int(args[args.index('--port') + 1]) if '--port' in args else None
    model_fbx = args[args.index('--model') + 1] if '--model' in args else None
    assert model_fbx or not helm, "the boat has a helm, whose wheel comes from the bought model: give it with --model"
    build_scene(collision, data, levelled, keel, keel_colliders, args[2], args[3], '--export' in args, port, helm, model_fbx)


if __name__ == "__main__":
    main()
