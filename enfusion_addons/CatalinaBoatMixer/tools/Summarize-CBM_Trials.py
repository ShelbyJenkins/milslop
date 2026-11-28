"""Summarize one captured sea or driving trial.

    python Summarize-CBM_Trials.py <session directory>

Reads the session's config snapshot, events and samples. Writes report.md,
metrics.csv and SVG charts under report/. See docs/trials.md for the workflow
and metric definitions.
"""

import csv
import json
import math
import sys
from pathlib import Path

from cbm_session import TrialSession
from cbm_seakeeping import (DRIVING_STAGES, REST_WINDOW_SECONDS, SEAKEEPING, UNDERWAY_SHARE, compare_seakeeping,
                            driving_columns, mean, deviation, peak, seakeeping_metrics, underway_floor)

from cbm_trials_model import (BAND_START_KNOTS, KNOT, MAX_FIT_ZETA, STEADY_FRACTION, TRACE_SECONDS, NativeBuoyancy, PropulsionModel,
                              clamp, scaled_real_ship, solve, stage_rows)

SERIES_COLORS = ["#1f77b4", "#d62728", "#2ca02c", "#9467bd", "#ff7f0e", "#8c564b", "#e377c2", "#17becf"]
EQUILIBRIUM_WINDOW = 10.0
LOAD_WINDOW = 10.0
TAIL_WINDOW = 5.0
#: Seconds at the start of a sea block whose water is held against the whole block's.
BUILD_WINDOW = 10.0
#: A 10 s window of a built sea varies by about a quarter either side of the block, so a build
#: ratio under this means the sea was still building.
BUILD_FLAG = 0.7
#: Relative difference between the ratio over a block's first half and over all of it above
#: which the block is too short for the ratio to settle.
HALF_BLOCK_FLAG = 0.25
#: WMO sea-state code of the trials' calm sea, Nobody's Sea's template 0, which the dedicated server flattens.
CALM_STATE = 0


def sea_text(sea):
    """Words for a sea the trials asked for: its WMO code and the OceanWindSpeed its template gave,
    and the course the runner's -Course set, if any; or the calm sea for None."""
    if not sea or sea.get("state") in (None, CALM_STATE):
        return "the calm sea, sea state 0"
    wind = sea.get("wind")
    text = f"sea state {sea['state']:g}" + ("" if wind is None else f" (OceanWindSpeed {wind:g})")
    if sea.get("course"):
        x, z, heading = (part.strip() for part in sea["course"].split(","))
        text += f" on the course from {x}, {z} heading {heading} degrees"
    return text


def zero_crossing_period(times, values):
    """Mean period between up-crossings of the mean."""
    centre = mean(values)
    crossings = [times[index] for index in range(1, len(values)) if values[index - 1] < centre <= values[index]]
    if len(crossings) < 3:
        return float("nan")
    return (crossings[-1] - crossings[0]) / (len(crossings) - 1)


def wave_heading(rows):
    """Heading in degrees, 0 to 180, of the axis the waves travel along: the principal axis
    of the water gradient at the centre of mass. The opposite heading is the same axis."""
    pairs = [(row["grad_x"], row["grad_z"]) for row in rows if "grad_x" in row and not math.isnan(row["grad_x"])]
    if len(pairs) < 20:
        return float("nan")
    mx = sum(p[0] for p in pairs) / len(pairs)
    mz = sum(p[1] for p in pairs) / len(pairs)
    vxx = sum((p[0] - mx) ** 2 for p in pairs)
    vzz = sum((p[1] - mz) ** 2 for p in pairs)
    vxz = sum((p[0] - mx) * (p[1] - mz) for p in pairs)
    # Angle from +x toward +z, then as a heading, which runs from +z toward +x.
    angle = 0.5 * math.degrees(math.atan2(2 * vxz, vxx - vzz))
    return (90 - angle) % 180


def decay_basis(time, zeta, natural):
    """Free-decay modes of x'' + 2 z w x' + w^2 x = 0 plus a constant rest offset."""
    if zeta < 1 - 1e-9:
        damped = natural * math.sqrt(1 - zeta * zeta)
        envelope = math.exp(-zeta * natural * time)
        return (envelope * math.cos(damped * time), envelope * math.sin(damped * time), 1.0)
    if zeta <= 1 + 1e-9:
        envelope = math.exp(-natural * time)
        return (envelope, time * envelope, 1.0)
    root = math.sqrt(zeta * zeta - 1)
    return (math.exp(-natural * (zeta - root) * time), math.exp(-natural * (zeta + root) * time), 1.0)


def decay_residual(times, values, zeta, natural):
    basis = [decay_basis(time, zeta, natural) for time in times]
    normal = [[sum(b[i] * b[j] for b in basis) for j in range(3)] for i in range(3)]
    rhs = [sum(b[i] * value for b, value in zip(basis, values)) for i in range(3)]
    solution = solve(normal, rhs)
    if solution is None:
        return float("inf")
    return sum((value - sum(c * x for c, x in zip(solution, b))) ** 2 for b, value in zip(basis, values))


def fit_decay(times, values):
    """Grid search for a free decay, damping ratio 0.01 to MAX_FIT_ZETA, period about 0.6 to
    60 s. Returns period, damping ratio and residual RMS, or None when the release barely moved."""
    if len(times) < 20 or max(abs(value) for value in values) < 1e-3:
        return None
    zetas = [0.01 + 0.04 * index for index in range(25)] + [1.0 + 0.2 * index for index in range(21)]
    naturals = [0.1 * (100 ** (index / 59)) for index in range(60)]
    _, best_zeta, best_natural = min((decay_residual(times, values, zeta, natural), zeta, natural) for zeta in zetas for natural in naturals)
    zeta_step = 0.004 if best_zeta < 1 else 0.02
    fine_zetas = [clamp(best_zeta + zeta_step * step, 0.005, MAX_FIT_ZETA) for step in range(-10, 11)]
    fine_naturals = [best_natural * (1 + 0.01 * step) for step in range(-10, 11)]
    residual, zeta, natural = min((decay_residual(times, values, z, n), z, n) for z in fine_zetas for n in fine_naturals)
    return {"period": 2 * math.pi / natural, "zeta": zeta, "at_edge": zeta >= MAX_FIT_ZETA - 1e-6, "rms": math.sqrt(residual / len(times))}


def decay_metrics(rows, column):
    """Fit of one release. The stage's last seconds give the rest value the decay ends at."""
    if not rows:
        return None
    end = rows[-1]["t_stage"]
    rest = mean([row[column] for row in rows if row["t_stage"] >= end - TAIL_WINDOW])
    times = [row["t_stage"] for row in rows]
    values = [row[column] - rest for row in rows]
    return fit_decay(times, values)


def oscillator_response(times, forcing, period, zeta):
    """x'' + 2 z w x' + w^2 x = w^2 f(t), starting at rest on the first forcing value,
    integrated with RK4 over the sample times with the forcing interpolated linearly."""
    natural = 2 * math.pi / period
    x, v = forcing[0], 0.0
    output = [x]
    for index in range(1, len(times)):
        step = times[index] - times[index - 1]
        f0, f1 = forcing[index - 1], forcing[index]
        if step <= 0:
            output.append(x)
            continue

        def acceleration(position, velocity, fraction):
            f = f0 + (f1 - f0) * fraction
            return natural * natural * (f - position) - 2 * zeta * natural * velocity

        k1x, k1v = v, acceleration(x, v, 0)
        k2x, k2v = v + 0.5 * step * k1v, acceleration(x + 0.5 * step * k1x, v + 0.5 * step * k1v, 0.5)
        k3x, k3v = v + 0.5 * step * k2v, acceleration(x + 0.5 * step * k2x, v + 0.5 * step * k2v, 0.5)
        k4x, k4v = v + step * k3v, acceleration(x + step * k3x, v + step * k3v, 1)
        x += step * (k1x + 2 * k2x + 2 * k3x + k4x) / 6
        v += step * (k1v + 2 * k2v + 2 * k3v + k4v) / 6
        output.append(x)
    return output


