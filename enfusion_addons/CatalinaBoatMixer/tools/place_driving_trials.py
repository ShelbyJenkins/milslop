"""Place or check driving-trial boats against surveyed seabed and other paths.

    python place_driving_trials.py <Boat> <seabed.csv> [--check] [--session <session>]

Uses recorded paths, fitted propulsion or scaled reference bands. Prints placements;
does not edit the world. See docs/trials.md for the survey and placement workflow.
Standard library only.
"""

import argparse
import csv
import math
from collections import Counter
from pathlib import Path

from cbm_session import TrialSession

from cbm_trials_model import KNOT, STEADY_FRACTION, PropulsionModel, scaled_real_ship, stage_rows
from cbm_resources import (PROBE, component_attributes, load_config, numbers, prefab_chain, read_file, resource_path,
                                  script_defaults, script_enum, trials_prefab)

TRIALS = "CBM_TrialsComponent"
HOME_STEP = 100.0
HEADINGS = range(0, 360, 45)
POOL = 200
#: Homes the backtracking tries before it gives up.
MAX_NODES = 20000
#: Manoeuvres the turn side mirrors; the others run straight.
TURNING = ("SPIN", "TURN", "ASTERN_TURN")
#: Cell keys pack a cell's x and z indices into one integer.
CELL_OFFSET = 1 << 16
CELL_STRIDE = 1 << 18


class Survey:
    """A seabed.csv: the surface height on a regular grid over the terrain's bounds, None where the
    point lies off the heightmap."""

    def __init__(self, path):
        with path.open(newline="", encoding="utf-8") as handle:
            rows = list(csv.DictReader(handle))
        xs = sorted({float(row["x"]) for row in rows})
        zs = sorted({float(row["z"]) for row in rows})
        assert len(xs) > 1 and len(zs) > 1 and len(rows) == len(xs) * len(zs), f"{path} is not a full grid"
        self.spacing = xs[1] - xs[0]
        assert all(abs(b - a - self.spacing) < 0.01 for axis in (xs, zs) for a, b in zip(axis, axis[1:])), f"{path} is not evenly spaced"
        bases = {float(row["ocean_base"]) for row in rows}
        assert len(bases) == 1, f"{path} holds more than one ocean base height"
        self.ocean_base = bases.pop()
        self.min_x, self.min_z, self.columns, self.rows = xs[0], zs[0], len(xs), len(zs)
        self.surface = [[None] * self.rows for _ in range(self.columns)]
        for row in rows:
            column, line = round((float(row["x"]) - self.min_x) / self.spacing), round((float(row["z"]) - self.min_z) / self.spacing)
            self.surface[column][line] = None if row["off_heightmap"] == "1" else float(row["surface"])

    def corners(self, i, j):
        return (self.surface[i][j], self.surface[i + 1][j], self.surface[i][j + 1], self.surface[i + 1][j + 1])

    def height(self, x, z):
        """The surface interpolated between the four survey points around x, z, or None off the heightmap."""
        fx, fz = (x - self.min_x) / self.spacing, (z - self.min_z) / self.spacing
        i, j = math.floor(fx), math.floor(fz)
        if not (0 <= i < self.columns - 1 and 0 <= j < self.rows - 1) or None in self.corners(i, j):
            return None
        a, b, c, d = self.corners(i, j)
        tx, tz = fx - i, fz - j
        return a * (1 - tx) * (1 - tz) + b * tx * (1 - tz) + c * (1 - tx) * tz + d * tx * tz

    def deep_rows(self, limit):
        """For each row of cells along z, a bit mask of the cells along x whose four corners lie on
        the heightmap with the surface at or below limit."""
        masks = []
        for j in range(self.rows - 1):
            mask = 0
            for i in range(self.columns - 1):
                corners = self.corners(i, j)
                if None not in corners and max(corners) <= limit:
                    mask |= 1 << i
            masks.append(mask)
        return masks

    def cell_key(self, x, z):
        return cell_key(math.floor((x - self.min_x) / self.spacing), math.floor((z - self.min_z) / self.spacing))


