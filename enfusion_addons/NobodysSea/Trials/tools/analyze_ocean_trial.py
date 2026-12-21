"""Describe a captured ocean session; capture completion is never a gameplay pass."""
import csv
import json
import sys
from pathlib import Path

import numpy as np


def number(value):
    if value is None:
        raise ValueError("Missing numeric capture cell")
    try:
        return float(value)
    except ValueError:
        return float({"true": "1", "false": "0"}.get(value.strip().lower(), value))


def numeric(path):
    if not path.is_file():
        raise ValueError(f"Missing capture: {path}")
    with path.open(encoding="utf-8-sig") as stream:
        rows = list(csv.reader(stream))
    if len(rows) < 2:
        return np.empty((0, len(rows[0]) if rows else 0))
    return np.asarray([[number(v) for v in row] for row in rows[1:]], dtype=float)


def motion(path, hook="post"):
    groups = {}
    with path.open(encoding="utf-8-sig") as stream:
        for row in csv.DictReader(stream):
            if row["hook"] != hook:
                continue
            label = row.pop("label")
            row.pop("hook")
            values = {key: number(value) for key, value in row.items()}
            groups.setdefault(label, []).append(values)
    return {label: {key: np.asarray([row[key] for row in rows]) for key in rows[0]}
            for label, rows in groups.items()}


