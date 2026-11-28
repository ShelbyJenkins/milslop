"""Check shipping Mil Slop data and dedicated-server startup, with optional Windows Workbench validation."""
import argparse
from collections import deque
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "tools"))
from enfusion_projects import REPO, addon_roots, projects, project_files, project_graph


VALIDATION = REPO / "milslop/enfusion_addons/MilSlopEveron/TestContent/MilSlopTestContent.gproj"
CONTROL = "MS_RaceVehicles"
BROKEN = "MS_StartupValidation"
BLOCKED = "MS_RaceVehiclesBlocked"
GUID = r"[0-9A-Fa-f]{16}"
REFERENCE = re.compile(r"\{(" + GUID + r")\}")
TEST_PROJECT = re.compile(r"Test|Trials", re.I)
TEST_SCRIPT = re.compile(r"(?:^|/)(Tests|Testing)/|(TestSuite|TestComponent|ValidationComponent|TrialComponent|ExperimentComponent|BenchmarkComponent)\.c$", re.I)


REJECTIONS = {
    BROKEN: [
        "arena StartupValidationArena has authored props without enabled Arena Content",
        "arena InactiveArenaWithDisabledContent has authored props without enabled Arena Content",
        "entry sv-al-leap-day: fixed date 2-29 does not exist in the world's year",
        "arena startup-validation: content prefab needs an RplComponent to be a replicated root",
        "entry sv-al-unknown-team: teams: playlist_team_missing_or_duplicate:MILSLOP",
        "entry sv-al-replacement-overflow: team US authors more replacement or backfill bots than its 15 seats",
        "entry sv-al-boarding: boarding marker SvBoardingMarker needs an arena content vehicle",
        "AL sv-al-boarding: boarding marker SvBoardingMarker is outside the arena boundary",
        "Survivor sv-survivor-contenders: last contenders must be fewer than the team count",
        "race sv-race-pool-ok checkpoint 2: no safe late-join position for the slot from control-cp1",
        "race sv-race: aircraft route not found: sv-missing-route",
        "race sv-race: pad sv-race-pad-1 vehicle 2 .*MS_ArenaPrefab.et.*not_a_vehicle_prefab",
        "race sv-race pad sv-race-pad-1 vehicle .*MS_S105SiroccoRace.et: needs a concrete aircraft adapter with a flight profile",
        "race sv-race: race pad must be beneath a checkpoint or a starting group: sv-race-pad-1",
        "race sv-race: race requires enabled vehicle pads or spawn areas at Start Checkpoint 0",
        "race sv-race-vehicles: pad sv-pool-cp1 vehicle 2 .*MS_KozanGT3000DriftRace.et.*vehicle_not_water_compatible",
        "race sv-race-vehicles: pad sv-pool-cp1 vehicle 3 .*M151A2_MERDC.et.*vehicle_not_water_compatible",
        "race sv-race-vehicles: pad sv-pool-stock: autonomous Respawning Vehicle stock cannot take a vehicle override",
        "race sv-race-vehicles: Start Checkpoint needs a vehicle source that admits respawns after the countdown",
        "race sv-race-vehicles checkpoint 0 pad sv-pool-start vehicle .*MS_DuckmobileRace.et: vehicle bounds .* exceed slot",
        "race sv-race-vehicles checkpoint 0 pad sv-pool-start vehicle .*MS_DuckmobileRace.et: water navigation needs a helm",
        "race sv-race-vehicles checkpoint 0 pad sv-pool-start vehicle .*MS_KozanGT3000DriftRace.et: water navigation needs a helm",
        "race sv-race-vehicles checkpoint 0 pad sv-pool-start vehicle .*M151A2_MERDC.et: AI navigation order needs MP_VehicleNavigationComponent",
    ],
    BLOCKED: [
        r"race sv-race-pool-ok checkpoint 0 pad control-start: ROUND_START \(AI=0\): fixed pad slot is obstructed or lacks water depth",
        r"race sv-race-pool-ok checkpoint 1 pad control-cp1: STANDARD \(AI=0\): could not confirm a slot in 256 placement checks",
    ],
}


def shipping_worlds():
    for project in projects(REPO / "milslop/enfusion_addons"):
        if not project.stem.startswith("MilSlop") or TEST_PROJECT.search(project.stem):
            continue
        for header in sorted((project.parent / "Missions").glob("*.conf")):
            match = re.search(r'World "\{' + GUID + r'\}([^"]+)"', header.read_text(encoding="utf-8-sig"))
            if match and not match[1].startswith("Worlds/Testing/"):
                yield project, match[1]


