"""Run Catalina Boat Mixer's standalone authority checks or boat trials."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from cbm_resources import WORKSPACE, config_path, load_config

TOOLS = Path(__file__).resolve().parent
ARCADE_TOOLS = WORKSPACE / "tools"
if not (ARCADE_TOOLS / "headless.py").is_file():
    raise SystemExit("Run this suite through the private repository with Mil Slop initialized.")
sys.path.insert(0, str(ARCADE_TOOLS))
from enfusion_projects import REPO, addon_roots, project_graph, projects, world_addon_guids
from headless import run_world, server_executable

AUTHORED = {"deck-drive", "deck-lock", "deck-world"}
OBSERVER = {"flooding", "flood-override", "overtopping", "engine-flood", "held-wreck"}
CHECKS = sorted(AUTHORED | OBSERVER | {
    "beach", "deck", "helm", "spawnpoint", "heli-load", "spring-scale", "hull-flood", "damage",
    "runway", "compass", "movement", "wheel-frame", "deck-frame", "physics-block", "deck-bench",
    "penetration", "sequence", "route-preview", "rough-sea", "heavy-flooding",
})


def world_project(resource):
    relative = re.sub(r"^\{[0-9a-fA-F]{16}\}", "", resource)
    owners = [p for p in projects() if (p.parent / relative).is_file()]
    if len(owners) != 1:
        raise ValueError(f"Expected one project owning {resource}, found {owners}")
    return owners[0], relative


def check_value(value):
    if isinstance(value, list):
        separator = ";" if value and isinstance(value[0], list) else ","
        return separator.join(map(check_value, value))
    if isinstance(value, bool):
        return str(int(value))
    return str(value)


def check_args(section, prefix="cbmc"):
    for key, value in section.items():
        if key == "note":
            continue
        name = prefix + "".join(part[0].upper() + part[1:] for part in key.split("_"))
        if isinstance(value, dict):
            yield from check_args(value, name)
        else:
            yield f"-{name}={check_value(value)}"


def check(boat, selected, overrides=()):
    config = load_config(boat)
    name = "flooding" if selected == "heavy-flooding" else selected
    allowed = {
        "deck": {"DeckUnderway", "DeckWaves"}, "beach": {"Captain"},
        "flooding": {"FloodingControls"}, "heavy-flooding": {"FloodingWaves"},
        "movement": {"MovementMarkers"}, "wheel-frame": {"WheelFrameHook"},
        "deck-bench": {"DeckBenchModes", "DeckBenchEmpty", "DeckBenchWind"},
        "spring-scale": {"SpringScenario", "SpringSupport", "SpringFleet", "DeckVelocityMatch",
                         "DeckVelocityMatchHook", "DeckVelocityMatchTarget", "DeckHolding"},
    }
    fixture = {}
    for option in overrides:
        field, sep, value = option.partition("=")
        if not sep or not value or field not in allowed.get(selected, set()):
            raise ValueError(f"Unknown {selected} fixture option {option}. Allowed: {sorted(allowed.get(selected, []))}")
        if field in {"DeckUnderway", "DeckWaves", "Captain", "FloodingControls", "FloodingWaves",
                     "DeckBenchEmpty", "SpringFleet", "DeckHolding"} and value != "1":
            raise ValueError(f"{field} is a switch. Use {field}=1 to enable it.")
        fixture[field] = value
    if fixture.get("DeckWaves") == "1" and fixture.get("DeckUnderway") != "1":
        raise ValueError("DeckWaves requires DeckUnderway")
    if fixture.get("DeckBenchEmpty") == "1" and fixture.get("DeckBenchModes") != "deck":
        raise ValueError("DeckBenchEmpty requires DeckBenchModes=deck")
    for key, choices in {"WheelFrameHook": {"entity", "system"}, "SpringSupport": {"rigid", "spring"},
                         "SpringScenario": {"weight", "impact", "inverted", "cargo"},
                         "DeckVelocityMatchHook": {"entity", "world"}, "DeckVelocityMatchTarget": {"ship", "surface"}}.items():
        if key in fixture and fixture[key] not in choices:
            raise ValueError(f"{key} must be one of {sorted(choices)} in a dedicated run")
    if fixture.get("SpringFleet") == "1" and (fixture.get("SpringScenario"), fixture.get("SpringSupport")) != ("cargo", "rigid"):
        raise ValueError("Dedicated SpringFleet needs the cargo scenario and rigid support")
    if "DeckVelocityMatch" in fixture and (fixture.get("SpringFleet") != "1" or not 0 <= float(fixture["DeckVelocityMatch"]) <= 10):
        raise ValueError("DeckVelocityMatch needs SpringFleet and a value between 0 and 10")
    if fixture.get("SpringScenario") == "cargo" and "DeckVelocityMatch" not in fixture:
        raise ValueError("Cargo needs DeckVelocityMatch")
    if ({"DeckVelocityMatchHook", "DeckVelocityMatchTarget", "DeckHolding"} & fixture.keys()) and "DeckVelocityMatch" not in fixture:
        raise ValueError("Velocity hook, target and holding options require DeckVelocityMatch")
    if fixture.get("DeckHolding") == "1" and float(fixture["DeckVelocityMatch"]) <= 0:
        raise ValueError("DeckHolding needs positive DeckVelocityMatch")
    key = "free_world"
    if name == "sequence":
        key = "sequence_world"
    elif name in (OBSERVER - {"flooding"}) | {"hull-flood"} or fixture.get("FloodingControls") == "1":
        key = "flooding_world"
    scenario = name if name in AUTHORED | {"rough-sea"} else None
    if name in {"deck-bench", "heli-load", "spring-scale"}:
        scenario = "deck_hierarchy"
    args = []
    if scenario:
        entry = config.get("deck_scenarios", {}).get(scenario)
        if not entry:
            raise ValueError(f"{boat} has no {scenario} deck scenario")
        resource = entry["world"]
        args += ["-cbmcDeckScenario=" + entry["entity"]]
    else:
        resource = config["trials"][key]

    if name not in AUTHORED | {"rough-sea"}:
        if name == "deck-frame" and "deck_frame" not in config["checks"]:
            raise ValueError(f"{boat} has no deck-frame fixture")
        args += ["-cbmCheck", name, "-cbmcPrefab=" + config["prefab"], *check_args(config["checks"])]
    if selected == "heavy-flooding":
        args += ["-cbmcFloodingHeavy=1"]
    if name == "spring-scale":
        fixture.setdefault("SpringScenario", "weight")
        fixture.setdefault("SpringSupport", "spring")
    if name == "wheel-frame":
        fixture.setdefault("WheelFrameHook", "system")
    if fixture.get("WheelFrameHook") == "system" or name == "heli-load":
        args += ["-worldSystemsConfig", "{ADE1A1DE5EA00039}Configs/Systems/CBMC_HeliLoadSystems.conf"]
    args.extend("-cbmc" + key + "=" + value for key, value in fixture.items())

    project, relative = world_project(resource)
    project_id = re.search(r'\bID\s+"([^"]+)"', project.read_text(encoding="utf-8-sig")).group(1)
    dependencies = ["ADE1A1DE00000006", *world_addon_guids(project, relative)]
    fps = {"deck-lock": 240, "deck-bench": 1000}.get(name, 60)
    args += ["-maxFPS", str(fps)]
    session = Path(tempfile.mkdtemp(prefix=f"cbmc-{boat}-{selected}-"))
    if selected in OBSERVER:
        print(f"{boat} {name} runs the server assertions only", flush=True)

    def verdict(log):
        if name == "rough-sea":
            failure = re.search(r"CBM_DECK_VIEW event=record_\w+_failed|CBM_DECK_MANEUVER event=stage stage=failed", log)
            if failure:
                raise ValueError(failure.group())
            return "CBM_DECK_VIEW event=window_complete" in log
        if "CBMC event=failed" in log:
            raise ValueError("CBMC event=failed")
        for line in log.splitlines():
            if f"CBMC event=done check={name} " not in line:
                continue
            if not re.search(r"\bresult=PASS\b", line):
                raise ValueError(line)
            return True
        return None

    path = run_world(project, f"${project_id}:{relative}", profile=session / "server",
                     timeout=480, decide=verdict, args=args, additional_guids=dependencies,
                     require_exit=name == "physics-block")
    if name == "rough-sea":
        subprocess.run([sys.executable, TOOLS / "Check-CBM_DeckView.py", session,
                        "--require-rough-sea", "--server-only"], check=True)
    summary = [line for line in path.read_text(encoding="utf-8", errors="replace").splitlines() if "CBMC event=" in line]
    if selected in OBSERVER:
        summary.insert(0, "scope: server only (observer assertions not run)")
    (session / "summary.txt").write_text("\n".join(summary) + "\n", encoding="utf-8")
    print(f"{boat} {selected} passed. Logs in {session}")


def digest(path):
    checksum = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            checksum.update(chunk)
    return checksum.hexdigest()


def trial(boat, name, step=None, **options):
    config = load_config(boat)
    resource = config["trials"]["sea_world" if name == "Sea" else "driving_world"]
    project, _ = world_project(resource)
    session = Path(tempfile.mkdtemp(prefix=f"cbm-{boat}-{name}-"))
    run_id = session.name
    args = ["-cbmRunId", run_id, "-maxFPS", "60"]
    for key, value in options.items():
        args += ["-cbm" + key[0].upper() + key[1:], str(value)]
    source = config_path(boat)
    shutil.copyfile(source, session / "boat-config.json")
    catalog, loaded = project_graph(project, addon_roots())
    roots = {catalog[guid].parent for guid in loaded if guid in catalog}
    roots.update([TOOLS, TOOLS.parents[1] / "tools"])
    extensions = {".c", ".et", ".ent", ".layer", ".gproj", ".emat", ".conf", ".ct", ".gamemat",
                  ".physmat", ".xob", ".meta", ".json", ".py", ".ps1"}
    hashes = {p.relative_to(REPO).as_posix(): digest(p) for root in roots for p in root.rglob("*")
              if p.suffix.lower() in extensions and p.is_file()}
    engine = server_executable()
    manifest = dict(runId=run_id, boat=boat, boatConfig=str(source), boatConfigSha256=digest(source),
                    trial=name, world=resource, step=step, maxFps=60, engineExecutable=str(engine),
                    engineSha256=digest(engine), sourceRoot="repository", sourceHashes=hashes, **options)
    manifest["revision"] = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=REPO, text=True).strip()
    if "seas" in manifest:
        manifest["seaStates"] = manifest.pop("seas")
    manifest["sourceChanges"] = subprocess.check_output(
        ["git", "status", "--short", "--", "EnfusionMods/tools", "ArmaAssets", "milslop"],
        cwd=REPO, text=True).splitlines()
    (session / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    def verdict(log):
        if "CBM_TRIALS event=failed" in log:
            raise ValueError("CBM_TRIALS event=failed")
        return "CBM_TRIALS event=complete" in log

    log = run_world(project, resource, profile=session / "server", args=args, logs_dir="cbm",
                    timeout=2400, decide=verdict)
    if name == "Survey":
        shutil.copyfile(session / f"server/profile/CatalinaBoatMixer/{run_id}/seabed.csv", session / "seabed.csv")
    elif "lockSearch" in options:
        limit = re.search(r"event=lock_limit .*", log.read_text(encoding="utf-8", errors="replace"))
        if not limit:
            raise ValueError("Driving trial did not find the lock limit")
        print(limit.group())
    else:
        subprocess.run([sys.executable, TOOLS / "Summarize-CBM_Trials.py", session], check=True)
    print(f"{boat} {name} complete. Report in {session}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--boat", choices=["HMAS_Adelaide", "Montique", "Catalina_79"])
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", choices=CHECKS, help="Observer checks run the authority diagnostic.")
    mode.add_argument("--trial", choices=["Sea", "Driving", "Survey", "Both"])
    mode.add_argument("--step", help="Run the trial and sea states selected by a boat tuning step.")
    parser.add_argument("--fixture", action="append", default=[], metavar="KEY=VALUE",
                        help="An existing server-side cbmc fixture option, e.g. DeckUnderway=1 or DeckBenchModes=static.")
    parser.add_argument("--sea-states", dest="seas", help="Sea trial WMO codes, comma separated, or none.")
    parser.add_argument("--driving-sea", dest="drivingSea", type=int, choices=range(10))
    parser.add_argument("--manoeuvre-seconds", dest="manoeuvreSeconds")
    parser.add_argument("--handling", type=float)
    parser.add_argument("--release-after", dest="releaseAfter", type=float)
    parser.add_argument("--solo", choices=["AHEAD", "ASTERN", "SPIN", "COAST", "CRASH_STOP", "TURN", "ASTERN_TURN"])
    parser.add_argument("--course", help="x,z,heading for the selected solo manoeuvre.")
    parser.add_argument("--lock-search", dest="lockSearch", type=int, choices=range(91), metavar="DEGREES")
    parser.add_argument("--survey-spacing", dest="survey", type=float)
    options = parser.parse_args()
    trial_args = {key: value for key, value in vars(options).items()
                  if key not in {"step", "check", "boat", "trial", "fixture"} and value is not None}
    if options.fixture and not options.check:
        parser.error("--fixture requires --check")
    if trial_args and not options.trial:
        parser.error("Trial settings require --trial")
    if options.course and not options.solo:
        parser.error("--course requires --solo")
    if options.seas and not re.fullmatch(r"none|\d(?:,\d)*", options.seas):
        parser.error("Sea states must be WMO codes or none")
    if options.survey is not None and (options.trial != "Survey" or not 1 <= options.survey <= 1000):
        parser.error("--survey-spacing requires a Survey trial and a spacing between 1 and 1000")
    if options.handling is not None and not 1 <= options.handling <= 3:
        parser.error("--handling must be between 1 and 3")
    if options.releaseAfter is not None and not 1 <= options.releaseAfter <= 3600:
        parser.error("--release-after must be between 1 and 3600")
    if options.step:
        boat = options.boat or "HMAS_Adelaide"
        step = next((s for s in load_config(boat)["tuning"]["steps"] if s["name"] == options.step), None)
        if not step:
            parser.error(f"Unknown {boat} tuning step {options.step}")
        name = step["trial"].capitalize()
        for sea in step.get("sea_states") or [None]:
            settings = {}
            if name == "Sea":
                settings["seas"] = "none" if sea is None else sea
            elif name == "Driving" and sea is not None and step["manoeuvres"]:
                settings.update(drivingSea=sea, handling=1, solo=",".join(step["manoeuvres"]))
                if "AHEAD" in step["manoeuvres"]:
                    settings["aheadAtSpeed"] = 1
                    if step.get("ahead_s"):
                        settings["aheadSeconds"] = step["ahead_s"]
            else:
                parser.error(f"Invalid {boat} tuning step {options.step}")
            if sea is not None:
                settings["calmBlock"] = 0
            trial(boat, name, options.step, **settings)
    elif options.trial:
        for name in (["Sea", "Driving"] if options.trial == "Both" else [options.trial]):
            allowed = {"Sea": {"seas"}, "Survey": {"survey"}, "Driving": {
                "drivingSea", "handling", "releaseAfter", "manoeuvreSeconds", "course", "solo", "lockSearch"}}
            if options.trial != "Both" and trial_args.keys() - allowed[name]:
                parser.error(f"Settings incompatible with {name} trial: {trial_args.keys() - allowed[name]}")
            settings = {key: value for key, value in trial_args.items() if key in allowed[name]}
            if name == "Survey":
                settings.setdefault("survey", 100)
            trial(options.boat or "HMAS_Adelaide", name, **settings)
    elif options.check:
        check(options.boat or ("Montique" if options.check == "sequence" else "HMAS_Adelaide"), options.check, options.fixture)
    else:
        for boat in [options.boat] if options.boat else ["HMAS_Adelaide", "Montique", "Catalina_79"]:
            check(boat, "route-preview")
        if not options.boat:
            check("Montique", "sequence")
            check("HMAS_Adelaide", "physics-block")
            check("HMAS_Adelaide", "rough-sea")


if __name__ == "__main__":
    main()