def height_cycles(heights, times):
    waves, periods = [], []
    for series in heights.T:
        centred = series - np.mean(series)
        crossings = np.where((centred[:-1] < 0) & (centred[1:] >= 0))[0] + 1
        for start, end in zip(crossings[:-1], crossings[1:]):
            if end - start < 2 or np.diff(times[start:end + 1]).max() > 0.25:
                continue
            waves.append(float(np.ptp(series[start:end + 1])))
            periods.append(float(times[end] - times[start]))
    top = sorted(waves, reverse=True)[:max(1, len(waves) // 3)]
    return {"h13_m": float(np.mean(top)) if top else None,
            "period_s": float(np.mean(periods)) if periods else None, "complete_waves": len(waves)}


def water_comparison(server, client, phase):
    server = server[server[:, 2] == phase]
    client = client[client[:, 2] == phase]
    if not len(server) or not len(client):
        raise ValueError(f"Phase {phase}: a peer has no water capture")
    lo = max(server[0, 0], client[0, 0], 1000 * (max(server[0, 3], client[0, 3]) + 30)) + 500
    hi = min(server[-1, 0], client[-1, 0]) - 500
    selected = server[(server[:, 0] >= lo) & (server[:, 0] <= hi)]
    neighbours = np.searchsorted(client[:, 0], selected[:, 0]).clip(1, len(client) - 1)
    selected = selected[(selected[:, 0] - client[neighbours - 1, 0] <= 250)
                        & (client[neighbours, 0] - selected[:, 0] <= 250)]
    if len(selected) < 100 or hi - lo < 180000:
        raise ValueError(f"Phase {phase}: less than 180 s of overlapping settled water")
    times, hs = selected[:, 0], selected[:, 4:]
    covered_seconds = float(np.minimum(np.diff(times) / 1000, 0.25).sum())
    if covered_seconds < 180:
        raise ValueError(f"Phase {phase}: less than 180 s of valid paired samples after removing gaps")
    if hs.shape[1] != 64 or client.shape[1] != 68 or not np.isfinite(server).all() or not np.isfinite(client).all() or np.abs(hs).max() >= 1e10 or np.abs(client[:, 4:]).max() >= 1e10:
        raise ValueError(f"Phase {phase}: invalid water samples or probe count")

    def at_lag(lag):
        hc = np.column_stack([np.interp(times, client[:, 0] + lag, client[:, probe + 4]) for probe in range(64)])
        a, b = hs - hs.mean(axis=0), hc - hc.mean(axis=0)
        denom = np.sqrt(np.sum(a * a, axis=0) * np.sum(b * b, axis=0))
        valid = denom > 1e-12
        corr = np.divide(np.sum(a * b, axis=0), denom, out=np.zeros(64), where=valid)
        return float(np.mean(corr[valid])) if valid.any() else None, hc

    corr, hc = at_lag(0)
    scans = [(r, lag) for lag in range(-3000, 3001, 50) if (r := at_lag(lag)[0]) is not None]
    best = max(scans) if scans else (None, None)
    delta = hs - hc

    def mean_probe_rms(difference):
        return float(np.mean(np.sqrt(np.mean(difference ** 2, axis=0))))

    result = {"overlap_s": float((hi - lo) / 1000), "valid_paired_s": covered_seconds, "samples": len(times),
              "mean_correlation": corr, "best_correlation": best[0], "best_lag_ms": best[1],
              "mean_probe_rms_m": mean_probe_rms(delta),
              "best_lag_mean_probe_rms_m": mean_probe_rms(hs - at_lag(best[1])[1]) if scans else None,
              "absolute_delta_p95_m": float(np.percentile(np.abs(delta), 95)),
              "absolute_delta_max_m": float(np.max(np.abs(delta))),
              "server_base_height_fraction": float(np.mean(hs == 0)),
              "client_base_height_fraction": float(np.mean(hc == 0)),
              "server": height_cycles(hs, times / 1000), "client": height_cycles(hc, times / 1000)}
    return result, (times / 1000, hs[:, 0], hc[:, 0])


def frame_summary(frames, phase, hold_at):
    frames = frames[(frames[:, 1] == phase) & (frames[:, 0] >= (hold_at + 30) * 1000)]
    if len(frames) < 2:
        return {"frames": len(frames)}
    elapsed = np.diff(frames[:, 2])
    elapsed[elapsed < 0] += 2 ** 32
    return {"frames": len(frames), "wall_frame_ms_p50_p95_p99": np.percentile(elapsed, [50, 95, 99]).tolist(),
            "wall_frame_ms_max": float(elapsed.max()), "frames_over_100ms": int(np.sum(elapsed > 100)),
            "dynamic_bodies_min_max": [int(frames[:, 4].min()), int(frames[:, 4].max())]}


def subject_summary(server, client, phase, hold_at, use_playback=True):
    result = {}
    for label in sorted(set(server) & set(client) - {"camera"}):
        s, c = server[label], client[label]
        si = (s["phase"] == phase) & (s["server_ms"] >= (hold_at + 30) * 1000)
        ci = (c["phase"] == phase) & (c["server_ms"] >= (hold_at + 30) * 1000)
        if si.sum() < 2 or ci.sum() < 2:
            continue
        st, ct = s["server_ms"][si], c["server_ms"][ci]
        playback = c["playback_ms"][ci]
        if not use_playback:
            playback = np.full_like(playback, -1)
        clock = np.where(playback >= 0, playback, ct)
        keep = (clock >= st[0]) & (clock <= st[-1])
        if not keep.any():
            continue
        clock = clock[keep]
        point = np.column_stack([c[axis][ci][keep] for axis in ("x", "y", "z")])

        def residual(lag):
            expected = np.column_stack([np.interp(clock - lag, st, s[axis][si]) for axis in ("x", "y", "z")])
            return point - expected

        # Exact ship playback supplies its own timestamp. Native copies get a separately reported lag estimate.
        lag = 0 if (playback[keep] >= 0).all() else min(range(-250, 1001, 10), key=lambda n: np.mean(residual(n) ** 2))
        error = np.linalg.norm(residual(lag), axis=1)
        velocity = np.column_stack([c[axis][ci][keep] for axis in ("vx", "vy", "vz")])
        server_velocity = np.column_stack([np.interp(clock - lag, st, s[axis][si]) for axis in ("vx", "vy", "vz")])
        velocity_error = np.linalg.norm(velocity - server_velocity, axis=1)
        raw_keep = ci & (c["raw_valid"] != 0)
        smooth_offset = c["y"][raw_keep] - c["raw_y"][raw_keep]
        clearance = c["y"][ci] - c["water_m"][ci]
        eligible = c["surface_eligible"][ci]
        result[label] = {"samples": int(ci.sum()), "alignment_lag_ms": lag,
                         "position_error_m_p50_p95_max": [float(np.median(error)), float(np.percentile(error, 95)), float(error.max())],
                         "reported_velocity_error_mps_p50_p95_max": np.percentile(velocity_error, [50, 95, 100]).tolist(),
                         "reported_vertical_velocity_mps_p05_p50_p95": np.percentile(c["vy"][ci], [5, 50, 95]).tolist(),
                         "server_vertical_velocity_mps_p05_p50_p95": np.percentile(s["vy"][si], [5, 50, 95]).tolist(),
                         "drawn_y_minus_local_water_m_p05_p50_p95": np.percentile(clearance, [5, 50, 95]).tolist(),
                         "swimming_fraction": float(np.mean(c["swimming"][ci])),
                         "wet_fraction": float(np.mean(c["wet"][ci])),
                         "health_min": float(np.min(c["health"][ci])),
                         "height_query_disagreement_abs_max_m": float(np.max(np.abs(c["water_m"][ci] - c["query_height"][ci]))),
                         "drawn_minus_frame_start_y_abs_p95_m": float(np.percentile(np.abs(smooth_offset), 95)) if len(smooth_offset) else None,
                         "surface_eligibility_changes": int(np.sum(eligible[1:] != eligible[:-1])),
                         "owner_proxy_fraction": float(np.mean(c["owner_proxy"][ci]))}
    return result


def paired_report(session, run, report):
    def identity(item):
        return (item["settings"], sorted((p["guid"], p["digest"]) for p in item["packages"]),
                item["ArmaReforgerSteam.exe"]["sha256"])

    for candidate in sorted(session.parent.iterdir(), reverse=True):
        if candidate == session or not (candidate / "analysis.json").is_file():
            continue
        try:
            other_run = json.loads((candidate / "run.json").read_text(encoding="utf-8-sig"))
            other = json.loads((candidate / "analysis.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if other_run["target"] == run["target"] or identity(other_run) != identity(run) or other["verdict"] != "REVIEW_REQUIRED":
            continue
        comparison = {"sessions": [str(candidate), str(session)], "verdict": "REVIEW_REQUIRED",
                      "note": "Identical content, settings and client. Compare performance within each host.",
                      "phases": []}
        for name, rows in report["clients"].items():
            prior = {r["phase"]: r for r in other["clients"].get(name, [])}
            for row in rows:
                if row["phase"] not in prior:
                    continue
                comparison["phases"].append({"client": name, "phase": row["phase"], "code": row["code"],
                                              other_run["target"]: prior[row["phase"]], run["target"]: row})
        (session / "comparison.json").write_text(json.dumps(comparison, indent=2, allow_nan=False) + "\n", encoding="utf-8")
        return


def main(session):
    outcome = (session / "outcome.txt").read_text(encoding="utf-8-sig").strip()
    run = json.loads((session / "run.json").read_text(encoding="utf-8-sig"))
    peers = {path.name: path / "profile/NSOceanTrial" for path in session.iterdir()
             if path.is_dir() and (path.name == "server" or path.name.startswith("client"))}
    server_dir = peers.pop("server")
    phases = numeric(server_dir / "phases.csv")
    water = numeric(server_dir / "water.csv")
    frames = numeric(server_dir / "frames.csv")
    subjects = motion(server_dir / "motion.csv")
    server_physics = motion(server_dir / "motion.csv", "physics")
    report = {"run": run["run"], "target": run["target"], "outcome": outcome,
              "verdict": "REVIEW_REQUIRED", "limitations": [
                  "Water samples are CPU queries; rendered surface agreement requires in-game observation.",
                  "Positions at the raw/physics/post hooks are entity transforms. Separate native physics-body poses were not captured.",
                  "A smooth server pose can still disagree with local water. Body clearance includes draft and real hull response.",
                  "Server hardware can differ between runs.",
                  "Native-copy lag fitting is diagnostic and cannot prove player prediction or correction quality."], "clients": {}}
    plots = []
    for name, directory in sorted(peers.items()):
        client_water = numeric(directory / "water.csv")
        client_frames = numeric(directory / "frames.csv")
        client_subjects = motion(directory / "motion.csv")
        client_physics = motion(directory / "motion.csv", "physics")
        results = []
        for row in phases:
            phase, code, hold_at, complete = int(row[1]), int(row[2]), row[3], bool(row[4])
            if phase < 0 or complete:
                continue
            record = {"phase": phase, "code": code,
                      "server_frames": frame_summary(frames, phase, hold_at),
                      "client_frames": frame_summary(client_frames, phase, hold_at)}
            if bool(row[5]):
                try:
                    record["water"], chart = water_comparison(water, client_water, phase)
                    plots.append((name, phase, code, chart))
                except ValueError as error:
                    record["capture_error"] = str(error)
                record["subjects"] = subject_summary(subjects, client_subjects, phase, hold_at)
                record["client_simulation"] = subject_summary(subjects | server_physics, client_physics, phase, hold_at, use_playback=False)
                players = {label for label in subjects if label.startswith("player_")}
                expected = {f"{kind}_{index}" for index in range(int(row[6])) for kind in ("ball", "heavy")} | {"ai", "small_ship", "large_ship"} | players
                record["missing_subjects"] = sorted(expected - set(record["subjects"]))
                if len(players) < int(row[7]):
                    record["capture_error"] = "Fewer captured player characters than configured clients"
                if record["missing_subjects"]:
                    record["capture_error"] = "Required subjects absent from paired capture: " + ", ".join(record["missing_subjects"])
            else:
                record["detail"] = "Disabled for instrumentation-cost control; water and gameplay remain unjudged."
            results.append(record)
        report["clients"][name] = results
    errors = [r["capture_error"] for rows in report["clients"].values() for r in rows if "capture_error" in r]
    if not peers or not len(phases) or errors or outcome != "CAPTURE_COMPLETE_REVIEW_REQUIRED":
        report["verdict"] = "INCOMPLETE"
    destination = session / "analysis.json"
    destination.write_text(json.dumps(report, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    if report["verdict"] == "REVIEW_REQUIRED":
        paired_report(session, run, report)
    if plots:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        figure, axes = plt.subplots(len(plots), 1, figsize=(12, 2.5 * len(plots)), squeeze=False)
        for axis, (name, phase, code, (t, hs, hc)) in zip(axes[:, 0], plots):
            axis.plot(t, hs, label="Server query", linewidth=1)
            axis.plot(t, hc, label=f"{name} query", linewidth=1, alpha=0.8)
            axis.set(title=f"Phase {phase}, state {code}, fixed probe 0", xlabel="Server time (s)", ylabel="Height (m)")
            axis.legend()
        figure.tight_layout()
        figure.savefig(session / "water-comparison.png", dpi=120)
        plt.close(figure)
    print(f"{report['verdict']}: {destination}")
    return 1 if report["verdict"] == "INCOMPLETE" else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main(Path(sys.argv[1]).resolve()))
    except (OSError, ValueError, KeyError) as error:
        raise SystemExit(f"INCOMPLETE: {error}")
