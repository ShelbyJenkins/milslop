"""Run the single-line swing fixture on a dedicated server."""

from pathlib import Path
import re
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[4] / "tools"))
from headless import run_world


def stage_fixture(source, target):
    target = Path(target)
    if target.suffix != ".fixture":
        raise ValueError(f"Missing .fixture extension: {source}")
    return shutil.copy2(source, target.with_suffix(""))


def main():
    source = HERE.parents[1] / "addon"
    session = Path(tempfile.mkdtemp(prefix="BB-Swing-"))
    staged = session / "BaiaeBridge"
    profile = session / "server"
    staged.mkdir()
    project = staged / "BaiaeBridge.gproj"
    # The test augments the shipping project's scripts and prefabs for this run.
    for entry in source.iterdir():
        target = staged / entry.name
        if target == project:
            content = entry.read_text(encoding="utf-8-sig")
            project.write_text(content.replace("Dependencies {", 'Dependencies {\n  "B2FC35E0102E446D"'), encoding="utf-8")
        elif entry.name in {"Scripts", "Prefabs"}:
            shutil.copytree(entry, target)
        elif entry.name in {"resourceDatabase.rdb", "tools", "tools.meta"}:
            continue
        else:
            target.symlink_to(entry, target_is_directory=entry.is_dir())
    shutil.copytree(HERE / "Fixtures/Swing/Prefabs/Testing/BBRegression",
                    staged / "Prefabs/Testing/BBRegression", copy_function=stage_fixture)
    shutil.copytree(HERE / "Swing", staged / "Scripts/Game/__MooringRegression",
                    copy_function=stage_fixture)

    def verdict(log):
        failed = re.search(r"BB_SWING[^\r\n]*(?:\bFAIL\b|event=aborted|event=failed|failures=[1-9]|failed=[1-9])[^\r\n]*", log)
        if failed:
            raise ValueError(failed.group())
        return "BB_SWING result=PASS" in log

    run_world(project, "$BaiaeBridge:Worlds/Testing/BB_MooringDemo/BB_MooringDemo.ent", profile=profile,
              timeout=420, args=["-maxFPS", "60"], decide=verdict)
    print(f"BB Swing passed. Logs in {profile}")


if __name__ == "__main__":
    main()
