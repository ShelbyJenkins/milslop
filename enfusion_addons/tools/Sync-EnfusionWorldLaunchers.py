"""Generate or check the Workbench launchers in Mil Slop and a private checkout around it."""

import argparse
import os
from pathlib import Path, PureWindowsPath
import re
import stat
import sys


MIL_SLOP = Path(__file__).resolve().parents[2]
HANDWRITTEN = {
    "EnfusionMods/CatalinaBoatMixer/Montique/tools/Open-Project-Montique-NetAPI.cmd",
    "EnfusionMods/MilSlopEveron/tools/Open-Build-MS_Everon.cmd",
    "EnfusionMods/MilSlopEveron/TestContent/tools/Open-Build-MS_TestContent.cmd",
}
KINDS = {".gproj": "Project", ".ent": "World"}


def launcher_bytes(command, launcher, target):
    def relative(path):
        return str(PureWindowsPath(os.path.relpath(path, command.parent)))

    return (
        '@echo off\nsetlocal\n\n'
        '"%SystemRoot%\\System32\\WindowsPowerShell\\v1.0\\powershell.exe" '
        '-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass '
        f'-File "%~dp0{relative(launcher)}" -{KINDS[target.suffix.lower()]}Path "%~dp0{relative(target)}" %*\n'
        'set "launcherExitCode=%ERRORLEVEL%"\nexit /b %launcherExitCode%\n'
    ).encode("utf-8")


def walk(root):
    def raise_error(error):
        raise error

    excluded = {".git", ".claude", ".codex", ".codex-build", "docs", "vendor", "node_modules"}
    root_excluded = {"tmp", "artifacts", "milslop", "enfusion_tools", "tools"}
    for current, dirs, names in os.walk(root, onerror=raise_error):
        directory = Path(current)
        skip = excluded | root_excluded if directory == root else excluded
        dirs[:] = [name for name in dirs if name.lower() not in skip
                   and not (directory / name).is_symlink()
                   and not (os.name == "nt" and (directory / name).lstat().st_file_attributes
                            & stat.FILE_ATTRIBUTE_REPARSE_POINT)]
        yield directory, names


def sync(root, launcher, migrated, check):
    if not launcher.is_file():
        raise ValueError(f"Generic Enfusion launcher is missing: {launcher}")
    targets, existing = {}, []
    owners = {}
    windows_paths = set()
    for directory, names in walk(root):
        if "tools" in directory.relative_to(root).parts:
            existing.extend(directory / name for name in names
                            if name.lower().startswith("open-") and name.lower().endswith(".cmd"))
            continue
        projects = [name for name in names if Path(name).suffix.lower() == ".gproj"]
        if len(projects) > 1:
            raise ValueError(f"More than one .gproj in {directory}")
        owner = directory if projects else owners.get(directory.parent)
        owners[directory] = owner
        for name in names:
            target = directory / name
            kind = KINDS.get(target.suffix.lower())
            if kind:
                if owner is None:
                    raise ValueError(f"No owning project found for {target}")
                command = owner / "tools" / f"Open-{kind}-{target.stem}.cmd"
                if str(command).casefold() in windows_paths:
                    raise ValueError(f"Launcher names collide: {command}")
                windows_paths.add(str(command).casefold())
                targets[command] = target

    issues = []
    for command in sorted(existing):
        if command in targets or command.relative_to(root).as_posix() in HANDWRITTEN:
            continue
        match = migrated and re.search(r'"%~dp0((?:\.\.\\)+milslop\\enfusion_addons\\[^"]+)"',
                                       command.read_text(encoding="utf-8-sig"))
        if not match:
            issues.append(f"Unrecognized launcher: {command}")
            continue
        target = command.parent.joinpath(*PureWindowsPath(match[1]).parts).resolve()
        if (not target.is_file() or not target.is_relative_to(migrated)
                or command.stem != f"Open-{KINDS.get(target.suffix.lower())}-{target.stem}"):
            issues.append(f"Invalid launcher target: {command} -> {target}")
            continue
        targets[command] = target

    if issues:
        print("\n".join(issues), file=sys.stderr)
        return 1

    written = unchanged = 0
    for command, target in sorted(targets.items()):
        content = launcher_bytes(command, launcher, target)
        crlf = content.replace(b"\n", b"\r\n")
        if command.is_file() and command.read_bytes() in (content, crlf):
            unchanged += 1
        elif check:
            issues.append(f"Launcher missing or out of sync: {command}")
        else:
            command.parent.mkdir(parents=True, exist_ok=True)
            command.write_bytes(crlf)
            written += 1
    if issues:
        print("\n".join(issues), file=sys.stderr)
        return 1
    count = sum(target.suffix.lower() == ".gproj" for target in targets.values())
    print(f"ENFUSION_LAUNCHERS repo={root.name} sync={not check} projects={count} "
          f"worlds={len(targets) - count} written={written} unchanged={unchanged}")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report differences without writing launchers")
    parser.add_argument("--workspace", type=Path, help="also process this enclosing checkout")
    args = parser.parse_args()
    addons = MIL_SLOP / "enfusion_addons"
    try:
        status = sync(MIL_SLOP, addons / "tools/Open-EnfusionWorld.ps1", None, args.check)
        if args.workspace is not None:
            arcade = args.workspace.resolve()
            status |= sync(arcade, arcade / "EnfusionMods/tools/Open-EnfusionWorld.ps1", addons, args.check)
        sys.exit(status)
    except (ValueError, OSError) as error:
        sys.exit(str(error))
