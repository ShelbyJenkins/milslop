"""Run a single authored race with the navigation probe on Clyde's dedicated server."""

import argparse
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
import time

from racenav import parse, walk

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS.parents[4] / "tools"))
from enfusion_projects import REPO, owning_project
from headless import run_world


def prepare_world(source, run, matchup, bots, marker):
    scenario = run / "world"
    scenario.mkdir()
    world = scenario / source.name
    shutil.copy2(source, world)
    layers = source.with_name(source.stem + "_Layers")
    layers = shutil.copytree(layers, scenario / layers.name)
    selected = 0
    for layer in layers.rglob("*.layer"):
        text = layer.read_text(encoding="utf-8")
        edited = re.sub(r"\bm_eActivation\s+(?:ENABLED|1)\b", "m_eActivation DISABLED", text)
        edited = re.sub(r"(?m)^[ \t]*m_bTestStart\s+1[ \t]*\n", "", edited)
        key = f'm_sMatchupId "{matchup}"'
        if key in edited:
            lines = edited.splitlines()
            indices = [i for i, line in enumerate(lines) if line.strip() == key]
            if len(indices) != 1:
                raise ValueError(f"Expected exactly one {key} in {layer}")
            start = indices[0]
            indent = lines[start][:-len(lines[start].lstrip())]
            blocks = list(walk(parse(lines)))
            owner = max((b for b in blocks if b.line < start < b.end), key=lambda b: b.line)
            end = owner.end
            body = "\n".join(lines[start:end])
            if marker:
                pattern = rf"_AI0*{int(marker)}$" if marker.isdecimal() else rf"^{re.escape(marker)}$"
                matches = [b for b in blocks if start < b.line < end and b.cls == "MS_RaceNavigationEntity"
                           and re.search(pattern, b.name)]
                if len(matches) != 1:
                    raise ValueError(f"Expected one navigation marker {marker} in {matchup}, found {len(matches)}")
                part = body.splitlines()
                pos = matches[0].line - start
                pad = part[pos][:-len(part[pos].lstrip())]
                part.insert(pos + 1, pad + " m_bTestStart 1")
                body = "\n".join(part)
            body = re.sub(r"(?m)^[ \t]*m_i(?:ReplacementBotCount|BotBackfillLimit)[ \t]+[^\n]*\n", "", body)
            body, teams = re.subn(r"(?m)^([ \t]*)m_rTeamPrefab[ \t]+.*$",
                                  rf"\g<0>\n\g<1>m_iReplacementBotCount {bots}\n\g<1>m_iBotBackfillLimit {bots}", body)
            if not teams:
                raise ValueError(f"{matchup} has no authored team")
            body, count = re.subn(rf"(?m)^{indent}m_eActivation\s+\S+", indent + "m_eActivation ENABLED", body)
            if not count:
                body = body.replace(key, key + "\n" + indent + "m_eActivation ENABLED", 1)
            lines[start:end] = body.splitlines()
            edited = "\n".join(lines) + "\n"
            selected += 1
        if edited != text:
            layer.write_text(edited, encoding="utf-8")
    if selected != 1:
        raise ValueError(f"Expected one layer containing {matchup}, found {selected}")
    return world


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("matchup", nargs="?", default="thirty-two-miles-an-hour-survival")
    parser.add_argument("--world", type=Path, default=REPO / "milslop/enfusion_addons/MilSlopEveron/Worlds/MS_Everon.ent")
    parser.add_argument("--test-start", help="marker name or AI marker number")
    parser.add_argument("--bots", type=int, default=1)
    parser.add_argument("--grid", action="store_true")
    parser.add_argument("--cap-seconds", type=int, default=1100)
    args = parser.parse_args()
    if min(args.bots, args.cap_seconds) < 1:
        parser.error("bot count and time limit must be positive")
    run = Path(tempfile.mkdtemp(prefix="race-nav-"))
    started = time.monotonic()
    profile = run / "server"
    result = "error"
    try:
        source = args.world.resolve(strict=True)
        world = prepare_world(source, run, args.matchup, args.bots, args.test_start)
        owner = owning_project(source.parent)
        guid = re.search(r'\bGUID "([0-9A-F]{16})"', owner.read_text(encoding="utf-8-sig"))[1]
        project = run / "addons/RaceNavProbe/RaceNavProbe.gproj"
        scripts = project.parent / "Scripts/Game"
        scripts.mkdir(parents=True)
        shutil.copy2(TOOLS / "RaceNavProbe.c", scripts)
        project.write_text('GameProject {\n ID "RaceNavProbe"\n GUID "52ACE7A00B5E4A01"\n TITLE "Race nav probe"\n'
                           f' Dependencies {{ "{guid}" }}\n Configurations {{\n  GameProjectConfig PC {{}}\n'
                           '  GameProjectConfig HEADLESS {}\n }\n}\n', encoding="utf-8")
        manifest = owner.parent.parent / f"tools/world-addons/{owner.stem}.json"
        additional = json.loads(manifest.read_text(encoding="utf-8")).get(source.stem, []) if manifest.is_file() else []
        if args.grid:
            (profile / "profile").mkdir(parents=True)
            (profile / "profile/racenav-grid.txt").write_text("grid\n", encoding="utf-8")

        def verdict(text):
            if re.search(r"Can.t compile|VM Exception|configuration_failed", text):
                raise ValueError(f"Race startup failed; see {profile}")
            if "RACENAV event=done" in text:
                return True
            if time.monotonic() - started > 300 and "MS_RACE event=started" not in text:
                raise ValueError(f"Race did not start; see {profile}")

        run_world(project, world, profile=profile, timeout=args.cap_seconds, decide=verdict, additional_guids=additional,
                  args=["-noPause", "-maxFPS", "60", "-logLevel", "debug"], logs_dir="racenav")
        result = "done"
    finally:
        console = profile / "logs/racenav/console.log"
        if console.is_file():
            shutil.copy2(console, run / "console.log")
        line = f"result={result} seconds={int(time.monotonic() - started)} run={run}"
        (run / "result.txt").write_text(line + "\n", encoding="utf-8")
        print(line)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as error:
        sys.exit(str(error))
