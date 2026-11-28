"""Run the Everon world-free, arena geometry, water navigation and OPZO startup fixtures on a dedicated server."""
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[5] / "tools"))
from headless import run_world


PROJECT = Path(__file__).resolve().parents[1] / "MilSlopTestContent.gproj"


def startup_verdict(text, case):
    failed = re.search(r"OnePointZeroOne StartupValidation: FAIL[^\r\n]*|OnePointZeroOne Identity: READY[^\r\n]*|(?i:virtual machine exception|VM exception)", text)
    if failed:
        raise ValueError(failed[0])
    # The native observer checks the exact authored reason, service state and connection count.
    passed = re.search(fr"OnePointZeroOne StartupValidation: PASS case='{case}' reason='([^\r\n]*)' componentCount=\d+ serviceReady=0 acceptedConnections=0 shutdownExpected=1", text)
    if passed:
        reason = f"reason='{passed[1]}'"
        return all(f"OnePointZeroOne Identity: {event} {reason}" in text
                   for event in ("FATAL startup preflight failed", "aborting authoritative scenario"))


def verdict(text, event, success):
    for line in text.splitlines():
        if event not in line:
            continue
        if re.search(r"event=failed\b|result=FAIL\b|failed=[1-9]\d*\b|passed=0 failed=0\b", line):
            raise ValueError(line)
        if re.search(success, line):
            return True


def main():
    session = Path(tempfile.mkdtemp(prefix="ms-test-content-"))
    assembly = session / "EveronAssembly.ent"
    assembly.write_text("", encoding="utf-8")
    layers = session / "EveronAssembly_Layers"
    layers.mkdir()
    (layers / "default.layer").write_text(
        "GenericWorldEntity world {\n}\nBaseGameMode {\n components {\n  MS_EveronAssemblyTestRunnerComponent {\n  }\n }\n}\n",
        encoding="utf-8")
    run_world(PROJECT, str(assembly), profile=session / assembly.stem, timeout=90,
              decide=lambda text: verdict(text, "MS_TEST event=everon_assembly_compiler_complete",
                                          r"passed=[1-9]\d* failed=0\b"))

    for name, event, success in [
        ("AL_ArenaGeometryValidation", "AL_ARENA_GEOMETRY event=", r"event=complete result=pass\b"),
        ("MS_WaterNavigationSequence", "MS_WATER_NAV_TEST event=done", r"result=PASS passed=[1-9]\d* failed=0\b"),
    ]:
        world = f"${PROJECT.stem}:Worlds/Testing/{name}/{name}.ent"
        run_world(PROJECT, world, profile=session / name, timeout=180,
                  decide=lambda text: verdict(text, event, success), args=["-maxFPS", "60"])

    directory = PROJECT.parent / "Worlds/Testing/OPZO_StartupFailures"
    worlds = sorted(directory.glob("*.ent"))
    if not worlds:
        raise ValueError(f"No startup failure fixtures in {directory}")
    for file in worlds:
        case = re.sub(r"(?<!^)(?=[A-Z])", "-", file.stem).lower()
        world = f"${PROJECT.stem}:{file.relative_to(PROJECT.parent).as_posix()}"
        run_world(PROJECT, world, profile=session / file.stem, timeout=90,
                  decide=lambda text: startup_verdict(text, case), args=["-logLevel", "debug"],
                  require_exit=True, check_exit_code=False)
    print(f"Everon assembly, arena geometry, water navigation and {len(worlds)} startup fixtures passed. Logs: {session}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as exc:
        sys.exit(str(exc))