def test_switches(world, closure):
    resources = {}
    classes = set()
    script_references = set()
    for project in closure:
        for file in project_files(project.parent):
            if file.suffix == ".meta":
                match = re.search(r'Name "\{(' + GUID + r')\}', file.read_text(encoding="utf-8-sig"))
                if match:
                    resources[match[1].upper()] = file.with_suffix("")
            elif file.suffix == ".c":
                source = file.read_text(encoding="utf-8-sig", errors="replace")
                if TEST_SCRIPT.search(file.relative_to(project.parent).as_posix()):
                    classes.update(re.findall(r"^\s*class\s+(\w+)", source, re.M))
                elif "WorkbenchGame" not in file.parts:
                    script_references.update(REFERENCE.findall(source))

    class_pattern = re.compile(r"^\s*(?:\w+\s+)?(" + "|".join(sorted(classes)) + r")(?:\s|$)") if classes else None
    pending = deque([world])
    pending.extend(resources[guid.upper()] for guid in script_references if guid.upper() in resources)
    visited = set()
    while pending:
        file = pending.popleft()
        if file in visited or file.suffix not in {".et", ".ent", ".layer", ".conf"}:
            continue
        visited.add(file)
        if file.suffix == ".ent":
            pending.extend(file.with_name(file.stem + "_Layers").rglob("*.layer"))
        location = file.relative_to(REPO)
        depth, evacuation = 0, None
        for number, line in enumerate(file.read_text(encoding="utf-8-sig").splitlines(), 1):
            # An object's ID may have the same value as an unrelated resource GUID.
            refs = re.sub(r'^\s*(?:\w+\s+)+"\{' + GUID + r'\}"(?=\s*\{)', "", line)
            pending.extend(resources[guid.upper()] for guid in REFERENCE.findall(refs) if guid.upper() in resources)
            if class_pattern and (match := class_pattern.match(line)):
                yield f"{location}:{number} places test class {match[1]}"
            if evacuation is None and re.search(r"\bMS_SurvivorEvacuationSettings\b", line):
                evacuation = depth
            elif evacuation is not None and re.fullmatch(r"\s*m_bEnabled\s+1\s*", line):
                yield f"{location}:{number} enables the Survivor test evacuation"
            bare = re.sub(r'"[^"]*"', "", line)
            depth += bare.count("{") - bare.count("}")
            if evacuation is not None and depth <= evacuation:
                evacuation = None


def check_rejections(text, expected):
    reported = re.findall(r"MS_STARTUP_VALIDATION error=([^\r\n]*)", text)
    missing = [p for p in expected if sum(bool(re.search(p, row, re.I)) for row in reported) != 1]
    unexpected = [row for row in reported if not any(re.search(p, row, re.I) for p in expected)]
    if missing or unexpected:
        raise ValueError(f"missing={missing} unexpected={unexpected}")


def server_verdict(text, expected):
    accepted = "MS_HOST event=configuration_accepted" in text
    failed = re.search(r"MS_HOST event=configuration_failed[^\r\n]*", text)
    if expected is None:
        if failed:
            raise ValueError(failed[0])
        return accepted
    if accepted:
        raise ValueError("broken_world_accepted")
    if failed:
        check_rejections(text, expected)
        return True


def workbench(executable, args, logs, decide):
    logs.mkdir(parents=True)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    with subprocess.Popen([executable, *args, "-noThrow"], cwd=executable.parent,
                          startupinfo=startup, creationflags=subprocess.CREATE_NO_WINDOW) as proc:
        deadline = time.monotonic() + 300
        try:
            while True:
                exited = proc.poll() is not None
                log = next(logs.rglob("console.log"), None)
                try:
                    text = log.read_text(encoding="utf-8-sig", errors="replace") if log else ""
                except (FileNotFoundError, PermissionError):
                    text = ""
                if decide(text):
                    return f"log={log}"
                if exited:
                    raise ValueError(f"Workbench exited with {proc.returncode}, logs={logs}")
                if time.monotonic() >= deadline:
                    raise ValueError(f"Workbench timed out, logs={logs}")
                time.sleep(1)
        finally:
            if proc.poll() is None:
                proc.kill()