def formatted(value, digits=2):
    if value is None or (isinstance(value, float) and math.isnan(value)):
        return "n/a"
    return f"{value:.{digits}f}"


def band_text(band, digits=2):
    if band is None:
        return "n/a"
    return f"{formatted(band[0], digits)} to {formatted(band[1], digits)}"


def as_band(value):
    if value is None:
        return None
    if isinstance(value, (int, float)):
        return (float(value), float(value))
    return (float(value[0]), float(value[1]))


def verdict(value, band):
    if value is None or band is None or (isinstance(value, float) and math.isnan(value)):
        return ""
    low, high = band
    if low <= value <= high:
        return "in band"
    reference = high if value > high else low
    if reference == 0:
        return "out"
    return f"{value / reference:.1f}x"


def svg_chart(path, title, y_label, series, x_label="seconds into the block"):
    points = [point for line in series.values() for point in line]
    if not points:
        return
    width, height, margin = 1000, 420, 55
    x_min, x_max = min(p[0] for p in points), max(p[0] for p in points)
    y_min, y_max = min(p[1] for p in points), max(p[1] for p in points)
    if x_max == x_min:
        x_max += 1
    if y_max == y_min:
        y_max += 1

    def sx(x):
        return margin + (x - x_min) / (x_max - x_min) * (width - 2 * margin)

    def sy(y):
        return height - margin - (y - y_min) / (y_max - y_min) * (height - 2 * margin)

    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" font-family="sans-serif" font-size="12">',
             f'<rect width="{width}" height="{height}" fill="white"/>',
             f'<text x="{width / 2}" y="20" text-anchor="middle" font-size="14">{title}</text>',
             f'<line x1="{margin}" y1="{height - margin}" x2="{width - margin}" y2="{height - margin}" stroke="#444"/>',
             f'<line x1="{margin}" y1="{margin}" x2="{margin}" y2="{height - margin}" stroke="#444"/>',
             f'<text x="{width / 2}" y="{height - 12}" text-anchor="middle">{x_label}</text>',
             f'<text x="14" y="{height / 2}" transform="rotate(-90 14 {height / 2})" text-anchor="middle">{y_label}</text>',
             f'<text x="{margin - 6}" y="{height - margin}" text-anchor="end">{y_min:.3g}</text>',
             f'<text x="{margin - 6}" y="{margin + 4}" text-anchor="end">{y_max:.3g}</text>',
             f'<text x="{width - margin}" y="{height - margin + 16}" text-anchor="middle">{x_max:.0f}</text>']
    for index, (label, line) in enumerate(series.items()):
        color = SERIES_COLORS[index % len(SERIES_COLORS)]
        coordinates = " ".join(f"{sx(x):.1f},{sy(y):.1f}" for x, y in line)
        parts.append(f'<polyline fill="none" stroke="{color}" stroke-width="1.2" points="{coordinates}"/>')
        parts.append(f'<text x="{margin + 10}" y="{margin + 14 * (index + 1)}" fill="{color}">{label}</text>')
    parts.append("</svg>")
    path.write_text("\n".join(parts), encoding="utf-8")


def sea_state_line(real, name, hs, relative, game):
    """One bullet comparing a ship's RMS motion in a sea block with the derived band for that
    sea state and heading: heave and pitch in head seas, heave and roll in beam seas."""
    states = real.get("sea_states", {}).get("states", [])
    state = next((entry for entry in states if entry["hs_m"][0] <= hs < entry["hs_m"][1]), None)
    if state is None or math.isnan(relative):
        return ""
    if relative <= 30:
        heading, bands = "head", state["head"]
    elif relative >= 60:
        heading, bands = "beam", state["beam"]
    else:
        return f"- {name}: sea state {state['state']}, waves {formatted(relative, 0)} deg off the bow, between the head and beam bands."
    parts = []
    for key, band in bands.items():
        axis = key.split("_")[0]
        low, high = band
        if key.endswith("_sig_m") or key.endswith("_sig_deg"):
            low, high = low / 2, high / 2
        value = game[axis]
        parts.append(f"{axis} {formatted(value)} against {formatted(low)} to {formatted(high)} {verdict(value, (low, high))}".strip())
    return f"- {name}: sea state {state['state']}, {heading} seas: " + "; ".join(parts) + "."


def unwrap(degrees):
    """Headings made continuous across the +-180 seam."""
    output, offset, previous = [], 0.0, None
    for value in degrees:
        if previous is not None:
            if value - previous > 180:
                offset -= 360
            elif value - previous < -180:
                offset += 360
        output.append(value + offset)
        previous = value
    return output


def track(rows):
    """Distance travelled from the first row along its heading, and to its starboard."""
    x0, z0, yaw = rows[0]["x"], rows[0]["z"], math.radians(rows[0]["yaw"])
    ahead, starboard = (math.sin(yaw), math.cos(yaw)), (math.cos(yaw), -math.sin(yaw))
    return [((row["x"] - x0) * ahead[0] + (row["z"] - z0) * ahead[1], (row["x"] - x0) * starboard[0] + (row["z"] - z0) * starboard[1]) for row in rows]


def crossing_time(times, values, target):
    """First time the series crosses target from either side, linearly interpolated."""
    for index in range(1, len(values)):
        a, b = values[index - 1], values[index]
        if (a - target) * (b - target) <= 0 and a != b:
            return times[index - 1] + (target - a) / (b - a) * (times[index] - times[index - 1])
    return float("nan")


