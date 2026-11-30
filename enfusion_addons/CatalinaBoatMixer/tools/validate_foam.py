"""Validate CBM_FOAM telemetry and optional calibrated foam images. Never launches the engine.

Exit 0: all requested evidence passes; 1: failed; 2: incomplete/unverified or invalid input.
Telemetry uses only the standard library. Visual analysis additionally requires Pillow.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import statistics

KNOT = 1852 / 3600
MIN_LIFE = 100 / (20 * KNOT)
FIELDS = re.compile(r"(\w+)=(<[^>]*>|\S+)")
DEFAULT_LIMITS = Path(__file__).with_name("foam_validation_limits.json")


def check(name, passed, measured=None, limit=None, note=""):
    return dict(check=name, status="unverified" if passed is None else "pass" if passed else "fail",
                measured=measured, limit=limit, note=note)


def status(checks):
    if any(c["status"] == "fail" for c in checks):
        return "fail"
    if not checks or any(c["status"] == "unverified" for c in checks):
        return "unverified"
    return "pass"


def validate_limits(limits):
    if limits.get("schema") != 1:
        raise ValueError("Unsupported limits schema")
    reference = json.loads(DEFAULT_LIMITS.read_text(encoding="utf-8"))
    if not reference.keys() <= limits.keys():
        raise ValueError("Limits file is incomplete")
    for key, value in limits.items():
        if key in {"schema", "appearance_limits_approved"}:
            continue
        if not isinstance(value, (int, float)) or not math.isfinite(value) or value <= 0:
            raise ValueError(f"Invalid limit: {key}")
        if ("fraction" in key or "coverage" in key or "occupied_strips" in key) and value > 1:
            raise ValueError(f"Fraction must be <=1: {key}")
    if type(limits["appearance_limits_approved"]) is not bool:
        raise ValueError("appearance_limits_approved must be boolean")
    for key in ("lanes", "min_visual_frames"):
        if type(limits[key]) is not int:
            raise ValueError(f"{key} must be an integer")


def read_telemetry(path):
    text = Path(path).read_text(encoding="utf-8-sig", errors="replace")
    if text.count("CBM_FOAM_BEGIN ") > 1:
        raise ValueError("Supply one validation run per log; do not combine boats/runs.")
    samples = []
    required = {"t", "target_kn", "speed", "wet", "enabled", "count", "capacity",
                "birth", "requested", "life", "width", "beam", "source_error", "length", "mass"}
    for line in text.splitlines():
        if "CBM_FOAM " not in line:
            continue
        row = dict(FIELDS.findall(line.split("CBM_FOAM ", 1)[1]))
        if not required <= row.keys() or row.get("phase") not in {"ahead", "astern", "coast", "disabled"}:
            raise ValueError("Incomplete CBM_FOAM sample")
        for key in required:
            row[key] = float(row[key])
            if not math.isfinite(row[key]):
                raise ValueError(f"Non-finite telemetry: {key}")
        if samples and row["t"] <= samples[-1]["t"]:
            raise ValueError("Telemetry time must increase; duplicate or combined logs are unsupported")
        for key in ("pos", "source"):
            row[key] = tuple(float(n) for n in row[key].strip("<>").split(","))
            if len(row[key]) != 3 or not all(math.isfinite(n) for n in row[key]):
                raise ValueError(f"Invalid vector: {key}")
        samples.append(row)
    return samples, "CBM_FOAM_END complete=1" in text


def stable_window(rows, limits):
    """Use an actual continuous tail of a phase; never concatenate separated stable samples."""
    if not rows:
        return []
    life = max(r["life"] for r in rows)
    duration = max(limits["steady_min_seconds"], life * 2)
    tail = [r for r in rows if r["t"] >= rows[-1]["t"] - duration]
    if len(tail) < 2 or tail[-1]["t"] - tail[0]["t"] < duration - 0.5:
        return []
    speeds = [abs(r["speed"]) for r in tail]
    mean = statistics.mean(speeds)
    if mean < 0.1 or (max(speeds) - min(speeds)) / mean > limits["steady_speed_range_fraction"]:
        return []
    if any(b["t"] - a["t"] > limits["max_sample_gap_seconds"] for a, b in zip(tail, tail[1:])):
        return []
    if not all(r["wet"] and r["enabled"] and r["life"] > 0 for r in tail):
        return []
    if max(r["life"] for r in tail) / min(r["life"] for r in tail) > 1.05:
        return []
    return tail


def analyze_telemetry(samples, complete, limits):
    checks = [check("telemetry_present", bool(samples), len(samples)),
              check("run_completed", True if complete else None)]
    if not samples:
        return {"status": status(checks), "checks": checks, "phases": {}}
    gaps = [b["t"] - a["t"] for a, b in zip(samples, samples[1:])]
    checks.append(check("sampling_continuity", max(gaps, default=0) <= limits["max_sample_gap_seconds"],
                        max(gaps, default=0), limits["max_sample_gap_seconds"]))
    checks.append(check("physical_metadata", all(r["beam"] > 0 and r["length"] > 0 and r["mass"] > 0 for r in samples)))
    checks.append(check("particle_capacity", all(0 <= r["count"] <= r["capacity"] for r in samples)))
    peak = max(r["count"] for r in samples)
    checks.append(check("particle_budget", peak <= limits["max_live_particles"], peak, limits["max_live_particles"],
                        "Live-count budget, not a GPU benchmark."))
    # One-frame lag between independent component updates is allowed only at transitions.
    eligible = []
    for i in range(2, len(samples)):
        block = samples[i - 2:i + 1]
        if all(r["phase"] == block[0]["phase"] and bool(r["wet"]) == bool(block[0]["wet"])
               and bool(r["enabled"]) == bool(block[0]["enabled"])
               and (r["speed"] < 0) == (block[0]["speed"] < 0) for r in block):
            eligible.append(block[-1])
    active = [r for r in eligible if r["wet"] and r["enabled"] and abs(r["speed"]) > 0.1]
    if active:
        checks += [check("birth_rate_applied", all(abs(r["birth"] - r["requested"]) <= max(0.1, r["requested"] * 0.05) and r["birth"] > 0 for r in active)),
                   check("minimum_lifetime", min(r["life"] for r in active) >= MIN_LIFE - 0.01,
                         min(r["life"] for r in active), MIN_LIFE),
                   check("emitter_width", all(abs(r["width"] / (r["beam"] * 1.15) - 1) <= 0.02 for r in active), note="Native emitter extent; visual footprint is measured separately."),
                   check("source_at_authored_edge", max(r["source_error"] for r in active) <= limits["source_tolerance_m"],
                         max(r["source_error"] for r in active), limits["source_tolerance_m"], "Uses authored hull points; incorrect hull measurements require visual review.")]
    else:
        checks.append(check("active_emission", None, note="No wet, moving, enabled samples."))
    dry = [r for r in eligible if not r["wet"]]
    checks.append(check("dry_gate", all(r["birth"] == 0 for r in dry) if dry else None,
                        note="A separate dry placement is required when this run stays in water."))
    disabled = [r for r in eligible if not r["enabled"]]
    checks.append(check("disabled_gate", all(r["birth"] == 0 for r in disabled) if disabled else None))
    if disabled:
        elapsed = disabled[-1]["t"] - disabled[0]["t"]
        drained = elapsed > max(r["life"] for r in disabled) + 1
        checks.append(check("disabled_drain", disabled[-1]["count"] == 0 if drained else None,
                            disabled[-1]["count"], 0))
    phases = {}
    for phase, direction in (("ahead", 1), ("astern", -1)):
        rows = [r for r in samples if r["phase"] == phase]
        window = stable_window(rows, limits)
        if not window:
            checks.append(check(f"{phase}_steady_window", None, note="Need at least two lifetimes at stable speed; extend the leg if necessary."))
            continue
        speed = statistics.mean(abs(r["speed"]) for r in window)
        target = window[-1]["target_kn"] * KNOT
        checks.append(check(f"{phase}_target_speed", abs(speed - target) <= max(0.1, target * 0.05)
                            and all(r["speed"] * direction > 0 for r in window), speed / KNOT, target / KNOT,
                            "Lower-speed validation must be explicitly configured; this cannot establish 100 m at 20 kn."))
        # At steady births/lifetime, native live count should approximate rate * life.
        # Compare to independently observed population, not just requested parameters.
        tail = [r for r in window if r["t"] >= window[-1]["t"] - 5]
        expected = statistics.mean(r["birth"] * r["life"] for r in tail)
        actual = statistics.mean(r["count"] for r in tail)
        tolerance = max(3, expected * limits["population_tolerance_fraction"])
        checks.append(check(f"{phase}_population", expected > 0 and abs(actual - expected) <= tolerance,
                            actual, {"expected": expected, "tolerance": tolerance}))
        path = sum(math.dist(a["pos"], b["pos"]) for a, b in zip(window, window[1:]))
        phases[phase] = {"speed_kn": speed / KNOT, "window_seconds": window[-1]["t"] - window[0]["t"],
                         "path_m": path, "configured_persistence_m": speed * window[-1]["life"],
                         "required_visible_distance_m": speed * MIN_LIFE,
                         "note": "Configured persistence does not prove visible distance."}
    return {"status": status(checks), "checks": checks, "phases": phases}


def longest_empty(values, step):
    longest = run = 0
    for present in values:
        run = 0 if present else run + 1
        longest = max(longest, run)
    return longest * step


def measure_mask(mask, width_m, length_m, beam_m, required_m, limits):
    """Calibrated image: top row is the emitting hull edge, trail runs downward.

    Input is binary foam occupancy, not image brightness. Ocean holes remain zero.
    """
    w, h = mask.size
    px_m, py_m = w / width_m, h / length_m
    mat_width = beam_m * 1.15
    if width_m < mat_width * 1.2 or length_m < required_m + limits["max_gap_m"]:
        raise ValueError("Frame must include 20% width margin and the required length plus gap allowance")
    if min(px_m, py_m) < 2 or limits["strip_m"] * py_m < 1:
        raise ValueError("Insufficient calibrated image resolution (need >=2 pixels/metre)")
    x0 = max(0, round((width_m - mat_width) * 0.5 * px_m))
    x1 = min(w, round((width_m + mat_width) * 0.5 * px_m))
    pixels = mask.load()
    rows, lane_rows, fractions, spans = [], [], [], []
    step = limits["strip_m"]
    lanes = limits["lanes"]
    bins = math.floor(length_m / step)
    for i in range(bins):
        ya, yb = round(i * step * py_m), round((i + 1) * step * py_m)
        lane_values = []
        occupied = 0
        for lane in range(lanes):
            xa = x0 + round((x1 - x0) * lane / lanes)
            xb = x0 + round((x1 - x0) * (lane + 1) / lanes)
            count = sum(bool(pixels[x, y]) for y in range(ya, yb) for x in range(xa, xb))
            occupied += count
            lane_values.append(count / max(1, (xb - xa) * (yb - ya)) >= limits["min_strip_coverage"])
        fraction = occupied / max(1, (x1 - x0) * (yb - ya))
        rows.append(fraction >= limits["min_strip_coverage"])
        lane_rows.append(lane_values)
        fractions.append(fraction)
        spans.append((ya, yb))
    needed = math.ceil(required_m / step)
    target_rows = rows[:needed]
    # Distance is connected to the source: a detached distant speck cannot establish length.
    last_present = -1
    run = 0
    visible = 0.0
    for i, present in enumerate(rows):
        run = 0 if present else run + 1
        if run * step > limits["max_gap_m"]:
            break
        if present:
            last_present = i
    if last_present >= 0:
        ya, yb = spans[last_present]
        supported = [y for y in range(ya, yb) if sum(bool(pixels[x, y]) for x in range(x0, x1))
                     / max(1, x1 - x0) >= limits["min_strip_coverage"]]
        visible = (max(supported) + 1) / py_m if supported else last_present * step
    first = next((i * step for i, present in enumerate(rows) if present), length_m)
    lane_fraction = [sum(row[lane] for row in lane_rows[:needed]) / max(1, needed) for lane in range(lanes)]
    # Width from robust lateral occupancy, rather than two outlying pixels.
    column_fraction = []
    max_y = min(h, round(required_m * py_m))
    for x in range(w):
        column_fraction.append(sum(bool(pixels[x, y]) for y in range(max_y)) / max(1, max_y))
    columns = [i for i, f in enumerate(column_fraction) if f >= limits["min_strip_coverage"]]
    visible_width = (columns[-1] - columns[0] + 1) / px_m if columns else 0
    metrics = {"visible_distance_m": visible, "required_distance_m": required_m, "longitudinal_resolution_m": 1 / py_m,
               "longest_gap_m": longest_empty(target_rows, step), "source_gap_m": first,
               "occupied_strip_fraction": sum(target_rows) / max(1, len(target_rows)),
               "lane_occupied_fractions": lane_fraction,
               "mean_foam_coverage": statistics.mean(fractions[:needed]),
               "visible_width_m": visible_width, "required_width_m": mat_width}
    checks = [check("visible_distance", visible >= required_m, visible, required_m),
              check("longest_gap", metrics["longest_gap_m"] <= limits["max_gap_m"], metrics["longest_gap_m"], limits["max_gap_m"]),
              check("hull_connection", first <= limits["max_source_gap_m"], first, limits["max_source_gap_m"]),
              check("longitudinal_coverage", metrics["occupied_strip_fraction"] >= limits["min_occupied_strips"], metrics["occupied_strip_fraction"], limits["min_occupied_strips"]),
              check("lateral_coverage", min(lane_fraction) >= limits["min_lane_occupied_strips"], lane_fraction, limits["min_lane_occupied_strips"]),
              check("light_foam", metrics["mean_foam_coverage"] <= limits["max_foam_coverage"], metrics["mean_foam_coverage"], limits["max_foam_coverage"]),
              check("visible_width", visible_width >= mat_width * limits["min_width_fraction"], visible_width, mat_width * limits["min_width_fraction"])]
    return metrics, checks, spans, rows


def analyze_visual(manifest_path, limits, output):
    from PIL import Image, ImageChops, ImageDraw

    path = Path(manifest_path)
    manifest = json.loads(path.read_text(encoding="utf-8-sig"))
    if manifest.get("schema") != 1:
        raise ValueError("Unsupported visual manifest schema")
    checks, frames = [], []
    seen = set()
    for i, frame in enumerate(manifest["frames"]):
        if frame["phase"] not in {"ahead", "astern"}:
            raise ValueError("Visual phase must be ahead or astern")
        for key in ("width_m", "length_m", "beam_m", "speed_kn", "steady_seconds"):
            if not math.isfinite(frame[key]) or frame[key] <= 0:
                raise ValueError(f"Invalid visual calibration: {key}")
        if not math.isfinite(frame["time_s"]):
            raise ValueError("Invalid frame time")
        if frame.get("calibration") != "top_down_water_plane" or frame.get("origin") != "hull_edge_top_center":
            raise ValueError("Visual inputs must be calibrated top-down images with the hull edge at top centre")
        # Masks must isolate CBM foam. Raw bright-pixel screenshots are not accepted.
        if "mask" in frame:
            source = (path.parent / frame["mask"]).resolve()
            if frame.get("foam_only_mask") is not True:
                raise ValueError("Mask provenance must explicitly identify CBM foam only")
            mask = Image.open(source).convert("L")
            if set(mask.getdata()) - {0, 255}:
                raise ValueError("Foam masks must contain only 0 and 255")
        else:
            source = (path.parent / frame["on"]).resolve()
            if frame.get("matched_state") is not True:
                raise ValueError("On/off pairs require the same frozen scene, camera and exposure")
            on = Image.open(source).convert("RGB")
            off = Image.open(path.parent / frame["off"]).convert("RGB")
            if on.size != off.size:
                raise ValueError("On/off image dimensions differ")
            # Positive luminance change, not total RGB difference; water motion must be absent.
            delta = ImageChops.subtract(on.convert("L"), off.convert("L"))
            mask = delta.point(lambda p: 255 if p >= limits["difference_threshold_255"] else 0)
        if source in seen:
            raise ValueError("Repeated input image cannot count as independent temporal evidence")
        seen.add(source)
        required = frame["speed_kn"] * KNOT * MIN_LIFE
        metrics, frame_checks, spans, occupied = measure_mask(mask, frame["width_m"], frame["length_m"], frame["beam_m"], required, limits)
        frame_checks.append(check("trail_warmed_up", frame["steady_seconds"] >= MIN_LIFE))
        # The outside margin is a negative control for whitecaps or unmatched water motion.
        margin = max(1, round(mask.width * (frame["width_m"] - frame["beam_m"] * 1.15) / frame["width_m"] * 0.15))
        outside = list(mask.crop((0, 0, margin, mask.height)).getdata()) + list(mask.crop((mask.width - margin, 0, mask.width, mask.height)).getdata())
        noise = sum(bool(p) for p in outside) / len(outside)
        frame_checks.append(check("background_control", noise <= limits["max_background_coverage"], noise, limits["max_background_coverage"], "Foam beyond the calibrated margin also makes this capture unsuitable."))
        annotated = mask.convert("RGB")
        draw = ImageDraw.Draw(annotated)
        for (ya, yb), present in zip(spans, occupied):
            draw.line((0, ya, 0, yb - 1), fill="lime" if present else "red", width=5)
        y = min(mask.height - 1, round(required / frame["length_m"] * mask.height))
        draw.line((0, y, mask.width - 1, y), fill="cyan", width=2)
        annotated.save(output / f"frame_{i:03d}_coverage.png")
        frames.append(dict(phase=frame["phase"], time_s=frame["time_s"], speed_kn=frame["speed_kn"], beam_m=frame["beam_m"],
                           status=status(frame_checks), metrics=metrics, checks=frame_checks))
    for phase in ("ahead", "astern"):
        selected = [f for f in frames if f["phase"] == phase]
        times = [f["time_s"] for f in selected]
        enough = len(set(times)) >= limits["min_visual_frames"] and max(times, default=0) - min(times, default=0) >= limits["min_visual_span_seconds"]
        checks.append(check(f"{phase}_temporal_evidence", True if enough else None, len(set(times)), limits["min_visual_frames"]))
        if selected:
            passed = sum(f["status"] == "pass" for f in selected) / len(selected)
            checks.append(check(f"{phase}_frames_pass", passed >= limits["min_passing_frame_fraction"], passed, limits["min_passing_frame_fraction"]))
    checks.append(check("appearance_limits_calibrated", True if limits["appearance_limits_approved"] else None,
                        note="Approve thresholds against a reviewed reference run before treating this as an appearance acceptance gate."))
    return {"status": status(checks), "checks": checks, "frames": frames}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--log", type=Path, help="One run's script.log; never combine logs")
    parser.add_argument("--visual", type=Path, help="Optional calibrated image manifest")
    parser.add_argument("--dry-log", type=Path, help="Optional separate dry-placement CBM_FOAM log")
    parser.add_argument("--limits", type=Path, default=DEFAULT_LIMITS)
    parser.add_argument("--out", type=Path, required=True, help="Report directory")
    args = parser.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    try:
        limits = json.loads(args.limits.read_text(encoding="utf-8-sig"))
        validate_limits(limits)
        report = {"schema": 1, "limits": limits, "inputs": {"log": str(args.log), "visual": str(args.visual)}}
        samples, complete = read_telemetry(args.log) if args.log else ([], False)
        report["telemetry"] = analyze_telemetry(samples, complete, limits) if args.log else {
            "status": "unverified", "checks": [check("telemetry_evidence", None)]}
        if args.dry_log:
            dry, _ = read_telemetry(args.dry_log)
            # A continuous dry segment, enabled and attempting motion for >=5 seconds.
            suitable = len(dry) >= 3 and dry[-1]["t"] - dry[0]["t"] >= 5 and all(
                not r["wet"] and r["enabled"] and r["phase"] in {"ahead", "astern"} for r in dry)
            suitable = suitable and all(b["t"] - a["t"] <= limits["max_sample_gap_seconds"] for a, b in zip(dry, dry[1:]))
            if samples and dry:
                suitable = suitable and all(abs(dry[0][key] - samples[0][key]) <= max(0.01, abs(samples[0][key]) * 0.02)
                                             for key in ("beam", "length", "mass"))
            result = check("dry_gate", all(r["birth"] == 0 and r["count"] == 0 for r in dry[2:]) if suitable else None,
                           note="Separate initially dry placement; supply only its powered dry segment.")
            report["telemetry"]["checks"] = [c for c in report["telemetry"]["checks"] if c["check"] != "dry_gate"] + [result]
            report["telemetry"]["status"] = status(report["telemetry"]["checks"])
            report["inputs"]["dry_log"] = str(args.dry_log)
        report["visual"] = analyze_visual(args.visual, limits, args.out) if args.visual else {
            "status": "unverified", "checks": [check("visual_evidence", None, note="Telemetry alone cannot establish rendered coverage or distance.")]}
        if args.visual and samples:
            for frame in report["visual"]["frames"]:
                nearest = min(samples, key=lambda r: abs(r["t"] - frame["time_s"]))
                correlated = (abs(nearest["t"] - frame["time_s"]) <= limits["max_sample_gap_seconds"]
                              and nearest["phase"] == frame["phase"]
                              and abs(abs(nearest["speed"]) / KNOT - frame["speed_kn"]) <= max(0.1, frame["speed_kn"] * 0.05)
                              and abs(nearest["beam"] - frame["beam_m"]) <= nearest["beam"] * 0.02)
                report["visual"]["checks"].append(check(f"frame_{frame['time_s']}_telemetry_matches", correlated))
            report["visual"]["status"] = status(report["visual"]["checks"])
        all_checks = report["telemetry"]["checks"] + report["visual"]["checks"]
        report["status"] = status(all_checks)
    except (ValueError, KeyError, TypeError, OSError, ImportError) as exc:
        report = {"schema": 1, "status": "unverified", "error": str(exc)}
    (args.out / "report.json").write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    lines = [f"CBM foam validation: {report['status'].upper()}", ""]
    if "error" in report:
        lines.append(report["error"])
    else:
        for section in ("telemetry", "visual"):
            lines.append(section.upper())
            for item in report[section]["checks"]:
                lines.append(f"  {item['status'].upper()}: {item['check']} — {item['measured']} {item['note']}")
            for frame in report[section].get("frames", []):
                lines.append(f"  {frame['phase']} t={frame['time_s']}: {frame['status']} {frame['metrics']}")
            lines.append("")
    (args.out / "report.txt").write_text("\n".join(lines), encoding="utf-8")
    print("\n".join(lines))
    return {"pass": 0, "fail": 1, "unverified": 2}[report["status"]]


if __name__ == "__main__":
    raise SystemExit(main())
