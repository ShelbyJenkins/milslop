"""Summarize a completed live benchmark log; never launches an engine process."""

import argparse
import csv
import json
import math
from pathlib import Path
import re
import statistics
import sys


MARKER = "VDEP_BATCH_BENCH "
NUMERIC_FIELDS = (
    "trial condition round size spacing waveSize committed fullSizeMembers batches "
    "largestBatch deferred budgetDeferred latencyMs contractFailures budget serviceMs "
    "jobs maxJobMs maxFrameServiceMs planningMs finalValidationMs commitMs creationMs "
    "creationCalls batchPasses prefixes formations rotationRetries centreSearches "
    "centreMs exactChecks exactMs rollbacks solverPhysicalChecks groundRejected "
    "containmentRejected occupancyRejected frames maxHostFrameMs"
).split()
TIME_FIELDS = (
    "serviceMs planningMs finalValidationMs commitMs creationMs latencyMs "
    "maxJobMs maxFrameServiceMs maxHostFrameMs centreMs exactMs"
).split()
COUNTER_FIELDS = (
    "jobs batches deferred budgetDeferred creationCalls batchPasses prefixes formations "
    "rotationRetries centreSearches exactChecks rollbacks solverPhysicalChecks "
    "groundRejected containmentRejected occupancyRejected frames"
).split()
ROTATION_COUNTER_FIELDS = ("geometricPhases", "seatPermutations")
SCALING_FIELDS = ("admissionMs", "queueScanCalls", "queueScanRecords")


