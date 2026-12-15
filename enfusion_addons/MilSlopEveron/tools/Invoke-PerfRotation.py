"""Run the Everon performance rotation or summarize an existing authority log."""

import argparse
from collections import Counter, defaultdict
from contextlib import nullcontext
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import platform
import re
import shlex
import subprocess
import sys
import tempfile
import time


REPO = Path(__file__).resolve().parents[4]
sys.path.insert(0, str(REPO / "tools"))
from enfusion_projects import addon_roots
from headless import CLYDE, extra_addon_roots, server_lock, private_server_runtime, world_arguments

PROJECT = REPO / "milslop/enfusion_addons/MilSlopEveron/addon/MilSlopEveron.gproj"
FIXTURE = REPO / "EnfusionMods/tools/MilSlop/aggressive-loitering-perf-rotation-120.json"
COUNTERS = ("over16_7", "over33_3", "over50", "over100")
STAMP = re.compile(r"^(\d\d):(\d\d):(\d\d)\.(\d{3})")
FIELDS = re.compile(r"(?:^|\s)(\w+)=([^\s']*)")


def population(row):
    if "teams" in row:
        teams = [re.fullmatch(r"[^:,]+:bots=(\d+):humans=(\d+)", item) for item in row["teams"].split(",")]
        if all(teams):
            return sum(int(team[1]) for team in teams), sum(int(team[2]) for team in teams)
    elif "humans" in row:
        return sum(int(row.get(key, 0)) for key in ("desiredUS", "desiredUSSR", "desiredFIA")), int(row["humans"])
    return None


def metrics(log, args):
    capacity = args.bots
    phases, population_lines, starts = [], [], []
    groups, windows = defaultdict(Counter), Counter()
    first = last = first_memory = last_memory = None
    config = version = ""
    with log.open(encoding="utf-8-sig", errors="replace") as stream:
        for line in stream:
            stamp = STAMP.match(line)
            if stamp:
                h, m, s, ms = map(int, stamp.groups())
                last = ((h * 60 + m) * 60 + s) * 1000 + ms
                if first is None:
                    first = last
            if "Creating game instance(" in line:
                match = re.search(r"Creating game instance\([^)]*\), version ([0-9.]+) built ", line)
                if match:
                    version = match[1]
            if "MS_HOST event=phase " in line:
                phases.append(dict(FIELDS.findall(line.split("MS_HOST ", 1)[1])))
            elif "MS_CONFIG maxPlayers=" in line:
                capacity = int(dict(FIELDS.findall(line))["maxPlayers"])
            elif "AL_CONFIG event=loaded " in line:
                config = dict(FIELDS.findall(line)).get("id", config)
            elif "AL_POPULATION event=starting_begin " in line or "AL_POPULATION event=live_begin " in line:
                event = line[line.index("AL_POPULATION"):].rstrip()
                population_lines.append(event)
                if event.startswith("AL_POPULATION event=starting_begin "):
                    starts.append(population(dict(FIELDS.findall(event))))
            elif "VDEP_SPAWN_PERF event=frame_window " in line:
                row = dict(FIELDS.findall(line))
                last_memory = int(row.get("memoryKB", 0))
                if first_memory is None:
                    first_memory = last_memory
                for key in dict.fromkeys(("ALL", row.get("phase") or "ALL")):
                    group = groups[key]
                    windows[key] += 1
                    frames = int(row["frames"])
                    group["frames"] += frames
                    group["avgMs"] += frames * float(row["frameAverageMs"])
                    for dest, src in (("maxMs", "frameMaximumMs"), ("workerMaxMs", "workerMaximumMs"),
                                      ("materializeMaxMs", "materializationJobMaximumMs")):
                        group[dest] = max(group[dest], float(row.get(src, 0)))
                    for counter in COUNTERS:
                        group[counter] += int(row.get(f"framesOver{counter[4:]}", 0))
    for group in groups.values():
        group["avgMs"] = round(group["avgMs"] / group["frames"], 3) if group["frames"] else 0
        for key in ("maxMs", "workerMaxMs", "materializeMaxMs"):
            group[key] = round(group[key], 3)
    arenas = sorted({p["arena"] for p in phases if p.get("phase") == "LIVE" and p.get("arena")})
    completes = sum(p.get("phase") == "COMPLETE" for p in phases)
    attended = sum(pair is not None and pair[1] > 0 for pair in starts)
    matched = sum(pair is not None and sum(pair) == capacity for pair in starts)
    target = 3 * args.rotations
    record = dict(schema=2, timestampUtc=datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
                  capacity=capacity, engineVersion=version, configId=config,
                  machine=os.environ.get("COMPUTERNAME") or platform.node(),
                  rotations=args.rotations, maxFps=args.max_fps, completes=completes, targetCompletes=target,
                  rotationPass=completes >= target, arenas=arenas, arenaPass=len(arenas) >= 3,
                  roundStarts=len(starts), attendedRoundStarts=attended, attendedForced=args.attended,
                  attended=args.attended or (bool(starts) and attended == len(starts)),
                  populationTargetPass=len(starts) >= target and matched == len(starts),
                  frames=groups, frames100Pass="ALL" in groups and groups["ALL"]["over100"] == 0,
                  memoryFirstKB=first_memory, memoryLastKB=last_memory,
                  durationSeconds=round((last - first) % 86400000 / 1000, 1) if first is not None else None)
    return record, phases, population_lines, windows, matched


