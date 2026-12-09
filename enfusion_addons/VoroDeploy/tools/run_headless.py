"""Run VoroDeploy's three authority validation worlds or the infantry benchmark."""

import argparse
from pathlib import Path
import re
import sys
import tempfile

ADDON = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ADDON.parents[2] / "tools"))
from headless import run_world


GEOMETRY = (
    "VDEP_TEST event=geometry_complete", "VDEP_TEAM_SPAWN_AREA_TEST event=complete",
    "VDEP_PLAYER_SPAWN_TEST event=complete", "VDEP_PLAYER_SPAWN_TEST event=loaded_world_complete",
    "VDEP_STRUCTURED_WORLD_TEST event=complete", "VDEP_HARDENING_TEST event=complete",
)
SUITES = {
    "GeometryValidation": GEOMETRY,
    "InfantryBatchValidation": ("VDEP_INFANTRY_BATCH_TEST event=complete",),
    "ZoneBalanceValidation": ("VDEP_ZONE_BALANCE_TEST event=complete",),
    "InfantryBatchBenchmark": ("VDEP_BATCH_BENCH event=complete schema=1",),
}


def check(text, events):
    for event in events:
        match = re.search(re.escape(event) + r" ([^\r\n]+)", text)
        if not match:
            return False
        line = match[0]
        if events == GEOMETRY:
            passed = re.search(r" passed=[1-9]\d* failed=0\b", line)
        else:
            passed = re.search(r" result=(?:pass|complete)\b", line)
        if not passed:
            raise ValueError(line)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("suite", nargs="?", choices=SUITES)
    parser.add_argument("engine_args", nargs=argparse.REMAINDER,
                        help="Existing engine benchmark switches, e.g. -vdepBatchBenchSamples 2")
    options = parser.parse_args()
    failed = []
    for suite in [options.suite] if options.suite else [s for s in SUITES if s.endswith("Validation")]:
        name = f"VDEP_{suite}"
        bench = suite == "InfantryBatchBenchmark"
        profile = Path(tempfile.mkdtemp(prefix=name + "-"))
        args = ["-maxFPS", "60"]
        if bench:
            args += ["-logLevel", "debug"]
        try:
            log = run_world(ADDON / "TestContent/VoroDeployTestContent.gproj",
                            f"$VoroDeployTestContent:Worlds/Testing/{name}/{name}.ent",
                            profile=profile, timeout=3600 if bench else 300,
                            args=[*args, *options.engine_args],
                            decide=lambda text: check(text, SUITES[suite]))
            print(f"{name} passed. Log: {log}")
        except (OSError, RuntimeError, ValueError) as exc:
            failed.append(f"{name} failed: {exc} (logs under {profile})")
    if failed:
        sys.exit("\n".join(failed))


if __name__ == "__main__":
    main()
