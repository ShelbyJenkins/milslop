"""Discover Enfusion projects, distribution boundaries and add-on dependencies."""

import json
import os
from pathlib import Path
import re
import stat


def workspace_root():
    """Match Get-EnfusionWorkspaceRoot: an enclosing private checkout adds its own projects."""
    milslop = Path(__file__).resolve().parents[2]
    if milslop.name.lower() == "milslop" and (milslop.parent / "EnfusionMods/tools/ArmaArcade-Projects.ps1").is_file():
        return milslop.parent
    return milslop


WORKSPACE = workspace_root()
BASE_GAME = "58D0FB3206B6F859"
AUTHORING_DIRS = {".git", ".claude", ".codex", ".codex-build", "docs", "tools"}


def walk(root, excluded, root_excluded=()):
    """Yield directories and files, pruning excluded and linked directories."""
    def raise_error(error):
        raise error

    for current, dirs, names in os.walk(root, onerror=raise_error):
        directory = Path(current)
        skip = excluded.union(root_excluded) if directory == root else excluded
        dirs[:] = [name for name in dirs if name.lower() not in skip
                   and not (directory / name).is_symlink()
                   and not (os.name == "nt" and (directory / name).lstat().st_file_attributes
                            & stat.FILE_ATTRIBUTE_REPARSE_POINT)]
        yield directory, dirs, names


def projects(root=WORKSPACE):
    return sorted(directory / name
                  for directory, _, names in walk(root, AUTHORING_DIRS | {"enfusion_tools", "vendor"},
                                                  {"tmp", "artifacts"})
                  for name in names if name.lower().endswith(".gproj"))


def addon_roots(root=WORKSPACE):
    return sorted({project.parent.parent for project in projects(root)})


def project_files(directory):
    for current, dirs, names in walk(directory, AUTHORING_DIRS):
        if current != directory and any(name.lower().endswith(".gproj") for name in names):
            dirs.clear()
            continue
        for name in names:
            yield current / name


def owning_project(directory, root=WORKSPACE):
    while directory.is_relative_to(root):
        matches = [path for path in directory.iterdir() if path.suffix.lower() == ".gproj" and path.is_file()]
        if len(matches) == 1:
            return matches[0]
        if matches:
            raise ValueError(f"More than one .gproj in {directory}")
        if directory == root:
            break
        directory = directory.parent
    raise ValueError(f"No owning project found for {directory}")


def world_addon_guids(project, world):
    """Read world add-ons from the nearest project-group manifest in the workspace."""
    relative = f"tools/world-addons/{project.stem}.json"
    for directory in project.parent.parents:
        if not directory.is_relative_to(WORKSPACE):
            break
        manifest = directory / relative
        if manifest.is_file():
            worlds = json.loads(manifest.read_text(encoding="utf-8-sig"))
            return [guid for guid in worlds.get(Path(world).stem, []) if guid.strip()]
    return []


def project_graph(project, search_roots, additional_guids=()):
    """Return available projects by GUID and the ordered dependency closure for -addons."""
    def guid(path):
        match = re.search(r'\bGUID\s+"([\da-fA-F]{16})"', path.read_text(encoding="utf-8-sig"))
        if not match:
            raise ValueError(f"No project GUID in {path}")
        return match[1].upper()

    available = {}
    for root in search_roots:
        for candidate in sorted(Path(root).glob("*/*.gproj")):
            available.setdefault(guid(candidate), candidate)
    selected = guid(project)
    available[selected] = project
    loaded = list(dict.fromkeys([selected, *additional_guids]))
    for entry in loaded:
        if entry in available:
            content = available[entry].read_text(encoding="utf-8-sig")
            deps = re.search(r"\bDependencies\s*\{([^}]*)\}", content)
            for dependency in re.findall(r'"([\da-fA-F]{16})"', deps[1] if deps else ""):
                dependency = dependency.upper()
                if dependency != BASE_GAME and dependency not in loaded:
                    loaded.append(dependency)
    return available, loaded


if __name__ == "__main__":
    for project in projects():
        print(project.relative_to(WORKSPACE).as_posix())