def driving_metrics(rows, start_speed, model_top=float("nan")):
    """What each manoeuvre measured, nan where it ended too soon to show. An unlevelled ahead
    run reads time and distance to 90 percent of model_top, the propulsion model's top speed."""
    measured = {}
    ahead = stage_rows(rows, "AHEAD")
    if ahead:
        times = [row["t_stage"] for row in ahead]
        speeds = [row["surge"] for row in ahead]
        end_speed = mean([row["surge"] for row in ahead if row["t_stage"] >= times[-1] - 10])
        earlier = mean([row["surge"] for row in ahead if times[-1] - 40 <= row["t_stage"] < times[-1] - 30])
        levelled = end_speed > 0 and not math.isnan(earlier) and (end_speed - earlier) < 0.01 * end_speed
        distances = [along for along, _ in track(ahead)]
        measured["max_speed_kn"] = end_speed / KNOT if levelled else float("nan")
        top = end_speed if levelled else model_top
        if not math.isnan(top):
            time = crossing_time(times, speeds, 0.9 * top)
            measured["time_to_90_percent_s"] = time
            measured["distance_to_90_percent_m"] = interpolate(times, distances, time)
    coast = stage_rows(rows, "COAST")
    if coast:
        measured["coast_20_to_10_kn_s"] = crossing_time([row["t_stage"] for row in coast], [row["surge"] for row in coast], 0.5 * start_speed)
    stop = stage_rows(rows, "CRASH_STOP")
    if stop:
        times = [row["t_stage"] for row in stop]
        time = crossing_time(times, [row["surge"] for row in stop], 0.0)
        measured["crash_stop_time_s"] = time
        measured["crash_stop_distance_m"] = interpolate(times, [along for along, _ in track(stop)], time)
    turn = stage_rows(rows, "TURN")
    if turn:
        times = [row["t_stage"] for row in turn]
        headings = unwrap([row["yaw"] for row in turn])
        change = [heading - headings[0] for heading in headings]
        steady = [index for index, time in enumerate(times) if time >= times[-1] * (1 - STEADY_FRACTION)]
        rate = (change[steady[-1]] - change[steady[0]]) / (times[steady[-1]] - times[steady[0]]) if len(steady) > 1 else float("nan")
        measured["turn_rate_deg_s"] = abs(rate)
        measured["turn_side"] = math.copysign(1, rate) if rate else 0.0
        transfer = [across for _, across in track(turn)]
        half_circle = crossing_time(times, [abs(value) for value in change], 180.0)
        if not math.isnan(half_circle):
            measured["tactical_diameter_m"] = abs(interpolate(times, transfer, half_circle))
        else:
            speed = mean([turn[index]["speed"] for index in steady])
            measured["tactical_diameter_fit_m"] = 2 * speed / math.radians(abs(rate)) if rate else float("nan")
        measured["turn_speed_ratio"] = mean([turn[index]["speed"] for index in steady]) / turn[0]["speed"] if turn[0]["speed"] > 0 else float("nan")
        measured["turn_heel_steady_deg"] = abs(mean([turn[index]["roll"] for index in steady]))
        measured["turn_heel_initial_deg"] = max(abs(row["roll"]) for row in turn if row["t_stage"] <= 60)
    backing = stage_rows(rows, "ASTERN_TURN")
    if backing:
        times = [row["t_stage"] for row in backing]
        headings = unwrap([row["yaw"] for row in backing])
        change = [heading - headings[0] for heading in headings]
        steady = [index for index, time in enumerate(times) if time >= times[-1] * (1 - STEADY_FRACTION)]
        rate = (change[steady[-1]] - change[steady[0]]) / (times[steady[-1]] - times[steady[0]]) if len(steady) > 1 else float("nan")
        speed = mean([backing[index]["speed"] for index in steady])
        measured["astern_turn_rate_deg_s"] = abs(rate)
        measured["astern_turn_speed_kn"] = speed / KNOT
        half_circle = crossing_time(times, [abs(value) for value in change], 180.0)
        if not math.isnan(half_circle):
            measured["astern_tactical_diameter_m"] = abs(interpolate(times, [across for _, across in track(backing)], half_circle))
        else:
            measured["astern_tactical_diameter_fit_m"] = 2 * speed / math.radians(abs(rate)) if rate else float("nan")
    astern = stage_rows(rows, "ASTERN")
    if astern:
        end = astern[-1]["t_stage"]
        end_speed = -mean([row["surge"] for row in astern if row["t_stage"] >= end - 10])
        earlier = -mean([row["surge"] for row in astern if end - 40 <= row["t_stage"] < end - 30])
        levelled = end_speed > 0 and not math.isnan(earlier) and (end_speed - earlier) < 0.01 * end_speed
        measured["astern_speed_kn"] = end_speed / KNOT if levelled else float("nan")
    spin = stage_rows(rows, "SPIN")
    if spin:
        times = [row["t_stage"] for row in spin]
        headings = unwrap([row["yaw"] for row in spin])
        steady = [index for index, time in enumerate(times) if time >= times[-1] * (1 - STEADY_FRACTION)]
        measured["spin_rate_deg_s"] = abs(headings[steady[-1]] - headings[steady[0]]) / (times[steady[-1]] - times[steady[0]]) if len(steady) > 1 else float("nan")
    return measured


def interpolate(xs, ys, x):
    if math.isnan(x):
        return float("nan")
    for index in range(1, len(xs)):
        if xs[index - 1] <= x <= xs[index] and xs[index] != xs[index - 1]:
            return ys[index - 1] + (x - xs[index - 1]) / (xs[index] - xs[index - 1]) * (ys[index] - ys[index - 1])
    return float("nan")


def read_cargo(path):
    """Cargo rows keyed by (slot, index) in time order."""
    cargo = {}
    if not path.exists():
        return cargo
    with path.open(newline="", encoding="utf-8") as handle:
        for row in csv.DictReader(handle):
            if not row.get("state"):
                continue
            key = (int(row["slot"]), int(row["index"]))
            parsed = {"run_s": float(row["run_s"]), "stage": row["stage"], "state": row["state"]}
            for column in ("x", "y", "z", "heading", "up_y", "slip"):
                parsed[column] = float(row[column]) if row[column] else float("nan")
            cargo.setdefault(key, []).append(parsed)
    return cargo


def seakeeping_report(lines, metric_rows, columns, samples, real, limits, rest_limits, driving_sea):
    """The Seakeeping section: each variant's SEAKEEPING quantities under way and at rest, as
    UNDERWAY_STAGES, UNDERWAY_SHARE and rest_rows define them, beside the config's limits under
    way and its rest limits at rest."""
    limited = bool(limits or rest_limits)
    results, counts, waiting, stages = compare_seakeeping(columns, samples, real)
    floor = underway_floor(real)
    threshold = (f"{100 * UNDERWAY_SHARE:.0f} percent of the variant's top speed" if floor is None else
                 f"{floor / KNOT:.1f} kn, {100 * UNDERWAY_SHARE:.0f} percent of the real boat's lowest top speed at the built size")
    windows = []
    if "AHEAD" in stages:
        windows.append("the complete ahead order from its first sample, including engine startup, wave climbs, slowdowns and any coast after an engine stop")
    if "TURN" in stages:
        windows.append(f"the turn from its first crossing of {threshold}, including subsequent slowdowns")
    lines += ["## Seakeeping", "",
              f"How each variant rode in the sea its manoeuvres ran in, {sea_text(driving_sea)}, using only manoeuvres shared by every variant. "
              f"Under way includes {' and '.join(windows) or 'no shared ahead or turn manoeuvre'}; "
              f"at rest the final {REST_WINDOW_SECONDS:g} seconds of the stage before its manoeuvre, {', '.join(sorted(waiting)).lower().replace('_', ' ') or 'none'}. "
              "Keel dry is the share of rows with the keel under the centre of mass out of the water, bow top and transom top under the share with the stem head or the transom's top under it, bow top under max and transom top under max how deep the stem head and the transom's top went, "
              "aft deck under max the deepest immersion of the authored aft working or flight-deck points, separate from a stern-gate sill intended to admit water (n/a when no points were authored), transom keel dry the share with the transom's bottom out of it, bow lift off the share with a forward keel point above water the sea is rising under and the largest such gap, and airborne the share with none of the buoyancy component's six lift points in it. "
              "Free fall is the share of tenths of a second in which the centre of mass accelerated downward by at least 85 percent of gravity, from its vertical velocity row to row, and the longest such episode; moving-water drag can also meet this threshold while the hull remains wet. "
              "The slam is the largest upward acceleration over a tenth of a second measured the same way, the hardest landing. "
              "Skips per min counts intervals shorter than 0.35 s with all queried native lift points dry; this proxy can include flat or faulty contact queries. Short freefall episodes per min counts body-acceleration episodes shorter than 0.35 s at the 85 percent gravity threshold, per minute of valid acceleration samples. Neither count alone proves airborne motion. "
              "Submerged is the share of rows with the stem head, the gunwale amidships and the transom's top all under the water, the whole boat, how far under the highest of them went, and the longest time before one came back out. "
              "Pitch and roll give the standard deviation and the largest angle either way, the vertical acceleration of the centre of mass without gravity its RMS and its largest single-step value, heave the standard deviation of the centre of mass's depth, and engine stops how often the engine went off after running, the sea drowning it. "
              "n/a is a quantity the probe did not record or a variant with no row under way.", ""]
    if limited:
        lines += ["The limit column holds the config's seakeeping limits, which apply under way, and its rest limits, which apply at rest; a value over its limit shows how many times the limit it is, or over for a limit of 0.", ""]
    header = "| quantity | " + ("limit | " if limited else "") + " | ".join(columns) + " |"
    lines += [header, "|---|" + ("---|" if limited else "") + "---|" * len(columns)]
    lead = "| " if limited else ""
    lines.append("| top speed kn | " + lead + " | ".join(formatted(counts[name][0] / KNOT, 1) for name in columns) + " |")
    lines.append("| rows under way / at rest | " + lead + " | ".join(f"{counts[name][1]} / {counts[name][2]}" for name in columns) + " |")
    for suffix in ("underway", "rest"):
        for key, digits in SEAKEEPING.items():
            limit = (limits if suffix == "underway" else rest_limits).get(key)
            cells = []
            for name, column in columns.items():
                value = results[name][suffix][key]
                cell = formatted(value, digits)
                if limit is not None and not math.isnan(value):
                    cell += " within" if value <= limit else (f" {value / limit:.1f}x" if limit > 0 else " over")
                cells.append(cell)
                metric_rows.append({"slot": " ".join(str(slot) for slot in column["slots"]), "ship": name, "sea": "driving", "metric": f"{key}_{suffix}",
                                    "measured": value, "predicted": None, "real_low": None, "real_high": None})
            lines.append(f"| {key}_{suffix} | " + (f"{'' if limit is None else f'{limit:g}'} | " if limited else "") + " | ".join(cells) + " |")
    lines.append("")


