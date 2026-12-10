"""Evaluate the server-only Nobody's Sea benchmark phases and timing controls."""

import hashlib
import json
import math
from pathlib import Path
import re

from headless import server_executable


def setting(text, key, default=0):
    match = re.search(r"(?m)^\s*" + key + r"\s+(-?[\d.]+)", text)
    return float(match[1]) if match else default


def benchmark_plan(settings, probe, baseline):
    for key in ("m_bPerfPilot", "m_bPerfBypassClientCurrent", "m_bPerfRange", "m_bPerfClientScript",
                "m_bPerfNativeProxy", "m_bPerfPopulation", "m_bPerfStreaming", "m_iPerfSphereClientPhysics",
                "m_iPerfClientCurrentRadius"):
        if setting(settings, key):
            raise ValueError(f"{key} requires a game client")
    if setting(settings, "m_iPerfClientPopulation", -1) >= 0:
        raise ValueError("Population benchmarks require a game client")
    if probe:
        mode, plan = "probe", [0, 1]
    else:
        cadence = re.search(r"m_aPerfCadence\s*\{([^}]*)\}", settings)
        if cadence and cadence[1].strip():
            periods = [int(p) for p in cadence[1].split()]
            if any(not 1 <= p <= 60 for p in periods) or setting(settings, "m_iPerfPeriod"):
                raise ValueError("Invalid cadence sweep")
            mode, plan = "cadence", [0, 16, *[p for p in periods if p != 16], 16, 0]
        elif setting(settings, "m_bPerfTune"):
            mode, plan = "tune", [0, 1]
        else:
            mode, plan = "baseline", [0, 1, 1, 0]
    if (mode == "tune") != bool(baseline):
        raise ValueError("The tune benchmark needs its stable --baseline file")
    if setting(settings, "m_bPerfQuick") and mode != "baseline":
        raise ValueError("Quick samples require the baseline fixture")
    return mode, plan


def digest(path):
    hasher = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            hasher.update(chunk)
    return hasher.hexdigest()


def identity(root, settings):
    files = [
        "addon/NobodysSea.gproj", "addon/Worlds/Testing/NS_OceanTest/NS_OceanTest.ent", "TestContent/NobodysSeaTestContent.gproj",
        "TestContent/Prefabs/Testing/Fixtures/NS_CurrentPerformance.et", "TestContent/Prefabs/Testing/NS_PerformanceHeavySphere.et",
        "TestContent/Scripts/Game/Testing/NS_CurrentPerformanceComponent.c", "TestContent/Scripts/Game/Testing/NS_CurrentRangePerformance.c",
        "TestContent/Scripts/Game/Testing/NS_CurrentCadencePerformance.c", "TestContent/Scripts/Game/Testing/NS_CurrentClientScriptPerformance.c",
    ]
    return {**{f: digest(root / f) for f in files}, "analyzer": digest(Path(__file__)),
            "server": digest(server_executable()), "layoutRadius": setting(settings, "m_iPerfLayoutRadius", 200),
            "settleSeconds": setting(settings, "m_fPerfSettleSeconds", 20)}


def measure(log, plan, mode, period):
    events = {}
    for event, text in re.findall(r"NS_SCENE_PERF event=(\w+) ([^\r\n]+)", log):
        fields = dict(re.findall(r"(\w+)=(\S+)", text))
        if "phase" in fields:
            events[(int(fields["phase"]), event)] = fields

    def value(phase, event, field):
        number = float(events[(phase, event)][field])
        if not math.isfinite(number) or (number < 0 and field not in {"near_dx", "far_dx", "remote_dx", "mean_dx_m"}):
            raise ValueError(f"Phase {phase} has invalid {field}")
        return number

    rows = []
    for phase, cadence in enumerate(plan):
        expected = {
            "server_phase": {"wet": 999, "roster": 999},
            "range_state": {"present": 999, "near": 111, "far": 222, "remote": 666, "simulated": 999,
                            "collision_only": 0, "client_far_touched": 0, "client_near_touched": 0,
                            "client_responsive": 0, "client_impulses": 0},
            "range_motion": dict.fromkeys(("contacts", "bad_geometry", "unexpected_state", "untracked"), 0),
        }
        for event, requirements in expected.items():
            for field, wanted in requirements.items():
                if value(phase, event, field) != wanted:
                    raise ValueError(f"Phase {phase} {event}: expected {field}={wanted}")
        frames = value(phase, "server_phase", "profile_frames")
        impulses = value(phase, "server_phase", "impulses")
        if frames < 30 or bool(impulses) != bool(cadence) or value(phase, "range_motion", "max_angular_rps") > 1:
            raise ValueError(f"Phase {phase} failed its frame, current impulse or spin check")
        row = {f: value(phase, "range_motion", f) for f in ("near_dx", "far_dx", "remote_dx", "max_tilt_deg")}
        row.update(phase=phase, profile_frames=frames, impulses=impulses,
                   frame=value(phase, "server_timing", "frame_p50"), sim=value(phase, "server_timing", "sim_p50"))
        if period or mode == "cadence":
            row.update({f: value(phase, "server_cadence", f) for f in ("actual_steps", "step_s", "peak_push_mps", "mean_dx_m")})
            if mode == "cadence" and row["actual_steps"] != cadence:
                raise ValueError(f"Phase {phase} failed to run its requested cadence")
        rows.append(row)
    return rows


def report(log, session, mode, plan, settings, fingerprint, baseline):
    rows = measure(log, plan, mode, setting(settings, "m_iPerfPeriod"))
    result = {"identity": fingerprint, "mode": mode, "phases": rows}
    stable = True
    if mode == "tune":
        ref = baseline["phases"]
        comparisons = {}
        for field in ("frame", "sim"):
            off = (ref[0][field] + ref[3][field]) / 2
            on = (ref[1][field] + ref[2][field]) / 2
            comparisons[field] = dict(baselineOffMs=off, baselineOnMs=on, tuneOffMs=rows[0][field],
                                      tuneOnMs=rows[1][field], offShiftPct=100 * (rows[0][field] / off - 1),
                                      onShiftPct=100 * (rows[1][field] / on - 1))
        stable = abs(comparisons["frame"]["offShiftPct"]) <= 10
        result["comparisons"] = comparisons
    elif mode in {"cadence", "baseline"}:
        stable = abs(rows[-1]["frame"] / rows[0]["frame"] - 1) <= .100000001
        if mode == "cadence":
            stable &= abs(rows[-2]["frame"] / rows[1]["frame"] - 1) <= .100000001
            (session / "cadence.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
            result["phases"] = [rows[i] for i in (0, 1, -2, -1)]
        result["mode"] = "baseline"
    result["stable"] = stable
    path = session / ({"probe": "measurement", "tune": "comparison"}.get(mode, "baseline" if stable else "baseline-candidate") + ".json")
    path.write_text(json.dumps(result, indent=2), encoding="utf-8")
    print(f"Measurements: {path}")
    if not stable:
        raise ValueError("Repeated or baseline control timings drifted more than ten percent")