def check_scripts(text, project):
    if re.search(r"Can't compile|Script validation failed", text, re.I):
        raise ValueError("compile_error")
    if "Script validation successful" in text:
        if project.as_posix().casefold() not in text.casefold():
            raise ValueError("project_not_mounted")
        return True


def plugin_verdict(text, alias, expected):
    match = re.search(r"MS_STARTUP_VALIDATION status=(passed|failed) .*world=" + re.escape(alias), text)
    if match:
        if (match[1] == "passed") != (expected is None):
            raise ValueError("unexpected_plugin_verdict")
        if expected:
            check_rejections(text, [p for p in expected if not p.startswith("AL sv-al-boarding:")])
        return True


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--static-only", action="store_true", help="scan shipping projects without the engine")
    cli.add_argument("--server", type=Path)
    cli.add_argument("--workbench", type=Path, help="also run Windows Script Editor and World Editor checks")
    cli.add_argument("--workbench-addons")
    cli.add_argument("--workbench-logs", type=Path)
    args = cli.parse_args()
    if args.workbench and sys.platform != "win32":
        cli.error("Workbench runs on Windows")
    if args.workbench and not (args.workbench_logs and args.workbench_addons):
        cli.error("--workbench requires --workbench-addons and --workbench-logs")
    worlds = list(shipping_worlds())
    if not worlds:
        raise ValueError("No shipping mission headers found")
    roots = addon_roots()
    failures = 0

    def record(name, target, action):
        nonlocal failures
        try:
            detail = action() or ""
            print(f"MILSLOP_RELEASE check={name} result=pass {target} {detail}", flush=True)
        except (OSError, RuntimeError, ValueError) as exc:
            failures += 1
            print(f"MILSLOP_RELEASE check={name} result=fail {target} reason={exc}", flush=True)

    def no_hits(hits):
        details = "; ".join(hits)
        if details:
            raise ValueError(details)

    for project, world in worlds:
        known, loaded = project_graph(project, roots)
        closure = [known[guid] for guid in loaded if guid in known]
        record("no_test_dependencies", f"project={project.name}",
               lambda: no_hits(p.name for p in closure if TEST_PROJECT.search(p.stem)))
        record("no_test_switches", f"world=${project.stem}:{world}",
               lambda: no_hits(test_switches(project.parent / world, closure)))
    if args.static_only:
        return bool(failures)

    from headless import run_world
    session = Path(tempfile.mkdtemp(prefix="milslop-release-"))
    print(f"Mil Slop release logs: {session}", flush=True)
    if args.workbench:
        for project in dict.fromkeys([p for p, _ in worlds] + [VALIDATION]):
            log = args.workbench_logs / f"{session.name}-{project.stem}"
            command = ["-gproj", project, "-addonsDir", args.workbench_addons, "-wbModule=ScriptEditor",
                       "-run", "-validate", "-logsDir", log.name]
            record("script_validation", f"project={project.name}",
                   lambda: workbench(args.workbench, command, log, lambda text: check_scripts(text, project)))

    fixtures = [(VALIDATION, f"Worlds/Testing/{name}/{name}.ent") for name in [CONTROL, BROKEN, BLOCKED]]
    for project, world in worlds + fixtures:
        name = Path(world).stem
        expected = REJECTIONS.get(name) if project == VALIDATION else None
        alias = f"${project.stem}:{world}"
        profile = session / project.stem / Path(world).with_suffix("")
        profile.mkdir(parents=True)
        record("broken_world_rejected" if expected else "world_starts", f"world={alias}",
               lambda: run_world(project, alias, profile=profile, timeout=300, server=args.server,
                                 decide=lambda text: server_verdict(text, expected),
                                 args=["-maxFPS", "60"], require_exit=bool(expected), check_exit_code=not expected))
    if args.workbench:
        for project, world in fixtures:
            name = Path(world).stem
            alias = f"${project.stem}:{world}"
            log = session / f"Plugin-{name}"
            command = ["-gproj", project, "-addonsDir", args.workbench_addons, "-wbModule=WorldEditor",
                       "-run", "-load", project.parent / world, "-plugin=MS_StartupValidationPlugin", "-logsDir", log]
            record("startup_plugin", f"world={alias}",
                   lambda: workbench(args.workbench, command, log, lambda text: plugin_verdict(text, alias, REJECTIONS.get(name))))
    return bool(failures)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as exc:
        sys.exit(str(exc))