def cell_key(i, j):
    return (i + CELL_OFFSET) * CELL_STRIDE + j + CELL_OFFSET


def hull_points(probe, step):
    """Model-space x, z points over the waterplane rectangle: its corners, edges and centre line,
    no farther apart than step."""
    low, high = numbers(probe["m_vWaterplaneMin"]), numbers(probe["m_vWaterplaneMax"])
    assert high[0] > low[0] and high[2] > low[2], "the probe's waterplane corners are inverted"

    def spread(start, end):
        count = max(2, math.ceil((end - start) / step) + 1)
        return [start + (end - start) * index / (count - 1) for index in range(count)]

    return [(x, z) for x in sorted(set(spread(low[0], high[0]) + [0.0])) for z in spread(low[2], high[2])]


def straight(start, end, heading, step):
    count = max(1, math.ceil(abs(end - start) / step))
    return [(start + (end - start) * index / count, 0.0, heading) for index in range(count + 1)]


def spin(step, reach):
    count = max(8, math.ceil(2 * math.pi * reach / step))
    return [(0.0, 0.0, 360.0 * index / count) for index in range(count + 1)]


def circle(radius, speed, seconds, step):
    """A turn to starboard from the home heading on a circle of radius, as far as speed carries
    it in seconds, at most once round."""
    sweep = min(2 * math.pi, speed * seconds / radius)
    count = max(8, math.ceil(sweep * radius / step))
    return [(radius * math.sin(angle), radius * (1 - math.cos(angle)), math.degrees(angle))
            for angle in (sweep * index / count for index in range(count + 1))]


def backing_circle(radius, speed, duration, step):
    """A turn at full astern from the home heading, the ship turned end for end and backing: its
    stern swings to its own starboard, which is the port side of its home, on a circle of radius,
    as far as speed carries it in duration, and at most once round."""
    return [(ahead, -starboard, 180.0 - heading) for ahead, starboard, heading in circle(radius, speed, duration, step)]


def model_paths(model, seconds, start_speed, step, ahead_start_speed=0.0):
    """The straight manoeuvres' paths a propulsion model gives, along the home heading; the ahead
    run starts at ahead_start_speed, from rest unless a step's run starts it under way."""
    def distance(speed, thrust, duration):
        return model.run(speed, thrust, lambda time, _: time >= duration)[1]

    stop_time, stop_distance, _ = model.run(start_speed, -model.astern, lambda time, speed: speed <= 0 or time >= seconds["CRASH_STOP"])
    backing = distance(0.0, -model.astern, seconds["CRASH_STOP"] - stop_time)
    return {"AHEAD": straight(0.0, distance(ahead_start_speed, model.ahead, seconds["AHEAD"]), 0.0, step),
            "ASTERN": straight(0.0, -distance(0.0, -model.astern, seconds["ASTERN"]), 180.0, step),
            "COAST": straight(0.0, distance(start_speed, 0.0, seconds["COAST"]), 0.0, step),
            "CRASH_STOP": straight(min(0.0, stop_distance + backing), stop_distance, 0.0, step)}