def read_run(path):
    runs = []
    active = None
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            if MARKER not in line:
                continue
            prefix, payload = line.split(MARKER, 1)
            # Enfusion Print(variable) wraps strings as: string name = 'value'.
            if re.search(r"\bstring \w+ = '$", prefix) and payload.rstrip().endswith("'"):
                payload = payload.rstrip()[:-1]
            fields = dict(re.findall(r"([A-Za-z][A-Za-z0-9_]*)=([^\s]+)", payload))
            event = fields.get("event")
            if fields.get("schema") != "1":
                raise ValueError("Unsupported or missing benchmark schema.")
            if event == "started":
                active = {"configuration": fields, "trials": [], "completion": None}
                runs.append(active)
            elif event == "trial":
                if active is None or active["completion"] is not None:
                    raise ValueError("Trial outside an active run; the log is incomplete.")
                active["trials"].append(fields)
            elif event == "complete":
                if active is None or active["completion"] is not None:
                    # A later readiness failure must not expose an older run as current.
                    active = {"configuration": {}, "trials": [], "completion": fields}
                    runs.append(active)
                else:
                    active["completion"] = fields
    if not runs:
        raise ValueError("No benchmark run found in this log.")
    run = runs[-1]
    completion = run["completion"]
    if not completion or completion.get("result") != "complete":
        raise ValueError("The latest run is incomplete or invalid; no comparison was produced.")
    config = run["configuration"]
    config["serviceTimingVersion"] = int(config.get("serviceTimingVersion", 1))
    if config["serviceTimingVersion"] == 2 and "pacing" not in config:
        raise ValueError("Missing pacing in the scaling benchmark configuration.")
    config.setdefault("pacing", "frame")
    config.setdefault("placement", "generated")
    if config["placement"] != "generated":
        raise ValueError("Reference/legacy-disc trials are diagnostic controls, not the current generated solver; keep them separate from throughput comparisons.")
    if config["pacing"] not in {"frame", "ordinary"} or config["serviceTimingVersion"] not in {1, 2}:
        raise ValueError("Unsupported pacing or service timing version.")
    for key in ("conditions", "waveSize", "warmups", "repetitions", "budget",
                "timeoutSeconds", "settleMs", "timerResolutionMs"):
        config[key] = int(config[key])
    expected = config["conditions"] * (config["warmups"] + config["repetitions"])
    if len(run["trials"]) != expected or int(completion["trials"]) != expected:
        raise ValueError("Trial count does not match the declared complete matrix.")
    identities = {}
    seen = set()
    for sequence, trial in enumerate(run["trials"], 1):
        has_rotation_metrics = "rotation" in trial
        trial.setdefault("rotation", "legacy")
        if config["serviceTimingVersion"] == 2 and "pacing" not in trial:
            raise ValueError(f"Trial {sequence}: missing pacing.")
        trial.setdefault("pacing", "frame")
        if trial["pacing"] != config["pacing"]:
            raise ValueError(f"Trial {sequence}: pacing changed within the run.")
        for key in SCALING_FIELDS:
            if config["serviceTimingVersion"] == 2 and key not in trial:
                raise ValueError(f"Trial {sequence}: missing {key}.")
            trial[key] = int(trial[key]) if key in trial else None
            if trial[key] is not None and trial[key] < 0:
                raise ValueError(f"Trial {sequence}: invalid {key}.")
        if trial["rotation"] not in {"legacy", "deduplicated", "distinct"}:
            raise ValueError(f"Trial {sequence}: unknown rotation strategy.")
        for key in ROTATION_COUNTER_FIELDS:
            trial[key] = int(trial[key]) if has_rotation_metrics else None
            if trial[key] is not None and trial[key] < 0:
                raise ValueError(f"Trial {sequence}: invalid {key}.")
        for key in NUMERIC_FIELDS:
            trial[key] = float(trial[key])
            if not math.isfinite(trial[key]) or trial[key] < 0:
                raise ValueError(f"Trial {sequence}: invalid {key}.")
        for key in set(NUMERIC_FIELDS) - {"spacing", "maxHostFrameMs"}:
            if not trial[key].is_integer():
                raise ValueError(f"Trial {sequence}: fractional count/tick field {key}.")
            trial[key] = int(trial[key])
        if trial["warmup"].lower() not in {"0", "1", "true", "false"}:
            raise ValueError(f"Trial {sequence}: invalid warmup marker.")
        trial["warmup"] = trial["warmup"].lower() in {"1", "true"}
        condition = trial["condition"]
        round_number = trial["round"]
        if (trial["trial"] != sequence or not 0 <= condition < config["conditions"]
                or not 1 <= round_number <= config["warmups"] + config["repetitions"]
                or trial["warmup"] != (round_number <= config["warmups"])
                or trial["waveSize"] != config["waveSize"] or trial["budget"] != config["budget"]
                or trial["contractFailures"] != 0 or (condition, round_number) in seen):
            raise ValueError(f"Trial {sequence}: inconsistent identity/configuration or invalid bodies.")
        seen.add((condition, round_number))
        if has_rotation_metrics and sum(trial[key] for key in ROTATION_COUNTER_FIELDS) != trial["formations"]:
            raise ValueError(f"Trial {sequence}: rotation counts do not cover every formation.")
        identity = (trial["scenario"], trial["size"], trial["spacing"], trial["rotation"])
        if identities.setdefault(condition, identity) != identity:
            raise ValueError("A condition changed within the run.")
        if (not 1 <= trial["size"] <= 32 or not 0.5 <= trial["spacing"] <= 3
                or config["waveSize"] % trial["size"] != 0
                or not 0 <= trial["fullSizeMembers"] <= trial["committed"] <= config["waveSize"]
                or trial["largestBatch"] > trial["size"]):
            raise ValueError(f"Trial {sequence}: impossible batch counts/settings.")
        outcome = trial["outcome"]
        if outcome not in {"full", "fallback", "failed", "timeout"}:
            raise ValueError(f"Trial {sequence}: invalid outcome {outcome}.")
        if ((outcome == "full" and trial["fullSizeMembers"] != config["waveSize"])
                or (outcome == "fallback" and (trial["committed"] != config["waveSize"]
                    or trial["fullSizeMembers"] == config["waveSize"]))
                or (outcome in {"failed", "timeout"} and trial["committed"] == config["waveSize"])):
            raise ValueError(f"Trial {sequence}: outcome contradicts completion counts.")
    if len(set(identities.values())) != config["conditions"]:
        raise ValueError("Duplicate matrix conditions.")
    run["runIndexInLog"] = len(runs)
    return run


