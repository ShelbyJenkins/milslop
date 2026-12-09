"""Correlate real AL human spawns with one or more diagnostic client logs."""

import argparse
import csv
import json
from pathlib import Path
import re
import statistics
import sys


MARKERS = ("MS_SPAWN_BENCH ", "AL_SPAWN_BENCH ")
DAY_MS = 86_400_000
TIME = re.compile(r"^(\d{2}):(\d{2}):(\d{2})\.(\d{3})\s")
FIELDS = re.compile(r"([A-Za-z][A-Za-z0-9_]*)=([^\s]+)")


def read_events(path, side):
    events = []
    day = 0
    previous = None
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            marker = next((value for value in MARKERS if value in line), None)
            if marker is None:
                continue
            stamp = TIME.match(line)
            if not stamp:
                raise ValueError(f"{path}: benchmark line lacks the engine wall-clock timestamp.")
            h, m, s, ms = map(int, stamp.groups())
            wall = ((h * 60 + m) * 60 + s) * 1000 + ms
            if previous is not None and wall < previous - DAY_MS / 2:
                day += DAY_MS
            previous = wall
            event = dict(FIELDS.findall(line.split(marker, 1)[1]))
            if event.get("schema") != "1" or event.get("side") != side:
                raise ValueError(f"{path}: unsupported schema or wrong process role.")
            for key in ("tick", "logTick", "playerId"):
                event[key] = int(event[key])
            if event["logTick"] < event["tick"]:
                raise ValueError(f"{path}: observation tick follows its log tick.")
            event["wallMs"] = wall + day - (event["logTick"] - event["tick"])
            events.append(event)
    if not events:
        raise ValueError(f"{path}: no {side} benchmark events; enable -alSpawnBenchmark.")
    return events


def request_key(event):
    return event.get("sequence"), event.get("request"), event["playerId"]


def distribution(values):
    if not values:
        return {"samples": 0, "median": None, "max": None}
    # The first attended baseline can be small. Do not invent a useful tail
    # percentile from a handful of handoffs.
    return {"samples": len(values), "median": statistics.median(values), "max": max(values)}


def write_csv(path, rows):
    if not rows:
        return
    keys = list(dict.fromkeys(key for row in rows for key in row))
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=keys)
        writer.writeheader()
        writer.writerows(rows)


def first_event(events, name, body, player=None):
    return next((e for e in events if e["event"] == name and e.get("body") == body
                 and (player is None or e["playerId"] == player)), None)


def read_script_errors(path):
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        return [line.rstrip() for line in stream if re.search(r"SCRIPT\s+\(E\)", line)]


def read_match_context(path):
    phases = []
    populations = []
    frame_windows = []
    script_errors = 0
    host_phase = "unknown"
    crossed_phase = False
    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            if re.search(r"SCRIPT\s+\(E\)", line):
                script_errors += 1
            if "MS_HOST event=phase " in line:
                event = dict(FIELDS.findall(line.split("MS_HOST ", 1)[1]))
                phases.append({key: event.get(key) for key in ("sequence", "phase", "arena", "entry")})
                if event.get("phase") != host_phase:
                    host_phase = event.get("phase", "unknown")
                    crossed_phase = True
            elif "AL_POPULATION event=live_begin " in line:
                event = dict(FIELDS.findall(line.split("AL_POPULATION ", 1)[1]))
                # Team entries contain nested key/value pairs; isolate their
                # token before parsing counts so they cannot shadow fields.
                teams = re.search(r"\bteams=(\S+)", line)
                humans = None
                if teams:
                    counts = re.findall(r":humans=(\d+)", teams[1])
                    if counts:
                        humans = sum(map(int, counts))
                populations.append({"sequence": event.get("sequence"), "humans": humans,
                                    "livingBots": int(event["livingBots"]) if "livingBots" in event else None})
            elif "VDEP_SPAWN_PERF event=frame_window " in line:
                window = {key: value.rstrip("'") for key, value in
                          FIELDS.findall(line.split("VDEP_SPAWN_PERF ", 1)[1])}
                # The VoroDeploy label belongs to its last spawn request and
                # can remain STARTING throughout LIVE. Use host events, and
                # keep windows that cross a logged phase boundary separate.
                window["hostPhase"] = "TRANSITION" if crossed_phase else host_phase
                frame_windows.append(window)
                crossed_phase = False
    frames_by_phase = {}
    for phase in sorted({window["hostPhase"] for window in frame_windows}):
        windows = [w for w in frame_windows if w["hostPhase"] == phase]
        frames = sum(int(w["frames"]) for w in windows)
        frames_by_phase[phase] = {
            "windows": len(windows), "frames": frames,
            "meanMs": sum(int(w["frames"]) * float(w["frameAverageMs"]) for w in windows) / frames if frames else None,
            "maxMs": max(float(w["frameMaximumMs"]) for w in windows),
            **{key: sum(int(w[key]) for w in windows) for key in
               ("framesOver16_7", "framesOver33_3", "framesOver50", "framesOver100")},
        }
    return {"phases": phases, "livePopulations": populations,
            "serverFramesByPhase": frames_by_phase, "serverScriptErrors": script_errors}