class Session:
    """A previous driving session: each driven ship's path per manoeuvre in its home's frame,
    ahead, to starboard and the heading from home, turned to starboard for a turn or spin; the
    manoeuvres it cut short; the propulsion model fitted to its straight manoeuvres, its steady
    turning radius and its equilibrium draught."""

    def __init__(self, directory, seconds, step, reach):
        captured = TrialSession(directory)
        events, samples = captured.events, captured.samples
        if not events or not samples:
            raise SystemExit(f"{directory} holds no CBM_TRIALS events under server/logs/cbm or no samples under server/profile/CatalinaBoatMixer.")
        ships = {int(event["slot"]): event for event in events if event.get("event") == "ship" and not event.get("watch_only")}
        homes = {int(event["slot"]): (event["x"], event["z"]) for event in events if event.get("event") == "survey"}
        keels = {int(event["slot"]): event["keel_y"] for event in events if event.get("event") == "hull"}
        guarded = {(int(event["slot"]), event["stage"]) for event in events if event.get("event") == "guard"}
        draughts = [event["com_depth"] + ships[slot]["com"][1] - keels[slot] for event in events
                    if event.get("event") == "equilibrium" and (slot := int(event["slot"])) in ships and slot in keels]
        self.draught = sum(draughts) / len(draughts) if draughts else None

        self.paths, self.slots, self.short = {}, {}, set()
        turn_rows, fit_rows = None, []
        for slot in sorted(set(ships) & set(samples)):
            for manoeuvre, duration in seconds.items():
                rows = stage_rows(samples[slot], manoeuvre)
                if not rows:
                    continue
                if manoeuvre == "TURN" and turn_rows is None:
                    turn_rows = rows
                if not any(row["stage"] == manoeuvre for row in fit_rows):
                    fit_rows += rows
                if rows[-1]["t_stage"] < duration - 1 or (slot, manoeuvre) in guarded:
                    self.short.add(manoeuvre)
                    continue
                rows = [row for row in rows if row["t_stage"] <= duration]
                side = 1.0
                if manoeuvre in TURNING:
                    side = math.copysign(1.0, next((row["rudder"] for row in rows if row["rudder"]), 1.0))
                home_x, home_z = homes.get(slot, (rows[0]["x"], rows[0]["z"]))
                yaw = math.radians(ships[slot]["yaw"])
                path, kept = [], None
                for row in rows:
                    dx, dz = row["x"] - home_x, row["z"] - home_z
                    point = (dx * math.sin(yaw) + dz * math.cos(yaw), (dx * math.cos(yaw) - dz * math.sin(yaw)) * side,
                             ((row["yaw"] - ships[slot]["yaw"] + 180) % 360 - 180) * side)
                    if kept is None or row is rows[-1] or math.hypot(point[0] - kept[0], point[1] - kept[1]) >= step / 2 \
                            or abs(math.radians(point[2] - kept[2])) * reach >= step / 2:
                        path.append(point)
                        kept = point
                self.paths.setdefault(manoeuvre, []).append(path)
                self.slots.setdefault(manoeuvre, []).append(slot)
        self.short -= set(self.paths)
        self.model = PropulsionModel.fit(fit_rows)
        self.turn_radius = None
        if turn_rows:
            steady = [row for row in turn_rows if row["t_stage"] >= turn_rows[-1]["t_stage"] * (1 - STEADY_FRACTION)]
            turned = sum((later["yaw"] - row["yaw"] + 180) % 360 - 180 for row, later in zip(steady, steady[1:]))
            rate = abs(turned) / (steady[-1]["t_stage"] - steady[0]["t_stage"]) if len(steady) > 1 else 0
            speed = sum(row["speed"] for row in steady) / len(steady)
            if rate > 0:
                self.turn_radius = speed / math.radians(rate)


def real_top(real, key):
    value = real.get("manoeuvring", {}).get(key, {}).get("value")
    if value is None:
        return None
    return max(value) if isinstance(value, list) else value