def percentile(values, quantile):
    """Nearest-rank percentile; no invented sub-millisecond individual timings."""
    return sorted(values)[max(0, math.ceil(len(values) * quantile) - 1)]


def summarize(run):
    groups = {}
    for trial in run["trials"]:
        if not trial["warmup"]:
            groups.setdefault(trial["condition"], []).append(trial)
    summaries = []
    for condition in sorted(groups):
        trials = groups[condition]
        first = trials[0]
        offered = sum(t["waveSize"] for t in trials)
        committed = sum(t["committed"] for t in trials)
        row = {key: first[key] for key in ("condition", "scenario", "size", "spacing", "rotation", "waveSize", "budget", "pacing")}
        row["samples"] = len(trials)
        for outcome in ("full", "fallback", "failed", "timeout"):
            row[outcome + "Waves"] = sum(t["outcome"] == outcome for t in trials)
        row["fullWavePercent"] = 100 * row["fullWaves"] / len(trials)
        row["completionPercent"] = 100 * committed / offered
        row["fullBatchMemberPercent"] = 100 * sum(t["fullSizeMembers"] for t in trials) / offered
        row["serviceMsPerCommittedBody"] = sum(t["serviceMs"] for t in trials) / committed if committed else None
        # Keep timeout/fallback work in the distribution; quality columns travel with it.
        for key in TIME_FIELDS:
            values = [t[key] for t in trials]
            row[key + "Mean"] = statistics.mean(values)
            row[key + "Median"] = statistics.median(values)
            row[key + "P95"] = percentile(values, 0.95)
            row[key + "Max"] = max(values)
        for key in COUNTER_FIELDS:
            row[key + "Mean"] = statistics.mean(t[key] for t in trials)
        for key in ROTATION_COUNTER_FIELDS:
            values = [t[key] for t in trials]
            row[key + "Mean"] = statistics.mean(values) if None not in values else None
        values = [t["admissionMs"] for t in trials]
        for suffix, statistic in (("Mean", statistics.mean), ("Median", statistics.median),
                                  ("P95", lambda v: percentile(v, 0.95)), ("Max", max)):
            row["admissionMs" + suffix] = statistic(values) if None not in values else None
        for key in ("queueScanCalls", "queueScanRecords"):
            values = [t[key] for t in trials]
            row[key + "Mean"] = statistics.mean(values) if None not in values else None
        summaries.append(row)
    return summaries


def write_csv(path, rows):
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def comparison_row(row, previous):
    delta = {key: row[key] for key in ("scenario", "size", "spacing")}
    delta["baselineRotation"] = previous.get("rotation", "legacy")
    delta["currentRotation"] = row["rotation"]
    delta["bothFullySuccessful"] = row["fullWavePercent"] == previous["fullWavePercent"] == 100
    delta["baselineBudget"] = previous["budget"]
    delta["currentBudget"] = row["budget"]
    delta["baselineSamples"] = previous["samples"]
    delta["currentSamples"] = row["samples"]
    for key in ("fullWavePercent", "completionPercent", "fullBatchMemberPercent",
                "serviceMsP95", "planningMsP95", "maxFrameServiceMsP95", "latencyMsP95",
                "exactChecksMean", "rotationRetriesMean"):
        delta[key + "Before"] = previous[key]
        delta[key + "After"] = row[key]
        delta[key + "Delta"] = row[key] - previous[key]
    return delta


def compare_rotations(rows):
    baseline = {(r["scenario"], r["size"], r["spacing"]): r for r in rows if r["rotation"] == "legacy"}
    return [comparison_row(row, baseline[(row["scenario"], row["size"], row["spacing"])])
            for row in rows if row["rotation"] != "legacy"
            and (row["scenario"], row["size"], row["spacing"]) in baseline]