def assess_population(server, context, manifest, owner_rows):
    samples = [dict(event) for event in server if event["event"] == "population"]
    for sample in samples:
        for key in ("livingBots", "livingHumans", "connectedHumans", "assignedHumans", "desiredBots", "totalLiving"):
            sample[key] = int(sample[key])
            if sample[key] < 0:
                raise ValueError("Negative population count in a benchmark snapshot.")
        if sample["totalLiving"] != sample["livingBots"] + sample["livingHumans"]:
            raise ValueError("Population snapshot totals disagree.")
    requested = bool(manifest and manifest.get("fullPopulation"))
    capacity = manifest.get("capacity") if manifest else None
    humans = manifest.get("expectedConnectedHumans", 1) if manifest else 1
    required = set(manifest.get("requiredPlaylistEntries", [])) if manifest else set()
    report = {"requested": requested, "capacity": capacity, "expectedConnectedHumans": humans,
              "samples": len(samples), "peakLivingCombatants": max((s["totalLiving"] for s in samples), default=None),
              "rounds": [], "issues": [], "status": "not_requested"}
    if not requested:
        return report, samples
    if not isinstance(capacity, int) or not isinstance(humans, int) or not 0 < humans < capacity <= 128:
        raise ValueError("Invalid full-population capacity or expected human count in manifest.")
    required.update(e["entry"] for e in server if e["event"] == "playlist_entry"
                    and int(e["minHumans"]) <= humans <= int(e["maxHumans"]))
    report["requiredPlaylistEntries"] = sorted(required)
    live_rounds = {p["sequence"]: p for p in context["phases"] if p["phase"] == "LIVE"}
    completed = {p["sequence"] for p in context["phases"] if p["phase"] == "COMPLETE"}
    combat_handoffs = {r["sequence"] for r in owner_rows if r["serverCompleted"] and r["firstUpdateObserved"]
                       and r.get("warmup") == "0" and r.get("roundStart") == "1"}
    covered = set()
    for sequence, phase in live_rounds.items():
        observed = [s for s in samples if s.get("sequence") == sequence and s.get("phase") == "LIVE"]
        targets_match = bool(observed) and all(s["desiredBots"] == capacity - humans
                                             and s["assignedHumans"] == humans
                                             and s["connectedHumans"] == humans for s in observed)
        full = [s for s in observed if s["livingBots"] == capacity - humans and s["livingHumans"] == humans
                and s["assignedHumans"] == humans and s["connectedHumans"] == humans
                and s["desiredBots"] == capacity - humans]
        round_report = {"sequence": sequence, "arena": phase["arena"], "entry": phase["entry"],
                        "completed": sequence in completed, "pairedCombatHandoff": sequence in combat_handoffs,
                        "samples": len(observed), "populationTargetsMatch": targets_match,
                        "fullPopulationSamples": len(full),
                        "fullPopulationSamplePercent": 100 * len(full) / len(observed) if observed else None,
                        "livingCombatants": distribution([s["totalLiving"] for s in observed]),
                        "peakLivingBots": max((s["livingBots"] for s in observed), default=None),
                        "peakLivingHumans": max((s["livingHumans"] for s in observed), default=None)}
        report["rounds"].append(round_report)
        if not full or not targets_match or sequence not in combat_handoffs:
            report["issues"].append(f"Round {sequence} lacks full living population, matching targets, or a paired combat handoff.")
        elif sequence in completed:
            covered.add(phase["entry"])
    if not live_rounds:
        report["issues"].append("No LIVE round was observed.")
    if not required:
        report["issues"].append("No required playlist entries were identified for this player count.")
    for entry in sorted(required - covered):
        report["issues"].append(f"No completed round with full load and a paired combat handoff for {entry}.")
    if manifest.get("exerciseRespawn") and not any(r["serverCompleted"] and r["firstUpdateObserved"]
            and r.get("warmup") == "0" and r.get("roundStart") == "0" for r in owner_rows):
        report["issues"].append("No completed ordinary combat respawn was paired with the client.")
    report["status"] = "incomplete" if report["issues"] else "full_load_observed"
    return report, samples