def manoeuvre_paths(session, real, seconds, start_speed, step, reach, ahead_start_speed=0.0):
    """Each manoeuvre's paths in its home's frame, turned to starboard, and where they come from."""
    paths, sources = {}, {}
    if session:
        for manoeuvre, found in session.paths.items():
            paths[manoeuvre] = found
            slots = session.slots[manoeuvre]
            sources[manoeuvre] = ("the session's slots " if len(slots) > 1 else "the session's slot ") + ", ".join(str(slot) for slot in slots)
    missing = [manoeuvre for manoeuvre in seconds if manoeuvre not in paths]
    model, model_source = (session.model, "the propulsion model fitted to the session") if session and session.model else (None, "")
    radius, turn_source = (session.turn_radius, "the session's steady turn") if session and session.turn_radius else (None, "")
    if not model and set(missing) - set(TURNING):
        top, coast, stop = real_top(real, "max_speed_kn"), real_top(real, "coast_20_to_10_kn_s"), real_top(real, "crash_stop_distance_m")
        if None in (top, coast, stop):
            raise SystemExit("No session path or model for " + ", ".join(missing) + ", and the real_ship manoeuvring section lacks max_speed_kn, coast_20_to_10_kn_s or crash_stop_distance_m.")
        model, model_source = PropulsionModel.for_targets(top * KNOT, coast, stop, start_speed), "the propulsion model of the real_ship bands"
    if not radius and "TURN" in missing:
        diameter = real_top(real, "tactical_diameter_m")
        if diameter is None:
            raise SystemExit("No session turn and no real_ship tactical_diameter_m for the turn.")
        radius, turn_source = diameter / 2, "a circle of the real_ship tactical diameter"
    backing_radius = backing_speed = None
    if "ASTERN_TURN" in missing:
        diameter, astern = real_top(real, "astern_tactical_diameter_m"), real_top(real, "astern_speed_kn")
        if diameter is None or astern is None:
            raise SystemExit("No session astern turn and no real_ship astern_tactical_diameter_m or astern_speed_kn for it.")
        backing_radius, backing_speed = diameter / 2, astern * KNOT
    predicted = model_paths(model, seconds, start_speed, step, ahead_start_speed) if model else {}
    for manoeuvre in missing:
        if manoeuvre == "SPIN":
            paths[manoeuvre], sources[manoeuvre] = [spin(step, reach)], "a turn on the spot"
        elif manoeuvre == "TURN":
            paths[manoeuvre], sources[manoeuvre] = [circle(radius, start_speed, seconds["TURN"], step)], f"{turn_source}, radius {radius:.0f} m"
        elif manoeuvre == "ASTERN_TURN":
            paths[manoeuvre] = [backing_circle(backing_radius, backing_speed, seconds["ASTERN_TURN"], step)]
            sources[manoeuvre] = f"a circle of the real_ship astern tactical diameter, radius {backing_radius:.0f} m"
        else:
            paths[manoeuvre], sources[manoeuvre] = [predicted[manoeuvre]], model_source
        if session and manoeuvre in session.short:
            sources[manoeuvre] += ", the session's path being cut short"
    return paths, sources


def footprint(paths, hull, side, lattice):
    """Points (ahead, starboard) of the home's frame the hull covers along paths turned to
    starboard, mirrored for side, one per lattice square."""
    points = set()
    for path in paths:
        for ahead, starboard, heading in path:
            cosine, sine = math.cos(math.radians(heading)), math.sin(math.radians(heading))
            for x, z in hull:
                points.add((round((ahead + z * cosine - x * sine) / lattice), round((starboard + z * sine + x * cosine) * side / lattice)))
    return [(ahead * lattice, starboard * lattice) for ahead, starboard in points]


def placed(points, x, z, yaw):
    """Home-frame points in the world for a home at x, z heading yaw degrees."""
    sine, cosine = math.sin(math.radians(yaw)), math.cos(math.radians(yaw))
    return [(x + ahead * sine + starboard * cosine, z + ahead * cosine - starboard * sine) for ahead, starboard in points]


def closest(first, second, cell, below=0.0):
    """The least distance between two point sets. Given below, it stops at the first distance
    under below, and returns at least below when there is none."""
    def buckets(points):
        grouped = {}
        for x, z in points:
            grouped.setdefault((math.floor(x / cell), math.floor(z / cell)), []).append((x, z))
        return grouped

    one, other = buckets(first), buckets(second)
    stop = below or math.inf
    pairs = sorted(pair for pair in ((cell * math.hypot(max(abs(a[0] - b[0]) - 1, 0), max(abs(a[1] - b[1]) - 1, 0)), a, b) for a in one for b in other) if pair[0] < stop)
    best = math.inf
    for gap, a, b in pairs:
        if gap >= best or best < below:
            break
        for ax, az in one[a]:
            for bx, bz in other[b]:
                best = min(best, math.hypot(ax - bx, az - bz))
    return best