def driving_report(lines, metric_rows, real, ships, thrusts, cargo_events, samples, cargo, schedule, label, report_directory, seakeeping, driving_sea):
    targets = real.get("manoeuvring", {})
    start_speed = float(schedule.get("knots", 20)) * KNOT
    ahead_starts = {int(event["slot"]): event["start_speed"] for event in cargo_events
                    if event.get("event") == "manoeuvre" and event.get("stage") == "AHEAD"
                    and math.isfinite(event.get("start_speed", float("nan")))}
    for slot, rows in samples.items():
        ahead = stage_rows(rows, "AHEAD")
        if ahead and slot not in ahead_starts:
            ahead_starts[slot] = (start_speed if schedule.get("ahead_at_speed") == 1 else 0.0
                                 if schedule.get("ahead_at_speed") == 0 else ahead[0]["surge"])
    starts = list(ahead_starts.values())
    if starts and all(abs(speed) < 0.05 * KNOT for speed in starts):
        ahead_start = "rest"
    elif starts and max(starts) - min(starts) < 0.05 * KNOT:
        ahead_start = f"{formatted(mean(starts) / KNOT, 1)} kn"
    else:
        ahead_start = "the recorded starting speeds"
    sea = f"in {sea_text(driving_sea)}"
    lines += ["## Driving", "",
              f"Each ship runs one manoeuvre from its home position {sea}, all at the same time, and the ships of one variant make one column. Ahead starts from {ahead_start}; astern, spin and the astern turn start from rest, the coast, crash stop and turn from {formatted(start_speed / KNOT, 0)} kn. "
              "Cells show measured / propulsion model where both are available; the model is fitted to the variant's straight manoeuvres. Measured ahead time and distance begin at the recorded starting speed; the model's ahead predictions begin at rest at full power. A measured n/a means the manoeuvre ended before the quantity showed; ahead and astern speeds count as measured only once the speed has levelled, and until then the time and distance to 90 percent are measured to 90 percent of the model's top speed.",
              ""]
    order = ["ahead_start_speed_kn", "max_speed_kn", "time_to_90_percent_s", "distance_to_90_percent_m", "coast_20_to_10_kn_s", "crash_stop_distance_m", "crash_stop_time_s",
             "astern_speed_kn", "tactical_diameter_m", "turn_rate_deg_s", "turn_speed_ratio", "turn_heel_steady_deg", "turn_heel_initial_deg", "spin_rate_deg_s",
             "astern_tactical_diameter_m", "astern_turn_rate_deg_s", "astern_turn_speed_kn"]
    watched = [slot for slot in sorted(samples) if ships.get(slot, {}).get("watch_only") == 1]
    columns, repeated = driving_columns(ships, samples)
    for slot, stages in repeated:
        lines += [f"{label(slot)} repeats {', '.join(sorted(stages))} for its variant; the columns use the first ship that ran it.", ""]
    results, models = {}, {}
    for name, column in columns.items():
        model = PropulsionModel.fit(column["rows"])
        models[name] = model
        results[name] = driving_metrics(column["rows"], start_speed, model.terminal(model.ahead) if model else float("nan"))
        results[name]["ahead_start_speed_kn"] = mean([ahead_starts[slot] / KNOT for slot in column["slots"] if slot in ahead_starts])
        if model:
            for key, value in model.predictions(start_speed).items():
                results[name]["model_" + key] = value
    lines += ["| quantity | real | " + " | ".join(columns) + " |", "|---|---|" + "---|" * len(columns)]
    for key in order:
        band = as_band(targets.get(key, {}).get("value")) if key in targets else None
        cells = []
        for name, column in columns.items():
            value = results[name].get(key, float("nan"))
            model_value = results[name].get("model_" + key)
            if key == "tactical_diameter_m" and math.isnan(value) and "tactical_diameter_fit_m" in results[name]:
                model_value = results[name]["tactical_diameter_fit_m"]
            if key == "astern_tactical_diameter_m" and math.isnan(value) and "astern_tactical_diameter_fit_m" in results[name]:
                model_value = results[name]["astern_tactical_diameter_fit_m"]
            shown = value if not math.isnan(value) else (model_value if model_value is not None else float("nan"))
            digits = 2 if key in ("turn_rate_deg_s", "turn_speed_ratio", "spin_rate_deg_s", "astern_turn_rate_deg_s") else (1 if key.endswith("_kn") or key.endswith("_deg") else 0)
            cell = f"{formatted(value, digits)}"
            if model_value is not None:
                cell += f" / {formatted(model_value, digits)}"
            cells.append(f"{cell} {verdict(shown, band)}".strip())
            metric_rows.append({"slot": " ".join(str(slot) for slot in column["slots"]), "ship": name, "sea": "driving", "metric": key, "measured": value, "predicted": model_value,
                                "real_low": band[0] if band else None, "real_high": band[1] if band else None})
        lines.append(f"| {key} | {band_text(band, 2 if band and band[1] < 5 else 0)} | " + " | ".join(cells) + " |")
    lines.append("")

    lines += ["The propulsion model per variant, in the ship's own terms: accelerations in m/s2 at full ahead and full astern, drag coefficients per metre (quadratic) and per second (linear), and the speed-trace fit's RMS residual in m/s. "
              f"It follows the first {TRACE_SECONDS:g} seconds of the straight traces and their recorded signed power, including startup, ending the crash-stop trace at its first stop if it occurs within that window. "
              "In waves it approximates the captured traces rather than establishing a calm-water calibration. Incomplete straight-manoeuvre or power telemetry gives no model. The helm columns show the ahead manoeuvre's gear, engine speed and the simulation's own throttle and steering once under way, and the side the turn went to against the rudder order. A boat pushed by outboards gives where they were after the thrusts: with no thrust points, its steering thrust does nothing.",
              "",
              "| variant | thrust fwd / rev / steer | ahead m/s2 | astern m/s2 | k 1/m | c 1/s | rms m/s | gear | rpm | sim throttle | sim steering | turned |",
              "|---|---|---|---|---|---|---|---|---|---|---|---|"]
    for name, column in columns.items():
        model, thrust = models[name], thrusts.get(column["slots"][0], {})
        ahead = [row for row in stage_rows(column["rows"], "AHEAD") if row["t_stage"] >= 5]
        turn = [row for row in stage_rows(column["rows"], "TURN") if row["t_stage"] >= 5]
        middle = ahead[len(ahead) // 2] if ahead else {}
        turned = results[name].get("turn_side")
        rudder = turn[0]["rudder"] if turn else float("nan")
        side = "n/a" if turned is None else ("starboard" if turned > 0 else "port")
        ordered = "n/a" if math.isnan(rudder) else ("starboard" if rudder > 0 else "port")
        model_cells = [formatted(model.ahead, 4), formatted(model.astern, 4), f"{model.quadratic:.2e}", f"{model.linear:.2e}", formatted(model.rms, 4)] if model else ["n/a"] * 5
        outboards = "".join(f"; outboard {point.replace(':', ' ')}" for point in str(thrust.get("outboards", "")).split(";") if point.count(":") == 2)
        lines.append(f"| {name} | {thrust.get('forward')} / {thrust.get('reverse')} / {thrust.get('steering')}{outboards} | " + " | ".join(model_cells)
                     + f" | {formatted(middle.get('gear', float('nan')), 0)} | {formatted(middle.get('rpm', float('nan')), 0)} | {formatted(middle.get('sim_throttle', float('nan')), 2)} | {formatted(turn[len(turn) // 2]['sim_steering'] if turn else float('nan'), 2)} | {side}, ordered {ordered} |")
        if model:
            for metric, value in (("thrust_ahead_ms2", model.ahead), ("thrust_astern_ms2", model.astern), ("drag_quadratic_per_m", model.quadratic), ("drag_linear_per_s", model.linear)):
                metric_rows.append({"slot": " ".join(str(slot) for slot in column["slots"]), "ship": name, "sea": "driving", "metric": metric, "measured": value, "predicted": None, "real_low": None, "real_high": None})
    lines.append("")

    guards = [event for event in cargo_events if event.get("event") == "guard"]
    if guards:
        lines += ["Shoal guard: " + "; ".join(f"{label(int(event['slot']))} in {event['stage']} at {formatted(event['t'], 0)} s with {formatted(event['clearance'], 1)} m under the keel" for event in guards) + ". The guard closes the throttle, so the manoeuvre's later numbers are a coast.", ""]

    chart = {name: [(row["t_stage"], row["surge"] / KNOT) for row in stage_rows(column["rows"], "AHEAD")] for name, column in columns.items()}
    svg_chart(report_directory / "driving_ahead.svg", f"Speed ahead at full ahead from {ahead_start}", "knots", chart)
    chart = {name: [(across, along) for along, across in track(turn)] for name, column in columns.items() if (turn := stage_rows(column["rows"], "TURN"))}
    svg_chart(report_directory / "driving_turn.svg", "Turning circle at full ahead and full rudder: metres ahead (up) and to starboard (right) of the start", "metres ahead", chart, x_label="metres to starboard")
    chart = {name: [(across, along) for along, across in track(backing)] for name, column in columns.items() if (backing := stage_rows(column["rows"], "ASTERN_TURN"))}
    svg_chart(report_directory / "driving_astern_turn.svg", "Turning circle at full astern and full rudder: metres ahead (up) and to starboard (right) of the start", "metres ahead", chart, x_label="metres to starboard")
    lines += ["![speed ahead](driving_ahead.svg)", "", "![turning circles](driving_turn.svg)", "", "![astern turning circles](driving_astern_turn.svg)", ""]

    recorded_ends = any("lift_wet" in rows[0] for rows in samples.values() if rows)
    if columns and (recorded_ends or driving_sea):
        seakeeping_report(lines, metric_rows, columns, samples, real, (seakeeping or {}).get("limits", {}), (seakeeping or {}).get("rest_limits", {}), driving_sea)

    if watched:
        lines += ["## Resting where authored", "",
                  "Ships the trials only watch, left where the world places them, afloat over the 30 s before the probe destroys them and wrecked over the run's last 30 s: the centre of mass's depth below the water (a free-floating hull settles at the equilibrium the other ships measured), the keel's clearance above the highest seabed under the centre of mass and half a hull length fore and aft (0 or less means the keel rests on it), the position's drift from where the ship first settled, the attitude, and how many physics contacts each sample saw.",
                  "",
                  "| ship | state | CoM depth m | floating equilibrium m | keel clearance m | drift m | pitch deg | roll deg | contacts per sample |", "|---|---|---|---|---|---|---|---|---|"]
        floating = mean([event["com_depth"] for event in cargo_events if event.get("event") == "equilibrium" and int(event["slot"]) not in watched])
        destroyed = {int(event["slot"]): event["run_s"] for event in cargo_events if event.get("event") == "destroyed" and event.get("state") == "DESTROYED"}
        for slot in watched:
            rows = samples[slot]
            settled = next((row for row in rows if row["stage"] == "SETTLE"), rows[0])
            windows = []
            if slot in destroyed:
                windows.append(("afloat", [row for row in rows if destroyed[slot] - 30 <= row["run_s"] < destroyed[slot]]))
                windows.append(("wrecked", [row for row in rows if row["run_s"] >= rows[-1]["run_s"] - 30]))
            else:
                windows.append(("afloat", [row for row in rows if row["run_s"] >= rows[-1]["run_s"] - 30]))
            for state, tail in windows:
                if not tail:
                    continue
                drift = max(math.hypot(row["x"] - settled["x"], row["z"] - settled["z"]) for row in tail)
                lines.append(f"| {label(slot)} | {state} | {formatted(mean([row['depth'] for row in tail]), 2)} | {formatted(floating, 2)} | {formatted(mean([row['seabed_clearance'] for row in tail]), 2)} | {formatted(drift, 2)} | {formatted(mean([row['pitch'] for row in tail]), 2)} | {formatted(mean([row['roll'] for row in tail]), 2)} | {formatted(mean([row['contacts'] for row in tail]), 1)} |")
        lines.append("")

    if cargo:
        lines += ["## Deck cargo", "",
                  "Each vehicle rides the manoeuvre of the ship that carries it. The columns give its pose in the ship's frame over that manoeuvre: how far it slid across the deck, how far it moved up or down, its smallest up-axis component (1 is upright) and its fastest speed relative to the deck under it. Cargo on a ship placed at speed for its manoeuvre is removed first, because a vehicle teleported onto a moving deck keeps none of its velocity.",
                  "",
                  "| ship | cargo | mass t | slid m | vertical range m | min up | max slip m/s | state |", "|---|---|---|---|---|---|---|---|"]
        spawned = {(int(event["slot"]), int(event["index"])): event for event in cargo_events if event.get("event") == "cargo" and "mass" in event}
        for (slot, index), rows in sorted(cargo.items()):
            driving = [row for row in rows if row["stage"] in DRIVING_STAGES and row["state"] == "ok"]
            deleted = any(row["state"] == "deleted" for row in rows)
            event = spawned.get((slot, index), {})
            name = str(event.get("prefab", index)).split("/")[-1].replace(".et", "")
            if not driving:
                lines.append(f"| {label(slot)} | {name} | {formatted(event.get('mass', float('nan')) / 1000, 1)} | n/a | n/a | n/a | n/a | {'deleted' if deleted else 'no rows'} |")
                continue
            first = driving[0]
            slid = max(math.hypot(row["x"] - first["x"], row["z"] - first["z"]) for row in driving)
            vertical = max(row["y"] for row in driving) - min(row["y"] for row in driving)
            lines.append(f"| {label(slot)} | {name} | {formatted(event.get('mass', float('nan')) / 1000, 1)} | {formatted(slid, 2)} | {formatted(vertical, 2)} | {formatted(min(row['up_y'] for row in driving), 3)} | {formatted(max(row['slip'] for row in driving), 2)} | {'deleted' if deleted else 'ok'} |")
            for metric, value in (("cargo_slid_m", slid), ("cargo_vertical_m", vertical)):
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": "driving", "metric": f"{metric}_{index}", "measured": value, "predicted": None, "real_low": None, "real_high": None})
        lines.append("")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    session = Path(sys.argv[1])
    captured = TrialSession(session)
    manifest, boat = captured.manifest, captured.config
    real, band_ratio = scaled_real_ship(boat)
    events, errors = captured.events, captured.errors
    run_directory = captured.run_directory
    samples, dropped = captured.samples, captured.dropped
    cargo = read_cargo(run_directory / "cargo.csv")
    report_directory = session / "report"
    report_directory.mkdir(exist_ok=True)
    # Effective readbacks are a per-run reference snapshot; later production edits
    # do not rewrite what actually ran. The config and source hashes are captured
    # separately by the runner.
    (report_directory / "comparison.json").write_text(json.dumps(
        {"run_id": manifest["runId"], "boats": [e for e in events if e.get("event") in
         ("ship", "readback", "thrust", "reserve", "reserve_activity")]}, indent=2) + "\n", encoding="utf-8")

    ships, readbacks, thrusts, seas, schedule = {}, {}, {}, {}, {}
    outcome = "incomplete"
    for event in events:
        kind = event.get("event")
        if kind == "ship":
            ships[int(event["slot"])] = event
        elif kind == "schedule":
            schedule = event
        elif kind == "thrust":
            thrusts[int(event["slot"])] = event
        elif kind == "readback" and event.get("result") == "OK":
            readbacks[int(event["slot"])] = event
        elif kind == "sea" and "index" in event:
            seas[int(event["index"])] = {"state": event.get("state"), "wind": event.get("wind") if isinstance(event.get("wind"), float) else None}
        elif kind == "complete":
            outcome = "complete"
        elif kind == "failed":
            outcome = "failed: " + str(event.get("reason"))

    displacement = real["displacement_t"]["value"]
    draught = as_band(real["draught_m"]["value"])
    freeboard = as_band(real["freeboard_m"]["value"])
    sag_band = as_band(real["sag_cm_per_t"]["value"])
    heel_band = as_band(real["heel_deg_per_t_at_deck_edge"]["value"])
    targets = {axis: {"period": as_band(real[axis]["period_s"]), "zeta": as_band(real[axis]["zeta"])} for axis in ("heave", "roll", "pitch")}

    lines = [f"# {boat['boat']} {manifest['trial'].lower()} trials {manifest['runId']}", "", f"Outcome: {outcome}. Git revision {manifest.get('revision')}."]
    if manifest.get("sourceChanges"):
        lines.append("Uncommitted trial or add-on sources: " + "; ".join(manifest["sourceChanges"]) + ".")
    if dropped:
        lines.append(f"Dropped {dropped} cut-off sample rows.")
    if errors:
        lines.append(f"Script errors in console.log: {len(errors)}; first: `{errors[0]}`")
    mismatches = captured.contact_mismatches
    if mismatches:
        slots = ", ".join(str(int(event["slot"])) for event in mismatches)
        lines.append(f"Unsuitable for tuning: native water contact disagreed with the sampled sea on slots {slots}. Inspect the run and repeat with one boat.")
    if captured.surface_gaps:
        lines.append("Unsuitable for tuning: the ocean query abruptly became flat across the hull in a moving sea. Inspect the ocean material before changing the boat tune.")
    unrestarted = [stop for stop in captured.engine_stops if stop["restart_s"] is None]
    restarted = [stop for stop in captured.engine_stops if stop["restart_s"] is not None]
    if unrestarted:
        stops = "; ".join(f"slot {stop['slot']} at {formatted(stop['run_s'], 1)} s" for stop in unrestarted)
        lines.append(f"Unsuitable for propulsion calibration: the engine stopped under way and did not run again ({stops}). "
                     "The coast after the stop remains in the seakeeping comparison so a drowned candidate is not discarded from the evidence; "
                     "its reduced speed or slam is not evidence of improved powered handling.")
    if restarted:
        stops = "; ".join(f"slot {stop['slot']} at {formatted(stop['run_s'], 1)} s for {formatted(stop['restart_s'] - stop['run_s'], 1)} s" for stop in restarted)
        lines.append(f"The engine stopped under way and was started again ({stops}). A stop in a compared under-way manoeuvre (ahead or turn) stays in the seakeeping measurements, the burial that drowned the engine and the coast after it, and counts in engine_stops; stops in other manoeuvres are reported here only.")
    if band_ratio != 1:
        scaling = (f"The real_ship bands describe the model at scale {real.get('bands_scale', {}).get('value', 1):g} and stand here Froude-scaled by {band_ratio:g} to the boat as built: "
                   "lengths by that ratio, times, periods and speeds by its square root, the displacement by its cube, the sag per tonne by its inverse square, the heel per tonne by its inverse cube and turn rates by its inverse square root.")
        if schedule.get("programme") == "DRIVING":
            scaling += (f" The coast, crash stop and turn bands so start from {BAND_START_KNOTS * math.sqrt(band_ratio):.1f} kn, "
                        f"and these trials started those manoeuvres from {formatted(float(schedule.get('knots', 20)), 1)} kn.")
        lines.append(scaling)
    lines.append("")
    metric_rows = []

    # The manoeuvres ran in the driving sea the trials asked for as sea 1, or in the calm sea; where
    # the log has no sea 1, the manifest holds the code the runner passed, with no wind for it.
    driving_sea = seas.get(1)
    if driving_sea is None:
        try:
            driving_sea = {"state": int(manifest.get("drivingSea")), "wind": None}
        except (TypeError, ValueError):
            driving_sea = None
    if driving_sea and driving_sea.get("state") in (None, CALM_STATE):
        driving_sea = None
    if driving_sea and manifest.get("course"):
        driving_sea = dict(driving_sea, course=manifest["course"])

    def label(slot):
        ship = ships.get(slot, {})
        if schedule.get("programme") == "DRIVING" and ship.get("watch_only") != 1:
            return f"{ship.get('variant', slot)}, {str(thrusts.get(slot, {}).get('manoeuvre', 'no manoeuvre')).lower().replace('_', ' ')}"
        return f"{ship.get('variant', slot)} heading {formatted(ship.get('yaw', float('nan')), 0)}"

    lines += ["## Ships", "", "| ship | mass t | centre of mass | buoyancy | depth offset | apply distance | box scale | linear | angular |", "|---|---|---|---|---|---|---|---|---|"]
    for slot in sorted(ships):
        ship, readback = ships[slot], readbacks.get(slot, {})
        lines.append(f"| {label(slot)} | {formatted(ship['mass'] / 1000, 1)} | {ship['com']} | {readback.get('buoyancy')} | {readback.get('depth_offset')} | {readback.get('apply_distance_scale')} | {readback.get('box_scale')} | {readback.get('linear')} | {readback.get('angular')} |")
    lines.append("")

    if schedule.get("programme") == "DRIVING":
        from cbm_seakeeping import motion_events, UNDERWAY_STAGES
        cycles = [dict(event, variant=label(slot)) for slot, rows in samples.items()
                  if ships.get(slot, {}).get("watch_only") != 1
                  for event in motion_events([r for r in rows if r["stage"] in UNDERWAY_STAGES])]
        (report_directory / "motion-events.json").write_text(json.dumps(
            {"water_quality_valid": not (mismatches or captured.surface_gaps), "events": cycles}, indent=2) + "\n", encoding="utf-8")
        lines += ["Motion events: [entry, emergence and crest traces](motion-events.json). "
                  "Only cycles with observed entry, exit and 0.5 s follow-through contribute to event scores; "
                  "incomplete cycles remain in the trace. Crest traces require loss and recovery of queried native lift-point contact; "
                  "they are proxies, not independent proof of flight or wave-crest position.", ""]
        response_cases = boat.get("native_buoyancy", {}).get("response_requirements", [])
        screened_rise = [value for case in response_cases
                         for value in (case.get("rise_ms", [0]) if isinstance(case.get("rise_ms", [0]), list)
                                       else [case["rise_ms"]])]
        if screened_rise:
            low, high = min(screened_rise), max(screened_rise)
            coverage_lines = []
            for slot, rows in samples.items():
                if not str(ships.get(slot, {}).get("variant", "")).startswith("native_"):
                    continue
                speeds = [r["vy"] for r in rows if r["stage"] in UNDERWAY_STAGES and math.isfinite(r.get("vy", math.nan))]
                if speeds:
                    outside = 100 * sum(not low <= speed <= high for speed in speeds) / len(speeds)
                    coverage_lines.append(f"| {label(slot)} | {min(speeds):.2f} | {max(speeds):.2f} | {outside:.1f} |")
            if coverage_lines:
                lines += [f"Native force screens sampled vertical speeds from {low:g} to {high:g} m/s. "
                          "Rows outside that range were not screened. Being inside this one-axis range does not establish "
                          "coverage of the full attitude/water/velocity state or validate a recovery trajectory.", "",
                          "| ship | minimum vy m/s | maximum vy m/s | rows outside range % |",
                          "|---|---|---|---|"] + coverage_lines + [""]
        driving_report(lines, metric_rows, real, ships, thrusts, events, samples, cargo, schedule, label, report_directory, boat.get("seakeeping"), driving_sea)
        write_outputs(report_directory, lines, metric_rows)
        return

    if schedule.get("calm_block") == 0:
        step = f" for the tuning step {manifest['step']}" if manifest.get("step") else ""
        lines += ["## Calm water", "", f"The trials ran no calm block{step}: the ships settled in the first sea while it built.", ""]
    else:
        calm_water_report(lines, metric_rows, samples, ships, readbacks, real, targets, draught, freeboard, sag_band, heel_band, label)
    seas_report(lines, metric_rows, samples, ships, seas, boat, real, targets, label, report_directory)
    write_outputs(report_directory, lines, metric_rows)


def calm_water_report(lines, metric_rows, samples, ships, readbacks, real, targets, draught, freeboard, sag_band, heel_band, label):
    lines += ["## Calm water", "",
              "Each cell is measured / predicted by the native formula, then the real ship's value or band and how far the measurement lies outside it.",
              "",
              "| ship | draught m | freeboard m | heave period s | heave zeta | roll period s | roll zeta | pitch period s | pitch zeta | sag cm/t | heel deg/t at deck edge | under load |",
              "|---|---|---|---|---|---|---|---|---|---|---|---|"]
    calm_seas = []
    tonnes = float("nan")
    for slot in sorted(samples):
        rows = samples[slot]
        ship = ships.get(slot)
        prediction = NativeBuoyancy(ship, readbacks[slot]).summary() if ship and slot in readbacks else {}
        settle = stage_rows(rows, "SETTLE")
        window = [row for row in settle if row["t_stage"] >= (settle[-1]["t_stage"] - EQUILIBRIUM_WINDOW if settle else 0)]
        calm_seas.append(4 * deviation([row["water"] for row in settle]))
        measured_draught = mean([row["keel_depth"] for row in window])
        measured_freeboard = mean([row["freeboard"] for row in window])
        rest_depth = mean([row["depth"] for row in window])
        rest_roll = mean([row["roll"] for row in window])
        predicted_draught = prediction["com_depth"] - (real["model"]["keel_y"] - ship["com"][1]) if "com_depth" in prediction else None
        heave = decay_metrics(stage_rows(rows, "HEAVE"), "depth")
        roll = decay_metrics(stage_rows(rows, "ROLL"), "roll")
        pitch = decay_metrics(stage_rows(rows, "PITCH"), "pitch")
        load_centre = stage_rows(rows, "LOAD_CENTRE")
        load_edge = stage_rows(rows, "LOAD_EDGE")
        tonnes = load_centre[-1]["load_t"] if load_centre else float("nan")
        sag = heel = float("nan")
        if load_centre and tonnes > 0:
            sag = 100 * (mean([row["depth"] for row in load_centre if row["t_stage"] >= load_centre[-1]["t_stage"] - LOAD_WINDOW]) - rest_depth) / tonnes
        if load_edge and tonnes > 0:
            heel = (mean([row["roll"] for row in load_edge if row["t_stage"] >= load_edge[-1]["t_stage"] - LOAD_WINDOW]) - rest_roll) / tonnes

        def fit_value(fit, key):
            return fit[key] if fit and not (key == "period" and fit["at_edge"]) else float("nan")

        measured = {
            "draught_m": (measured_draught, predicted_draught, draught),
            "freeboard_m": (measured_freeboard, None, freeboard),
            "heave_period_s": (fit_value(heave, "period"), prediction.get("heave_period"), targets["heave"]["period"]),
            "heave_zeta": (fit_value(heave, "zeta"), prediction.get("heave_zeta"), targets["heave"]["zeta"]),
            "roll_period_s": (fit_value(roll, "period"), prediction.get("roll_period"), targets["roll"]["period"]),
            "roll_zeta": (fit_value(roll, "zeta"), prediction.get("roll_zeta"), targets["roll"]["zeta"]),
            "pitch_period_s": (fit_value(pitch, "period"), prediction.get("pitch_period"), targets["pitch"]["period"]),
            "pitch_zeta": (fit_value(pitch, "zeta"), prediction.get("pitch_zeta"), targets["pitch"]["zeta"]),
            "sag_cm_per_t": (sag, prediction.get("sag_cm_per_t"), sag_band),
            "heel_deg_per_t": (abs(heel) if not math.isnan(heel) else heel, None, heel_band),
        }
        cells = []
        for name, (value, predicted, band) in measured.items():
            digits = 4 if name in ("sag_cm_per_t", "heel_deg_per_t") else 2
            cells.append(f"{formatted(value, digits)} / {formatted(predicted, digits)}; real {band_text(band, digits)} {verdict(value, band)}".strip())
            metric_rows.append({"slot": slot, "ship": label(slot), "sea": "calm", "metric": name, "measured": value, "predicted": predicted,
                                "real_low": band[0] if band else None, "real_high": band[1] if band else None})
        loaded = load_centre + load_edge
        notes = []
        if any(row.get("up_y", 1.0) < 0 for row in loaded):
            notes.append("capsized")
        if loaded and min(row["freeboard"] for row in loaded) < 0:
            notes.append("deck awash")
        if loaded:
            notes.append(f"max heel {formatted(max(abs(row['roll']) for row in loaded), 1)} deg")
        cells.append(", ".join(notes) if notes else "")
        lines.append(f"| {label(slot)} | " + " | ".join(cells) + " |")
    lines.append("")
    lines.append(f"The calm stages ran in {sea_text(None)}; the water under the ships still moved with a significant height of {formatted(max(calm_seas) if calm_seas else float('nan'))} m, so decay fits carry that much noise. "
                 f"Draught is keel depth below the water at the centre of mass; freeboard is flight-deck height above it. Sag and heel are for a {formatted(tonnes, 0) if samples else 'n/a'} t point load on the flight deck amidships, on the centre line and at the deck edge.")
    lines.append("")


def seas_report(lines, metric_rows, samples, ships, seas, boat, real, targets, label, report_directory):
    lines += ["## Seas", "",
              "Waves off the bow is the angle between the ship's heading and the axis the waves travel along, from the principal axis of the water gradient: 0 is head or following seas, 90 beam seas. Hs is four standard deviations of the water under each ship's centre of mass and Tz its mean up-crossing period. The game columns are the ship's own standard deviation / largest excursion; the real columns are the same numbers for the reference real ship driven by the water over this ship's waterplane, as a band over the real ship's range of natural periods and damping ratios; ratio is the game's standard deviation over the band's top.",
              ""]
    for sea in sorted({int(row["sea"]) for rows in samples.values() for row in rows if row["stage"] == "SEA"}):
        lines += [f"### Sea {sea}, {sea_text(seas.get(sea))}", "",
                  "| ship | waves off the bow deg | Hs m | Tz s | heave m game | heave m real | ratio | roll deg game | roll deg real | ratio | pitch deg game | pitch deg real | ratio | yaw deg game |",
                  "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
        chart = {}
        band_lines = []
        build_lines = []
        lift_off_lines = []
        aft_deck_lines = []
        rest_limits = boat.get("seakeeping", {}).get("rest_limits", {})
        for slot in sorted(samples):
            rows = samples[slot]
            block = stage_rows(rows, "SEA", sea)
            warm = stage_rows(rows, "SEA_SETTLE", sea) + block
            if len(block) < 20:
                continue
            first = len(warm) - len(block)
            times = [row["run_s"] for row in warm]
            block_times = times[first:]
            hs = 4 * deviation([row["water"] for row in block])
            tz = zero_crossing_period(block_times, [row["water"] for row in block])
            heading = wave_heading(block)
            relative = float("nan") if math.isnan(heading) else abs((ships.get(slot, {}).get("yaw", 0) - heading + 90) % 180 - 90)
            cells = [formatted(relative, 0), formatted(hs), formatted(tz, 1)]
            half = len(block) // 2
            half_cells, short_axes, half_metrics = [], [], []
            for axis, game_column, forcing_column in (("heave", "y", "wp_mean"), ("roll", "roll", "wave_roll"), ("pitch", "pitch", "wave_pitch")):
                game = [row[game_column] for row in block]
                forcing = [row[forcing_column] for row in warm]
                references = [oscillator_response(times, forcing, period, zeta)[first:] for period in targets[axis]["period"] for zeta in targets[axis]["zeta"]]
                reference_std = [deviation(response) for response in references]
                reference_peak = [peak(response) for response in references]
                game_std, game_peak = deviation(game), peak(game)
                cells += [f"{formatted(game_std)} / {formatted(game_peak)}",
                          f"{formatted(min(reference_std))}-{formatted(max(reference_std))} / {formatted(max(reference_peak))}",
                          formatted(game_std / max(reference_std), 1) if max(reference_std) > 0 else "n/a"]
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": f"{axis}_std", "measured": game_std, "predicted": None,
                                    "real_low": min(reference_std), "real_high": max(reference_std)})
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": f"{axis}_peak", "measured": game_peak, "predicted": None,
                                    "real_low": min(reference_peak), "real_high": max(reference_peak)})
                # The reference oscillators are causal, so the first half of each response is the
                # response to the first half of the block.
                assert all(len(response) == len(block) for response in references)
                reference_half = max(deviation(response[:half]) for response in references)
                ratio_whole = game_std / max(reference_std) if max(reference_std) > 0 else float("nan")
                ratio_half = deviation(game[:half]) / reference_half if reference_half > 0 else float("nan")
                half_cells.append(f"{formatted(ratio_half)} / {formatted(ratio_whole)}")
                if abs(ratio_half - ratio_whole) > HALF_BLOCK_FLAG * ratio_whole:
                    short_axes.append(axis)
                half_metrics.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": f"{axis}_ratio_first_half", "measured": ratio_half, "predicted": None, "real_low": None, "real_high": None})
                if axis == "roll":
                    start = block_times[0]
                    centre = mean(game)
                    chart[f"{label(slot)} game"] = [(t - start, value - centre) for t, value in zip(block_times, game)]
                    # Ships a multiple of the wave patch apart meet the same water, so one
                    # reference line per heading is enough.
                    real_label = f"real ship heading {formatted(ships.get(slot, {}).get('yaw', float('nan')), 0)}"
                    if real_label not in chart:
                        middle = oscillator_response(times, forcing, mean(targets[axis]["period"]), mean(targets[axis]["zeta"]))[first:]
                        chart[real_label] = [(t - start, value - mean(middle)) for t, value in zip(block_times, middle)]
            yaw_std = deviation([row["yaw"] for row in block])
            cells.append(formatted(yaw_std, 2))
            metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "yaw_std", "measured": yaw_std, "predicted": None, "real_low": None, "real_high": None})
            metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "hs_m", "measured": hs, "predicted": None, "real_low": None, "real_high": None})
            metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "waves_off_bow_deg", "measured": relative, "predicted": None, "real_low": None, "real_high": None})
            build = 4 * deviation([row["water"] for row in block if row["t_stage"] < BUILD_WINDOW]) / hs if hs > 0 else float("nan")
            metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "water_build_ratio", "measured": build, "predicted": None, "real_low": None, "real_high": None})
            metric_rows.extend(half_metrics)
            flags = []
            if build < BUILD_FLAG:
                flags.append("sea still building")
            if short_axes:
                flags.append("block too short for " + ", ".join(short_axes))
            build_lines.append(f"| {label(slot)} | {formatted(build)} | " + " | ".join(half_cells) + f" | {'; '.join(flags)} |")
            lines.append(f"| {label(slot)} | " + " | ".join(cells) + " |")
            band_lines.append(sea_state_line(real, label(slot), hs, relative, {
                "heave": deviation([row["y"] for row in block]),
                "roll": deviation([row["roll"] for row in block]),
                "pitch": deviation([row["pitch"] for row in block])}))
            # Every sea block runs with the throttle closed, so it measures the bow riding off a wave at rest.
            lifted = seakeeping_metrics(block)
            aft_deck_lines.append(f"| {label(slot)} | {formatted(lifted['transom_top_under_max_m'])} | {formatted(lifted['aft_deck_under_max_m'])} |")
            for quantity in ("transom_top_under_max_m", "aft_deck_under_max_m"):
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": quantity, "measured": lifted[quantity], "predicted": None, "real_low": None, "real_high": None})
            if not math.isnan(lifted["bow_lift_off_pct"]):
                share, gap = lifted["bow_lift_off_pct"], lifted["bow_lift_off_max_m"]
                limit = rest_limits.get("bow_lift_off_pct")
                flag = ""
                if limit is not None:
                    flag = " within" if share <= limit else " over"
                lift_off_lines.append(f"| {label(slot)} | {formatted(share, 1)}{flag} | {formatted(gap)} |")
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "bow_lift_off_pct", "measured": share, "predicted": None, "real_low": None, "real_high": None})
                metric_rows.append({"slot": slot, "ship": label(slot), "sea": sea, "metric": "bow_lift_off_max_m", "measured": gap, "predicted": None, "real_low": None, "real_high": None})
        if aft_deck_lines:
            lines += ["", "Stern-top and aft-deck immersion are measured separately. On Adelaide the stern-top point is the launch-dock sill; a wet sill does not imply water over the flight deck. Aft deck is n/a when the boat or older capture has no aft-deck samples.", "",
                      "| ship | stern top under max m | aft deck under max m |", "|---|---|---|"] + aft_deck_lines
        if any(band_lines):
            lines += ["", "Against the published-derived sea-state bands (RMS; heave and pitch bands are half the significant amplitudes):", ""]
            lines += [line for line in band_lines if line]
        if lift_off_lines:
            limit_text = ""
            if "bow_lift_off_pct" in rest_limits:
                limit_text = f"; the config's rest limit is {rest_limits['bow_lift_off_pct']:g} percent"
            lines += ["", "Bow lift-off over the block, with the throttle closed: the share of rows with a forward keel point above water the sea was rising under, and the largest such gap" + limit_text + ".", "",
                      "| ship | lift-off % | largest gap m |", "|---|---|---|"]
            lines += lift_off_lines
        if build_lines:
            lines += ["", f"Build-up and block length. Build is the water's standard deviation over the block's first {formatted(BUILD_WINDOW, 0)} s over the whole block's; well under 1, the sea was still building when the block began. "
                      "Each axis gives the game-over-reference ratio over the block's first half / over the whole block; when they differ much, the block is too short for the ratio to settle.",
                      "", "| ship | build | heave ratio | roll ratio | pitch ratio | flags |", "|---|---|---|---|---|---|"]
            lines += build_lines
        svg_chart(report_directory / f"roll_sea{sea}.svg", f"Roll in sea {sea}, {sea_text(seas.get(sea))}, game ship and reference real ship", "roll, degrees from mean", chart)
        lines += ["", f"![roll in sea {sea}](roll_sea{sea}.svg)", ""]


def write_outputs(report_directory, lines, metric_rows):
    with (report_directory / "metrics.csv").open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=["slot", "ship", "sea", "metric", "measured", "predicted", "real_low", "real_high"])
        writer.writeheader()
        writer.writerows(metric_rows)
    (report_directory / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Report: {report_directory / 'report.md'}")


if __name__ == "__main__":
    main()
