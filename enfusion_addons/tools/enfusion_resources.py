"""Supply missing imported assets and referenced arena snapshots in private Linux add-on mounts."""

from collections import deque
import os
from pathlib import Path, PurePosixPath
import re
import shutil

from enfusion_projects import project_files


REFERENCE = re.compile(r'"\{([\da-fA-F]{16})\}(Prefabs/Generated/[^"]+)"')
PARENT = re.compile(r'\bParent\s+"\{([\da-fA-F]{16})\}([^"]+)"')


def project_identity(project):
    text = project.read_text(encoding="utf-8-sig")
    name = re.search(r'\bID\s+"([^"]+)"', text)
    guid = re.search(r'\bGUID\s+"([\da-fA-F]{16})"', text)
    return (name[1], guid[1].upper()) if name and guid else None


def private_directories(root, parts):
    """Replace only links inside the session mount before adding a generated file."""
    current = root
    if current.is_symlink():
        raise ValueError(f"Expected a private mount directory: {current}")
    for part in parts:
        current = current / part
        if current.is_symlink():
            source = current.resolve(strict=True)
            current.unlink()
            current.mkdir()
            for item in source.iterdir():
                (current / item.name).symlink_to(item, target_is_directory=item.is_dir())
        else:
            current.mkdir(exist_ok=True)
    return current


def stage_resources(project, world, mounts, cache_roots):
    prepared = {}
    imported = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "milslop/addons"
    for root in [*cache_roots, imported]:
        for candidate in sorted(root.glob("*/*.gproj")):
            prepared.setdefault(project_identity(candidate), []).append(candidate.parent)

    projects, caches = {}, {}
    for source in mounts:
        identity = project_identity(source)
        if identity:
            projects[identity[0]] = source
            if identity in prepared:
                caches[source] = prepared[identity]
                stage_imports(source.parent, mounts[source], prepared[identity])
    stage_snapshots(project, world, mounts, projects, caches)


def stage_imports(source, mount, caches):
    for meta in project_files(source):
        asset = meta.with_suffix("")
        if meta.suffix != ".meta" or asset.suffix not in {".xob", ".edds"} or asset.exists():
            continue
        relative = asset.relative_to(source)
        # Line endings vary between a Windows-prepared cache and a Linux checkout.
        expected = meta.read_text(encoding="utf-8-sig")
        for cache in caches:
            cached = cache / relative
            cached_meta = cached.with_name(cached.name + ".meta")
            if cached.is_file() and cached_meta.is_file() and cached_meta.read_text(encoding="utf-8-sig") == expected:
                parent = private_directories(mount, relative.parts[:-1])
                (parent / asset.name).symlink_to(cached.resolve())
                break


def stage_snapshots(project, world, mounts, projects, caches):

    def resolve_resource(guid, name):
        for source in projects.values():
            file = source.parent / name
            meta = file.with_name(file.name + ".meta")
            if file.is_file() and meta.is_file() and f'{{{guid}}}{name}' in meta.read_text(encoding="utf-8-sig"):
                return file
        return None  # The base game and packed add-ons own other parent worlds.

    name = str(world)
    if name.startswith("$") and ":" in name:
        owner, relative = name[1:].split(":", 1)
        if owner not in projects:
            return
        start = projects[owner].parent / relative
    elif match := re.fullmatch(r"\{([\da-fA-F]{16})\}(.+)", name):
        start = resolve_resource(*match.groups())
    else:
        start = Path(world)
        if not start.is_absolute():
            start = project.parent / start
    if not start or not start.is_file() or start.suffix != ".ent":
        return

    pending = deque([start])
    seen = set()
    while pending:
        file = pending.popleft()
        if file in seen:
            continue
        seen.add(file)
        source = file.read_text(encoding="utf-8-sig", errors="replace")
        if file.suffix == ".ent":
            pending.extend(file.with_name(file.stem + "_Layers").rglob("*.layer"))
            for guid, name in PARENT.findall(source):
                parent = resolve_resource(guid, name)
                if parent:
                    pending.append(parent)
        for guid, name in REFERENCE.findall(source):
            parts = PurePosixPath(name).parts
            if len(parts) < 4 or ".." in parts or "\\" in name:
                raise ValueError(f"Invalid snapshot path in {file}: {name}")
            owner = projects.get(parts[2])
            if not owner:
                raise ValueError(f"Snapshot owner {parts[2]} is missing from the project closure")
            mount = mounts[owner]
            snapshot = mount / name
            meta = snapshot.with_name(snapshot.name + ".meta")
            required = f'{{{guid}}}{name}'
            if not snapshot.is_file() and not meta.is_file():
                if mount.resolve() == owner.parent.resolve():
                    raise ValueError(f"Expected a private mount for {owner}")
                for cache in caches.get(owner, []):
                    cached = cache / name
                    cached_meta = cached.with_name(cached.name + ".meta")
                    if cached.is_file() and cached_meta.is_file() and required in cached_meta.read_text(encoding="utf-8-sig"):
                        private_directories(mount, parts[:-1])
                        shutil.copyfile(cached, snapshot)
                        shutil.copyfile(cached_meta, meta)
                        break
                else:
                    raise ValueError(f"No prepared arena snapshot matching {required}; refresh the owning world in Workbench")
            elif not snapshot.is_file() or not meta.is_file() or required not in meta.read_text(encoding="utf-8-sig"):
                raise ValueError(f"Snapshot metadata does not match {required}")
            pending.append(snapshot)