def dilation(spacing, separation):
    """Cell offsets whose cells lie closer than separation to a cell."""
    reach = math.ceil(separation / spacing) + 1
    return [(di, dj) for di in range(-reach, reach + 1) for dj in range(-reach, reach + 1)
            if spacing * math.hypot(max(abs(di) - 1, 0), max(abs(dj) - 1, 0)) < separation]


class Ship:
    """A trial ship the layers place: a watch-only one, or one running a manoeuvre from its home,
    and the layer file that places it."""

    def __init__(self, block, probe, manoeuvres, layer):
        self.name = block.name
        self.layer = layer
        coords = numbers(block.attributes.get("coords", "0 0 0"))
        self.x, self.y, self.z = coords
        self.yaw = numbers(block.attributes.get("angles", "0 0 0"))[1]
        self.watch_only = probe["m_bWatchOnly"] in ("1", "true")
        self.manoeuvre = manoeuvres[int(float(probe["m_eManoeuvre"]))]
        self.side = int(float(probe["m_iTurnSide"])) if self.manoeuvre in TURNING else 1
        self.probe = probe


def read_world(config):
    """The trial ships the layers of the config's driving world place, and the manoeuvre seconds, by
    manoeuvre, and the start speed in m/s of the world's trials component."""
    probe_defaults = script_defaults(PROBE)
    manoeuvres = script_enum("CBM_EManoeuvre")
    world = resource_path(config["trials"]["driving_world"])
    if not world:
        raise SystemExit(f"The driving world {config['trials']['driving_world']} is not in the suite.")
    ships, trials = [], None
    for layer in sorted(world.parent.glob(f"{world.stem}_Layers/*.layer")):
        for block in read_file(layer):
            entity_chain = prefab_chain(block)
            if any(root.component(PROBE) for root in entity_chain):
                ships.append(Ship(block, component_attributes(entity_chain, PROBE, probe_defaults)[0], manoeuvres, layer))
            if any(root.component(TRIALS) for root in entity_chain):
                trials = component_attributes(entity_chain, TRIALS, script_defaults(TRIALS))[0]
    if trials is None:
        raise SystemExit(f"No layer of {world.name} holds {TRIALS}.")
    lengths = numbers(trials["m_sManoeuvreSeconds"].strip('"').replace(",", " "))
    seconds = {manoeuvre: length for manoeuvre, length in zip(manoeuvres, lengths) if length > 0}
    return ships, seconds, float(trials["m_fManoeuvreKnots"]) * KNOT


def report(placements, keep_outs, survey, draught, required, separation):
    """Prints each placement's keel clearance and closest approaches, and returns whether all
    keep the required clearance and separation. A placement is (label, name, world points)."""
    good = True
    for label, name, points in placements:
        clearance, where, off = math.inf, None, 0
        for x, z in points:
            height = survey.height(x, z)
            if height is None:
                off += 1
            elif survey.ocean_base - draught - height < clearance:
                clearance, where = survey.ocean_base - draught - height, (x, z)
        near = sorted((closest(points, others, survey.spacing), other) for _, other, others in placements if other != name)
        watched = sorted((closest(points, others, survey.spacing), other) for other, others in keep_outs)
        flags = []
        if clearance < required:
            flags.append(f"keel clearance under {required:.1f} m")
        if off:
            flags.append(f"{off} points off the survey")
        if near and near[0][0] < separation or watched and watched[0][0] < separation:
            flags.append(f"closer than {separation:.0f} m")
        good = good and not flags
        print(label)
        print(f"  keel clearance at least {clearance:.1f} m" + (f", at {where[0]:.0f}, {where[1]:.0f}" if where else ""))
        print("  closest paths: " + (", ".join(f"{other} {distance:.0f} m" for distance, other in near[:2]) or "none")
              + "; closest watch-only ship: " + (", ".join(f"{other} {distance:.0f} m" for distance, other in watched[:1]) or "none"))
        if flags:
            print("  FAILS: " + "; ".join(flags))
    return good