def eligible(record):
    return (record.get("schema") == 2 and record.get("capacity") == 120 and not record.get("dirty", True)
            and all(record.get(field) for field in ("rotationPass", "populationTargetPass", "arenaPass", "attended")))


def comparison(current, records):
    if not eligible(current):
        return ["Comparison requires a clean, complete, attended 120-capacity rotation with matching population targets."]
    fields = ("engineVersion", "machine", "configId", "maxFps", "rotations", "completes", "targetCompletes")
    baseline = next((r for r in reversed(records) if eligible(r) and (r.get("frames") or {}).get("ALL")
                     and all(current[k] and r.get(k) == current[k] for k in fields)), None)
    if baseline is None:
        return ["No matching attended baseline at capacity 120."]
    a, b = current["frames"].get("ALL"), baseline["frames"]["ALL"]
    if not a:
        return ["No frame windows available for comparison."]
    rows = [f"Baseline {baseline['timestampUtc']} revision {baseline['revision'][:8]}"]
    for field, regressed in (("over100", a["over100"] > 0), ("over50", a["over50"] > b["over50"] + 2),
                             ("over33_3", a["over33_3"] > max(b["over33_3"] + 4, b["over33_3"] * 1.5)),
                             ("maxMs", a["maxMs"] > max(33.4, b["maxMs"] * 1.2))):
        rows.append(f"- {field} {a[field]} vs {b[field]} — {'REGRESSION' if regressed else 'OK'}")
    if baseline.get("memoryFirstKB") is not None and current["memoryFirstKB"] is not None:
        drift = current["memoryLastKB"] - current["memoryFirstKB"]
        previous = baseline["memoryLastKB"] - baseline["memoryFirstKB"]
        rows.append(f"- Memory drift {drift} vs {previous} KB — {'WARNING' if drift > previous + 10240 else 'OK'}")
    return rows


