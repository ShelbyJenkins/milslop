"""Run the world-free Mil Slop fixtures in an empty dedicated-server world."""
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from headless import run_world


def verdict(text):
    exception = text.find("Virtual Machine Exception")
    if exception >= 0:
        raise ValueError(text[exception:exception + 1000])
    match = re.search(r"MS_TEST event=core_complete passed=(\d+) failed=(\d+)", text)
    if match:
        for line in text.splitlines():
            if "MS_TEST case=" in line or "MS_TEST event=core_complete" in line:
                print(line)
        if int(match[1]) == 0 or int(match[2]) > 0:
            raise ValueError(match[0])
        return True


def main():
    project = Path(__file__).resolve().parents[1] / "addon/MilSlopCore.gproj"
    profile = Path(tempfile.mkdtemp(prefix="ms-core-tests-"))
    world = profile / "CoreTests.ent"
    world.write_text("", encoding="utf-8")
    layers = profile / "CoreTests_Layers"
    layers.mkdir()
    (layers / "default.layer").write_text(
        "GenericWorldEntity world {\n}\nBaseGameMode {\n components {\n  MS_CoreTestRunnerComponent {\n  }\n }\n}\n",
        encoding="utf-8")
    print(f"Core regressions: {profile}", flush=True)
    run_world(project, str(world), profile=profile, timeout=90, decide=verdict)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as exc:
        sys.exit(str(exc))