def solve(survey, local, keep_outs, anchor, limit, separation):
    """One home per manoeuvre whose footprint lies on survey cells with every corner at or below
    limit and keeps separation from the other footprints and the keep-outs, as (manoeuvre, turn
    side, heading, column, row) of the survey's grid; SystemExit naming what fits nowhere."""
    masks = survey.deep_rows(limit)
    home_step = max(1, math.ceil(HOME_STEP / survey.spacing - 1e-9))
    offsets = dilation(survey.spacing, separation)
    keep_cells = {survey.cell_key(x, z) + di * CELL_STRIDE + dj for _, points in keep_outs for x, z in points for di, dj in offsets}

    shapes, candidates, domains, deep = {}, [], {}, {}
    for manoeuvre in dict.fromkeys(manoeuvre for manoeuvre, _ in local):
        found = []
        for side in ((1, -1) if manoeuvre in TURNING else (1,)):
            for heading in HEADINGS:
                points = placed(local[(manoeuvre, side)], 0.0, 0.0, heading)
                cells = {(math.floor(x / survey.spacing), math.floor(z / survey.spacing)) for x, z in points}
                keys = {cell_key(i, j) for i, j in cells}
                shapes[(manoeuvre, side, heading)] = (points, keys, {key + di * CELL_STRIDE + dj for key in keys for di, dj in offsets})
                rows = {}
                for i, j in cells:
                    rows.setdefault(j, []).append(i)
                every = sum(1 << i for i in range(0, survey.columns, home_step))
                for j0 in range(0, survey.rows, home_step):
                    mask = every
                    for dj, columns in rows.items():
                        if not 0 <= j0 + dj < survey.rows - 1:
                            mask = 0
                            break
                        for di in columns:
                            mask &= masks[j0 + dj] >> di if di >= 0 else masks[j0 + dj] << -di
                    for i0 in (i for i in range(survey.columns) if mask >> i & 1):
                        x0, z0 = survey.min_x + i0 * survey.spacing, survey.min_z + j0 * survey.spacing
                        found.append((math.hypot(x0 - anchor[0], z0 - anchor[1]), manoeuvre, side, heading, i0, j0))
        # A pool of homes all in one bay would conflict pairwise, so homes of one heading and side
        # keep the separation from each other.
        pool, blocked, spread = [], 0, {}
        for _, _, side, heading, i0, j0 in sorted(found):
            points, keys, _ = shapes[(manoeuvre, side, heading)]
            shift = i0 * CELL_STRIDE + j0
            x0, z0 = survey.min_x + i0 * survey.spacing, survey.min_z + j0 * survey.spacing
            if any(math.hypot(x0 - x, z0 - z) < separation for x, z in spread.get((side, heading), [])):
                continue
            if any(key + shift in keep_cells for key in keys):
                world_points = [(x0 + x, z0 + z) for x, z in points]
                if any(closest(world_points, others, survey.spacing, separation) < separation for _, others in keep_outs):
                    blocked += 1
                    continue
            spread.setdefault((side, heading), []).append((x0, z0))
            pool.append(len(candidates))
            candidates.append((manoeuvre, side, heading, i0, j0))
            if len(pool) == POOL:
                break
        if not pool:
            reason = (f"all {blocked} homes and headings deep enough come within {separation:.0f} m of a watch-only ship" if found else
                      f"no home and heading keeps its footprint over seabed {survey.ocean_base - limit:.1f} m below the ocean base")
            raise SystemExit(f"{manoeuvre} fits nowhere: {reason}. Shorten its seconds in the world's trials component, or survey narrow water more finely.")
        domains[manoeuvre] = pool
        deep[manoeuvre] = len(found)

    compatible_cache = {}

    def compatible(first, second):
        key = (min(first, second), max(first, second))
        if key not in compatible_cache:
            m1, s1, h1, i1, j1 = candidates[first]
            m2, s2, h2, i2, j2 = candidates[second]
            points1, _, dilated = shapes[(m1, s1, h1)]
            points2, keys2, _ = shapes[(m2, s2, h2)]
            shift = (i2 - i1) * CELL_STRIDE + (j2 - j1)
            result = not any(key2 + shift in dilated for key2 in keys2)
            if not result:
                shift_x, shift_z = (i2 - i1) * survey.spacing, (j2 - j1) * survey.spacing
                result = closest(points1, [(x + shift_x, z + shift_z) for x, z in points2], survey.spacing, separation) >= separation
            compatible_cache[key] = result
        return compatible_cache[key]

    order = sorted(domains, key=lambda manoeuvre: (len(domains[manoeuvre]), deep[manoeuvre]))
    failures, nodes = Counter(), 0

    def search(depth, chosen, remaining):
        nonlocal nodes
        if depth == len(order):
            return chosen
        for candidate in remaining[order[depth]]:
            nodes += 1
            if nodes > MAX_NODES:
                return None
            narrowed = {}
            for later in order[depth + 1:]:
                narrowed[later] = [other for other in remaining[later] if compatible(candidate, other)]
                if not narrowed[later]:
                    failures[later] += 1
                    break
            else:
                result = search(depth + 1, chosen + [candidate], {**remaining, **narrowed})
                if result:
                    return result
        return None

    solution = search(0, [], domains)
    if not solution:
        crowded = ", ".join(f"{manoeuvre} ({count})" for manoeuvre, count in failures.most_common(3))
        raise SystemExit(f"No set of homes keeps every footprint {separation:.0f} m from the others after {nodes} tries; the manoeuvres left without a home most often: {crowded}. "
                         "Shorten their seconds in the world's trials component, or lower --separation.")
    return sorted((candidates[index] for index in solution), key=lambda candidate: list(domains).index(candidate[0]))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("boat", help="the boat's config, tools/boats/<boat>.json")
    parser.add_argument("survey", type=Path, help="the seabed.csv of a survey of the driving world's terrain")
    parser.add_argument("--check", action="store_true", help="check the homes the driving world's layers author")
    parser.add_argument("--session", type=Path, help="a previous driving session of the boat")
    parser.add_argument("--margin", type=float, default=5.0, help="metres of keel clearance beyond the probe's shoal clearance (5)")
    parser.add_argument("--separation", type=float, help="metres between footprints (twice the waterplane's length)")
    arguments = parser.parse_args()

    config = load_config(arguments.boat)
    survey = Survey(arguments.survey)
    _, trials_path = trials_prefab(config)
    chain = prefab_chain(read_file(trials_path)[0])
    probe, _ = component_attributes(chain, PROBE, script_defaults(PROBE))
    ships, seconds, start_speed = read_world(config)

    low, high = numbers(probe["m_vWaterplaneMin"]), numbers(probe["m_vWaterplaneMax"])
    step = survey.spacing / 4
    hull = hull_points(probe, step)
    reach = max(math.hypot(x, z) for x, z in hull)
    session = Session(arguments.session, seconds, step, reach) if arguments.session else None
    real, _ = scaled_real_ship(config)
    if session and session.draught:
        draught, draught_source = session.draught, "the session's equilibrium"
    elif real.get("draught_m", {}).get("value") is not None:
        band = real["draught_m"]["value"]
        draught, draught_source = (max(band) if isinstance(band, list) else band), "the top of the real_ship band"
    else:
        rigid_body, _ = component_attributes(chain, "RigidBody", {"CenterOfMass": "0 0 0"})
        draught = float(probe["m_fSettleDepth"]) + numbers(rigid_body["CenterOfMass"])[1] - float(probe["m_fKeelY"])
        draught_source = "the probe's settle depth"
    required = float(probe["m_fShoalClearance"]) + arguments.margin
    separation = arguments.separation if arguments.separation is not None else 2 * (high[2] - low[2])
    paths, sources = manoeuvre_paths(session, real, seconds, start_speed, step, reach)
    lattice = step / 4
    local = {(manoeuvre, side): footprint(paths[manoeuvre], hull, side, lattice) for manoeuvre in seconds for side in ((1, -1) if manoeuvre in TURNING else (1,))}
    keep_outs = [(ship.name, placed(footprint([[(0.0, 0.0, 0.0)]], hull_points(ship.probe, step), 1, lattice), ship.x, ship.z, ship.yaw)) for ship in ships if ship.watch_only]
    driven = [ship for ship in ships if not ship.watch_only]

    print(f"{config['boat']} on {arguments.survey}: survey every {survey.spacing:g} m, ocean base {survey.ocean_base:.2f} m, draught {draught:.2f} m from {draught_source}, "
          f"keel clearance needed {required:.1f} m (shoal clearance {float(probe['m_fShoalClearance']):g} m and margin {arguments.margin:g} m), separation {separation:.0f} m.")
    for manoeuvre in seconds:
        extent = local[(manoeuvre, 1)]
        print(f"{manoeuvre} {seconds[manoeuvre]:g} s from {sources[manoeuvre]}: ahead {min(p[0] for p in extent):.0f} to {max(p[0] for p in extent):.0f} m, "
              f"starboard {min(p[1] for p in extent):.0f} to {max(p[1] for p in extent):.0f} m")

    if arguments.check:
        missing = [ship.name for ship in driven if ship.manoeuvre not in seconds]
        if missing:
            raise SystemExit("The trials component gives no seconds for the manoeuvre of " + ", ".join(missing) + ".")
        placements = [(f"{ship.manoeuvre} {ship.name} at {ship.x:g}, {ship.z:g} heading {ship.yaw:g}" + (f" turn side {ship.side}" if ship.manoeuvre in TURNING else ""),
                       ship.name, placed(local[(ship.manoeuvre, ship.side)], ship.x, ship.z, ship.yaw)) for ship in driven]
        raise SystemExit(0 if report(placements, keep_outs, survey, draught, required, separation) else 1)

    limit = survey.ocean_base - draught - required
    anchors = [(ship.x, ship.z) for ship in ships] or [(survey.min_x + survey.spacing * (survey.columns - 1) / 2, survey.min_z + survey.spacing * (survey.rows - 1) / 2)]
    anchor = (sum(x for x, _ in anchors) / len(anchors), sum(z for _, z in anchors) / len(anchors))
    placements = []
    print()
    for manoeuvre, side, heading, i0, j0 in solve(survey, local, keep_outs, anchor, limit, separation):
        x0, z0 = survey.min_x + i0 * survey.spacing, survey.min_z + j0 * survey.spacing
        names = [ship.name for ship in driven if ship.manoeuvre == manoeuvre]
        y = next((ship.y for ship in driven if ship.manoeuvre == manoeuvre), survey.ocean_base)
        print(f"{manoeuvre} ({', '.join(names) or 'no ship in the layers'})")
        print(f" coords {x0:g} {y:g} {z0:g}")
        print(f" angles 0 {heading:g} 0")
        if manoeuvre in TURNING:
            print(f" {PROBE} m_iTurnSide {side}")
        placements.append((f"{manoeuvre} at {x0:g}, {z0:g} heading {heading:g}" + (f" turn side {side}" if manoeuvre in TURNING else ""), manoeuvre,
                           placed(local[(manoeuvre, side)], x0, z0, heading)))
    print()
    assert report(placements, keep_outs, survey, draught, required, separation), "the solved homes fail their own check"


if __name__ == "__main__":
    main()