def ledger_table(records):
    rows = ["# Performance rotation ledger", "",
            "| Date (UTC) | Revision | Dirty | Cap | Attended | Completes | Frames | >33.3 | >50 | >100 | Max ms | Mem drift KB |",
            "| --- | --- | --- | ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for r in reversed(records[-20:]):
        all_frames = (r.get("frames") or {}).get("ALL")
        if not all_frames:
            continue
        attendance = f"{r.get('attendedRoundStarts', '')}/{r.get('roundStarts', '')}" if r.get("attended") else "no"
        if r.get("attendedForced"):
            attendance += " (forced)"
        drift = r["memoryLastKB"] - r["memoryFirstKB"] if r.get("memoryFirstKB") is not None else ""
        rows.append(f"| {r['timestampUtc']} | {r['revision'][:8]} | {'yes' if r['dirty'] else ''} | {r['capacity']} "
                    f"| {attendance} | {r['completes']}/{r['targetCompletes']} | {all_frames['frames']} "
                    f"| {all_frames['over33_3']} | {all_frames['over50']} | {all_frames['over100']} "
                    f"| {all_frames['maxMs']:.3f} | {drift} |")
    return "\n".join(rows) + "\n"


def summarize(log, output, args, duration=None):
    r, phases, populations, windows, matched = metrics(log, args)
    if duration is not None:
        r["durationSeconds"] = round(duration, 1)
    r.update(revision="unknown", dirty=True)
    try:
        def git(*parts):
            return subprocess.check_output(["git", "-C", REPO, *parts], text=True, stderr=subprocess.DEVNULL).strip()
        r["revision"] = git("rev-parse", "HEAD")
        r["dirty"] = bool(git("status", "--porcelain"))
    except (OSError, subprocess.CalledProcessError):
        pass
    records = []
    ledger = args.ledger_dir / "perf-runs.jsonl"
    if ledger.exists():
        for number, line in enumerate(ledger.read_text(encoding="utf-8-sig").splitlines(), 1):
            if line.strip():
                try:
                    records.append(json.loads(line))
                except json.JSONDecodeError:
                    print(f"WARNING: invalid JSON in {ledger} line {number}, baseline may be missing", file=sys.stderr)
    def verdict(key):
        return "PASS" if r[key] else "FAIL"
    rows = ["# Perf rotation summary", "", "## Verdicts", "",
            f"- Rotation: {verdict('rotationPass')} — {r['completes']}/{r['targetCompletes']} COMPLETE phases",
            f"- Arena coverage: {verdict('arenaPass')} — {', '.join(r['arenas'])}",
            f"- No 100 ms spawn frames: {verdict('frames100Pass')}",
            f"- Population target: {verdict('populationTargetPass')} — {matched}/{r['roundStarts']} starts at capacity {r['capacity']}",
            f"- Attendance: {r['attendedRoundStarts']}/{r['roundStarts']} round starts",
            f"- Memory (KB): {r['memoryFirstKB']} first, {r['memoryLastKB']} last",
            "", "## Comparison against attended baseline at capacity 120", "", *comparison(r, records),
            "", "## Frame windows by spawn phase label", "",
            "| Phase | Windows | Frames | Avg ms | Max ms | >16.7 | >33.3 | >50 | >100 | Worker max ms | Materialize max ms |",
            "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for key, bucket in sorted(r["frames"].items()):
        values = [key, windows[key], *(bucket[k] for k in ("frames", "avgMs", "maxMs", *COUNTERS, "workerMaxMs", "materializeMaxMs"))]
        rows.append("| " + " | ".join(map(str, values)) + " |")
    rows.extend(["", "## Host phase timeline", ""])
    for row in phases:
        rows.append("- " + " ".join(f"{key}={row.get(key, '')}" for key in ("phase", "sequence", "entry", "arena")))
    rows.extend(["", "## Bot population markers", "", *("- " + line for line in populations)])
    report = "\n".join(rows) + "\n"
    output.write_text(report, encoding="utf-8")
    print(report, f"Summary written to {output}", sep="\n")
    if not args.no_ledger:
        ledger.parent.mkdir(parents=True, exist_ok=True)
        with ledger.open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(r) + "\n")
        (ledger.parent / "LEDGER.md").write_text(ledger_table([*records, r]), encoding="utf-8")
        print(f"Ledger updated: {ledger}")
        if r["dirty"]:
            print("WARNING: dirty working tree; this record is ineligible as a baseline.")
    else:
        print("Ledger append skipped.")


def launch(args, server):
    if not args.command_only and not server.is_file():
        raise FileNotFoundError(server)
    profile = args.profile_dir.resolve() if args.profile_dir else Path(tempfile.mkdtemp(prefix="ms-perf-rotation-"))
    logs = profile / "logs"
    if logs.exists() and any(logs.iterdir()):
        raise ValueError(f"Existing logs in {logs}; use a fresh profile for this run")
    logs.mkdir(parents=True, exist_ok=True)
    fixture = json.loads(FIXTURE.read_text(encoding="utf-8"))
    if fixture["version"] != "8" or "definitions" in fixture.get("teams", {}):
        raise ValueError("Performance fixture requires schema 8 with playlist-owned teams")
    fixture["configId"] = f"aggressive-loitering-perf-rotation-{args.bots}"
    target = profile / "profile/AggressiveLoitering/perf-rotation.json"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(fixture, indent=2) + "\n", encoding="utf-8")
    world = "$MilSlopEveron:Worlds/MS_Everon.ent"
    roots = args.addons_dir.split(",") if args.addons_dir else None
    if os.name == "nt":
        roots = roots or [server.parent / "addons", *addon_roots(), *extra_addon_roots()]
        if not args.command_only:
            for root in roots:
                if not Path(root).is_dir():
                    raise FileNotFoundError(root)
        project_args = ["-gproj", PROJECT, "-server", world, "-addonsDir", ",".join(map(str, roots))]
    else:
        project_args = world_arguments(PROJECT, world, profile, server, roots=roots)
    cmd = [str(server), *map(str, project_args), "-profile", str(profile), "-logsDir", str(logs), "-logLevel", "debug", "-maxFPS",
           str(args.max_fps), "-noBackend", "-noThrow", "-disableCrashReporter", "-msMaxPlayersOverride",
           str(args.bots), "-alRuntimeConfig", "$profile:AggressiveLoitering/perf-rotation.json", "-vdepSpawnPerf"]
    if args.bot_share:
        cmd.extend(["-msBotShareOverride", args.bot_share])
    if args.warmup_seconds is not None:
        cmd.extend(["-msWarmupSecondsOverride", str(args.warmup_seconds)])
    if os.name == "nt":
        # Preserve the existing Windows -ExtraArgs command-line tail, including quoted arguments.
        arguments = subprocess.list2cmdline(cmd[1:]) + (" " + args.extra_args if args.extra_args else "")
        helper = REPO / "milslop/enfusion_addons/MilSlopCore/tools/MS-TestEngine.ps1"
        display = (". '{}'; try {{ (Start-MSTestEngine '{}' '{}' '{}' Hidden).WaitForExit() }} "
                   "finally {{ Remove-MSTestEngines }}").format(
                       *(str(s).replace("'", "''") for s in (helper, server, profile, arguments)))
    else:
        command = cmd + shlex.split(args.extra_args)
        display = shlex.join(command)
    if args.command_only:
        print(f"Fixture written to {target}\n{display}\nSummarize the finished console.log with --summarize-log.")
        return

    complete = 0
    position = 0
    console = None
    wanted = args.rotations * 3
    print(f"Waiting for {wanted} COMPLETE phases. Logs under {logs}.", flush=True)
    started = time.monotonic()
    with private_server_runtime(server, profile) as runtime, (profile / "server-stdout.log").open("wb") as stdout:
        if os.name == "nt":
            command = subprocess.list2cmdline([str(runtime)]) + " " + arguments
        process = subprocess.Popen(command, cwd=runtime.parent, stdout=stdout, stderr=subprocess.STDOUT,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            while time.monotonic() - started < args.timeout_minutes * 60:
                console = console or next(logs.rglob("console.log"), None)
                if console:
                    # Read only new, complete lines so the harness does not compete with the measured server.
                    with console.open("rb") as stream:
                        stream.seek(position)
                        for line in stream:
                            if not line.endswith(b"\n"):
                                break
                            position += len(line)
                            if b"MS_HOST event=configuration_failed" in line:
                                raise RuntimeError(line.decode(errors="replace").strip())
                            if b"MS_HOST event=phase phase=COMPLETE" in line:
                                complete += 1
                if complete >= wanted:
                    try:
                        process.wait(timeout=30)  # allow the last teardown to finish
                    except subprocess.TimeoutExpired:
                        pass
                    break
                if process.poll() is not None:
                    break
                time.sleep(5)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
    if not console:
        raise RuntimeError(f"No console.log under {logs}")
    summarize(console, profile / "perf-rotation-summary.md", args, time.monotonic() - started)
    if complete < wanted:
        print(f"WARNING: partial rotation, observed {complete}/{wanted} COMPLETE phases.", file=sys.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--server-exe", type=Path, default=Path(os.environ.get("REFORGER_SERVER", CLYDE / "server/ArmaReforgerServerDiag")))
    parser.add_argument("--addons-dir", help="comma-separated add-on search roots")
    parser.add_argument("--bots", type=int, default=120, help="connection capacity override")
    parser.add_argument("--bot-share", help="comma-separated matchupId:percent overrides")
    parser.add_argument("--warmup-seconds", type=int, help="global warm-up countdown (0-300)")
    parser.add_argument("--rotations", type=int, default=1)
    parser.add_argument("--max-fps", type=int, default=60)
    parser.add_argument("--timeout-minutes", type=int, default=30)
    parser.add_argument("--profile-dir", type=Path)
    parser.add_argument("--extra-args", default="")
    parser.add_argument("--command-only", action="store_true")
    parser.add_argument("--summarize-log", type=Path)
    parser.add_argument("--attended", action="store_true")
    parser.add_argument("--no-ledger", action="store_true")
    state = Path(os.environ.get("LOCALAPPDATA") or os.environ.get("XDG_STATE_HOME") or Path.home() / ".local/state")
    parser.add_argument("--ledger-dir", type=Path, default=state / "MilSlop/perf-rotation")
    args = parser.parse_args()
    if args.ledger_dir.resolve().is_relative_to(REPO):
        parser.error("ledger directory must be outside the repository")
    if args.warmup_seconds is not None and not 0 <= args.warmup_seconds <= 300:
        parser.error("warm-up must be 0–300 seconds")
    if not 1 <= args.bots <= 128 or min(args.rotations, args.timeout_minutes, args.max_fps) < 1:
        parser.error("capacity must be 1–128, and rotations, timeout and FPS must be positive")
    try:
        if args.summarize_log:
            summarize(args.summarize_log, args.summarize_log.with_name("perf-rotation-summary.md"), args)
        else:
            server = args.server_exe.expanduser().resolve()
            with nullcontext() if args.command_only else server_lock(server):
                launch(args, server)
    except (KeyError, OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
