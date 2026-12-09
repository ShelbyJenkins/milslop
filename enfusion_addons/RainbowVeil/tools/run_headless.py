"""Run Rainbow Veil's dedicated-server validation worlds."""

import argparse
import json
from pathlib import Path
import re
import sys
import tempfile

PROJECT = Path(__file__).resolve().parents[1] / "TestContent/RainbowVeilTestContent.gproj"


WORLDS = {w["Name"]: w for w in json.loads(Path(__file__).with_name("validation_worlds.json").read_text(encoding="utf-8"))
          if w["OnServer"] or w.get("AlsoOnServer")}
PHYSICS = "RV_StraightWallPhysicsExperiment"
TERRAIN = "RV_StraightWallTerrainValidation"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("world", nargs="*", metavar="WORLD",
                        help=", ".join(WORLDS) + ". The curtain smoke integration requires explicit selection.")
    parser.add_argument("--wreck-lifecycle", action="store_true", help=f"Run {PHYSICS} through wreck deletion")
    parser.add_argument("--quick", action="store_true", help=f"Use the short warm-up and sample windows in {TERRAIN}")
    options = parser.parse_args()
    variants = {}
    if options.wreck_lifecycle:
        variants[PHYSICS] = "-rvPhysicsWreckLifecycle"
    if options.quick:
        variants[TERRAIN] = "-rvTravelQuick"
    selected = options.world or variants or [name for name, world in WORLDS.items() if "ConnectedClient" not in world]
    for name in selected:
        if name not in WORLDS:
            parser.error(f"Unknown dedicated-server world {name}")
    for name in variants:
        if name not in selected:
            parser.error(f"{variants[name]} requires {name}")
    sys.path.insert(0, str(PROJECT.parents[4] / "tools"))
    from headless import run_world

    failures = []
    for name in selected:
        world = WORLDS[name]
        markers = world["VerdictLines"]
        if name == PHYSICS and options.wreck_lifecycle:
            markers = ["RV_WALL_PHYSICS event=complete lifecycle=1"]

        def verdict(log):
            marker = re.search(world["FailureLines"], log)
            if marker:
                raise ValueError(marker.group())
            return all(re.search(pattern, log) for pattern in markers)

        profile = Path(tempfile.mkdtemp(prefix=name + "-"))
        args = ["-maxFPS", "120", "-logLevel", "debug"]
        if name in variants:
            args.append(variants[name])
        try:
            run_world(PROJECT, f"$RainbowVeilTestContent:Worlds/Testing/{name}/{name}.ent",
                      profile=profile, timeout=world["DeadlineSeconds"], decide=verdict, args=args)
        except (OSError, RuntimeError, ValueError) as error:
            failures.append(f"{name} failed: {error} (profile {profile})")
            continue
        scope = "headless_suppression" if "ConnectedClient" in world else "dedicated"
        print(f"RV_VALIDATION world={name} scope={scope} result=pass profile={profile}")
    if failures:
        sys.exit("\n".join(failures))


if __name__ == "__main__":
    main()