def correlate(server, clients, same_machine):
    queued = {request_key(e): e for e in server if e["event"] == "queued"}
    materialized = [e for e in server if e["event"] == "materialized"]
    rows = []
    seen_bodies = set()
    for event in materialized:
        body = event["body"]
        if body == "none" or body in seen_bodies:
            raise ValueError("A materialized body has a missing or reused replication ID; correlation is ambiguous.")
        seen_bodies.add(body)
        key = request_key(event)
        request = queued.get(key)
        possession = first_event(server, "possession_requested", body)
        completed = first_event(server, "server_possessed", body)
        creation = first_event(server, "create", body) or first_event(server, "create_warmup", body)
        for client_name, client in clients:
            controlled = first_event(client, "client_controlled", body, event["playerId"])
            updated = first_event(client, "client_first_update", body, event["playerId"])
            proxy = first_event(client, "proxy_init", body)
            row = {key: event.get(key) for key in (
                "playerId", "body", "sequence", "request", "warmup", "roundStart", "batchId", "batchIndex", "batchSize")}
            row.update(client=client_name, serverCompleted=completed is not None,
                       proxyObserved=proxy is not None, clientControlled=controlled is not None,
                       firstUpdateObserved=updated is not None)
            row["queueToMaterializedMs"] = event["tick"] - request["tick"] if request else None
            row["nativeCreateMs"] = int(creation["elapsedMs"]) if creation else None
            row["createNetAllocationDelta"] = int(creation["allocations"]) if creation else None
            row["serverPossessionMs"] = completed["tick"] - possession["tick"] if completed and possession else None
            row["controlToFirstUpdateMs"] = updated["tick"] - controlled["tick"] if updated and controlled else None
            row["materializedToControlEstimateMs"] = controlled["wallMs"] - event["wallMs"] if same_machine and controlled else None
            row["creationToProxyEstimateMs"] = proxy["wallMs"] - creation["wallMs"] if same_machine and proxy and creation else None
            row["queueToFirstUpdateEstimateMs"] = updated["wallMs"] - request["wallMs"] if same_machine and updated and request else None
            row["expectedYaw"] = float(event["yaw"]) if "yaw" in event else None
            row["initialControlledYaw"] = float(controlled["yaw"]) if controlled and "yaw" in controlled else None
            row["initialYawErrorDegrees"] = None
            if row["expectedYaw"] is not None and row["initialControlledYaw"] is not None:
                row["initialYawErrorDegrees"] = abs((row["initialControlledYaw"] - row["expectedYaw"] + 180) % 360 - 180)
            rows.append(row)
    return rows, len(queued), len(materialized)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server_log", type=Path)
    parser.add_argument("--client-log", type=Path, action="append", required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--same-machine", action="store_true", help="Server and clients used this same machine/wall clock; permits estimated cross-process intervals")
    parser.add_argument("--manifest", type=Path, help="Launcher manifest containing configuration and fixture limitations")
    parser.add_argument("--reviewer-note", default="", help="Actual observed camera/input/facing behavior; omit until a reviewer has watched it")
    args = parser.parse_args()
    manifest_path = args.manifest or args.server_log.resolve().parent.parent.parent / "manifest.json"
    manifest = None
    if args.manifest or manifest_path.exists():
        manifest = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
        if manifest.get("schema") != 1:
            raise ValueError("Unsupported launcher manifest schema.")
        if not args.reviewer_note:
            args.reviewer_note = manifest.get("reviewerObservation", "")
    output = args.output_dir.resolve()
    checkout = Path(__file__).resolve().parents[4]
    if output == checkout or checkout in output.parents or output.exists():
        raise ValueError("Choose a new output directory outside the checkout.")
    server = read_events(args.server_log, "server")
    clients = []
    client_script_errors = {}
    for index, path in enumerate(args.client_log, 1):
        events = read_events(path, "client")
        client_script_errors[f"client{index}"] = read_script_errors(path)
        if args.same_machine:
            # Logs omit the date. Align only an integral day, never an unknown
            # process tick offset. Each event retains its own observation tick.
            shift = round((server[0]["wallMs"] - events[0]["wallMs"]) / DAY_MS) * DAY_MS
            for event in events:
                event["wallMs"] += shift
        clients.append((f"client{index}", events))
    rows, queued, materialized = correlate(server, clients, args.same_machine)
    owner_rows = [row for row in rows if row["clientControlled"]]
    context = read_match_context(args.server_log)
    population, population_samples = assess_population(server, context, manifest, owner_rows)
    phase_metrics = {}
    for phase in ("create", "create_warmup", "loadout", "prestage", "warmup_loadout"):
        phase_metrics[phase] = distribution([int(e["elapsedMs"]) for e in server if e["event"] == phase])
    handoff_metrics = {}
    for field in ("queueToMaterializedMs", "serverPossessionMs", "controlToFirstUpdateMs",
                  "materializedToControlEstimateMs", "queueToFirstUpdateEstimateMs", "initialYawErrorDegrees"):
        handoff_metrics[field] = distribution([r[field] for r in owner_rows if r[field] is not None])
    client_frames = {}
    for name, events in clients:
        windows = [event for event in events if event["event"] == "client_frames"]
        samples = sum(int(w["samples"]) for w in windows)
        client_frames[name] = {
            "windows": len(windows), "samples": samples,
            "meanMs": sum(int(w["totalMs"]) for w in windows) / samples if samples else None,
            "maxMs": max((int(w["maxMs"]) for w in windows), default=None),
            **{key: sum(int(w[key]) for w in windows) for key in ("over16", "over33", "over50", "over100")},
        }
    matched = sum(r["serverCompleted"] and r["firstUpdateObserved"] for r in owner_rows)
    completed_requests = set()
    cancellation_context = {"beforePossessionCompleted": 0, "afterPossessionCompleted": 0}
    for event in server:
        if event["event"] == "server_possessed":
            completed_requests.add(request_key(event))
        elif event["event"] == "cancelled":
            key = "afterPossessionCompleted" if request_key(event) in completed_requests else "beforePossessionCompleted"
            cancellation_context[key] += 1
    report = {
        "schema": 1, "serverLog": str(args.server_log.resolve()),
        "clientLogs": [str(path.resolve()) for path in args.client_log],
        "sameMachine": args.same_machine, "reviewerNote": args.reviewer_note,
        "runManifest": manifest,
        "matchContext": context, "fullPopulation": population,
        "clientScriptErrors": client_script_errors,
        "status": ("incomplete" if not matched or population["issues"] else
                   "full_load_observed" if population["requested"] else "paired_handoffs"),
        "queuedRequests": queued, "materializedBodies": materialized,
        "controlledBodies": len(owner_rows), "matchedCompletedHandoffs": matched,
        "terminalNotifications": {name: sum(e["event"] == name for e in server)
                                  for name in ("failed", "rollback", "cancelled")},
        "cancellationContext": cancellation_context,
        "serverPhaseMs": phase_metrics, "handoffMeasurements": handoff_metrics,
        "clientFrames": client_frames,
        "notes": [
            "Engine elapsed ticks start separately in each process. They are never subtracted across processes.",
            "Same-machine cross-process estimates use engine log wall timestamps, corrected for deferred logging. They include scheduling and logging uncertainty; they are not pure network latency.",
            "Proxy init is a script initialization observation. The first controller update is a control callback. Neither proves rendered visibility or usable input; those require the reviewer note.",
            "Native creation and loadout timers exclude their own logging. Other enabled telemetry still affects the instrumented session.",
            "Allocation deltas are changes in outstanding allocation counts, not counts of allocation operations.",
            "Elapsed timers and frame intervals have 1 ms granularity; zero can mean shorter than one tick.",
            "Client frame intervals include all work on the shared machine and are not attributed to spawning automatically.",
            "Cancellation after a completed possession can be normal retirement at a match transition; it is reported separately from cancellation of a pending request.",
            "A local client/server accelerated rotation is an exploratory baseline; it does not establish remote-network behavior or release-gate performance.",
            "Full-load checks require living bots and a controlled living human in the same LIVE snapshot, plus completed playlist coverage and paired combat handoffs. Combat deaths can lower later samples; sample percentage is not continuous uptime.",
            "Server frame windows are grouped by host phase events in log order. Windows crossing a logged phase boundary are TRANSITION; VoroDeploy's last-request phase label is not the active match phase.",
        ],
    }
    output.mkdir(parents=True)
    write_csv(output / "handoffs.csv", rows)
    write_csv(output / "population.csv", population_samples)
    write_csv(output / "server-events.csv", server)
    for name, events in clients:
        write_csv(output / f"{name}-events.csv", events)
    (output / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Requests {queued}; materialized {materialized}; locally controlled {len(owner_rows)}; paired completed handoffs {matched}")
    for phase, metrics in phase_metrics.items():
        print(f"{phase}: {metrics}")
    print(f"Handoff measurements: {handoff_metrics}")
    print(f"Client frame intervals: {client_frames}")
    print(f"Full-population check: {population['status']}; peak living combatants: {population['peakLivingCombatants']}")
    for issue in population["issues"]:
        print(f"Population check: {issue}")
    print(f"Reviewer observation: {args.reviewer_note or 'Not supplied; presentation remains unverified.'}")
    print(f"Reports: {output}")
    if not matched:
        raise ValueError("No completed server/client handoff pair; report is explicitly incomplete.")
    if population["issues"]:
        raise ValueError("Full-population run did not satisfy its population and coverage checks; see summary.json.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"AL spawn summary error: {error}", file=sys.stderr)
        sys.exit(1)