def compare(current, baseline):
    if baseline.get("schema") != 1 or baseline.get("environment") != current["environment"]:
        raise ValueError("Comparison requires the same environment label and summary schema.")
    for key in ("waveSize", "timeoutSeconds", "settleMs", "console", "timerResolutionMs"):
        if baseline["configuration"][key] != current["configuration"][key]:
            raise ValueError(f"Comparison requires the same {key}.")
    for key, default in (("pacing", "frame"), ("serviceTimingVersion", 1)):
        if baseline["configuration"].get(key, default) != current["configuration"].get(key, default):
            raise ValueError(f"Comparison requires the same {key}.")
    old = {(r["scenario"], r["size"], r["spacing"], r.get("rotation", "legacy")): r for r in baseline["conditions"]}
    rows = []
    for row in current["conditions"]:
        previous = old.get((row["scenario"], row["size"], row["spacing"], row["rotation"]))
        if previous is None:
            continue
        rows.append(comparison_row(row, previous))
    if not rows:
        raise ValueError("No matching benchmark conditions to compare.")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True, help="New directory outside the checkout")
    parser.add_argument("--label", required=True, help="Operator label identifying the build/change")
    parser.add_argument("--environment", required=True, help="Same host, engine mode, FPS cap and attendance label for comparable runs")
    parser.add_argument("--compare", type=Path, help="Earlier summary.json from the same environment")
    args = parser.parse_args()
    output = args.output_dir.resolve()
    checkout = Path(__file__).resolve().parents[3]
    if output == checkout or checkout in output.parents:
        raise ValueError("Keep generated benchmark records outside the checkout.")
    if output.exists():
        raise ValueError("Choose a new output directory; existing reports are never overwritten.")
    run = read_run(args.log)
    report = {
        "schema": 1, "label": args.label, "environment": args.environment,
        "sourceLog": str(args.log.resolve()), "runIndexInLog": run["runIndexInLog"],
        "configuration": run["configuration"], "conditions": summarize(run),
        "notes": [
            "Warm-ups are excluded; all measured outcomes, including timeouts, are included.",
            "Elapsed timers have 1 ms resolution. Zero means below measurement resolution, not free.",
            "Service includes planning, final validation and commit. Creation is inside commit; geometry timers overlap planning/final validation.",
            "maxFrameServiceMs is measured service work in one server frame. maxHostFrameMs includes other engine work.",
            "Pacing is either the frame-paced workload or the ordinary shared attempt cadence; neither includes AL's pre-enqueue death delay or possession.",
            "Admission time counts ready-peer scans inside service time. Queue scan records count repeated visits, not unique requests.",
            "Service timing version 2 counts nested solo worker time once and excludes ordinary solo creation from planning. Earlier versions are not timing-comparable.",
            "P95 is nearest-rank across waves. For peak fields it is the p95 of wave peaks, not of all frames/jobs.",
            "Timeout latency is censored at the observation deadline; it is not successful completion latency.",
            "Build/environment labels are supplied by the operator, not verified by the engine.",
        ],
    }
    comparison = None
    if args.compare:
        comparison = compare(report, json.loads(args.compare.read_text(encoding="utf-8")))
    output.mkdir(parents=True)
    write_csv(output / "trials.csv", run["trials"])
    write_csv(output / "summary.csv", report["conditions"])
    (output / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if comparison:
        write_csv(output / "comparison.csv", comparison)
    rotation_comparison = compare_rotations(report["conditions"])
    if rotation_comparison:
        write_csv(output / "rotation-comparison.csv", rotation_comparison)
    print("Scenario       Rotation       Size Spacing  Full% Fallback Timeout  Service median/p95 ms  Peak service/frame ms")
    for row in report["conditions"]:
        print(f"{row['scenario']:<14} {row['rotation']:<14} {row['size']:>4} {row['spacing']:>7.2f} "
              f"{row['fullWavePercent']:>6.1f} {row['fallbackWaves']:>8} {row['timeoutWaves']:>7} "
              f"{row['serviceMsMedian']:>11.1f}/{row['serviceMsP95']:<10.1f} {row['maxFrameServiceMsMax']:>10.1f}")
    print(f"\nReports: {output}")
    if run["configuration"]["repetitions"] < 20:
        print("Few samples: use at least 20 measured waves per condition before interpreting p95.")
    print("Compare cost together with full-batch success and completion rates. Timings include unsuccessful work.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"Benchmark summary error: {error}", file=sys.stderr)
        sys.exit(1)
