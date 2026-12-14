"""Refresh Mil Slop arena content snapshots in the running Workbench, then save the world.

    python milslop/enfusion_addons/MilSlopCore/tools/Refresh-ArenaSnapshot.py SkauPoint [--sweep] [--no-save] [--port 5775]
    python milslop/enfusion_addons/MilSlopCore/tools/Refresh-ArenaSnapshot.py --all [--sweep] [--no-save] [--port 5775]

Workbench must have the world open in edit mode with Mil Slop Core loaded. The
MS_ArenaSnapshotApi Net API handler runs the World Editor's Refresh Arena Snapshot on the named
arena or warm-up area, or on every area with an automatic content component one at a time with
--all, including disabled areas. --sweep saves the world
once the refreshes finish and removes each area's unreferenced snapshot files, as the Refresh and
Sweep plugins do. Workbench's log carries the MS_ARENA_SNAPSHOT lines. Exit code 1 on failure.
"""
import argparse
import json
from pathlib import Path
import socket
import sys
import time


def call(port, parameters, function="MS_ArenaSnapshotApi", timeout=120):
    """One Net API call: u32 protocol version, then length-prefixed client id, content type and JSON."""
    def send(sock, text):
        payload = text.encode("utf-8")
        sock.sendall(len(payload).to_bytes(4, "little") + payload)

    def receive(sock):
        def exact(count):
            data = b""
            while len(data) < count:
                chunk = sock.recv(count - len(data))
                if not chunk:
                    raise ConnectionError("Workbench closed the connection")
                data += chunk
            return data
        return exact(int.from_bytes(exact(4), "little")).decode("utf-8")

    with socket.create_connection(("127.0.0.1", port), timeout=timeout) as sock:
        sock.sendall((1).to_bytes(4, "little"))
        send(sock, "RefreshArenaSnapshot")
        send(sock, "JsonRPC")
        send(sock, json.dumps(dict(parameters, APIFunc=function)))
        error = receive(sock)
        content = receive(sock)
    if error not in ("", "0", "Ok", "OK"):
        raise RuntimeError(f"Net API error {error}: {content}")
    return json.loads(content)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("arena", nargs="?", help="name of the arena or warm-up area entity, e.g. SkauPoint")
    parser.add_argument("--all", action="store_true", help="refresh every area with automatic content, including disabled areas")
    parser.add_argument("--sweep", action="store_true", help="save, then remove unreferenced snapshot files")
    parser.add_argument("--no-save", action="store_true", help="leave the world unsaved (not with --sweep)")
    parser.add_argument("--port", type=int, default=5775, help="Workbench Net API port (5775)")
    parser.add_argument("--timeout", type=float, default=1800, help="seconds to wait for the refreshes (1800)")
    parser.add_argument("--world", help="wait for and require this world alias before preparing its cache")
    parser.add_argument("--keep-references", action="store_true",
                        help="fail instead of changing a saved snapshot reference (cache preparation)")
    args = parser.parse_args()
    if bool(args.arena) == args.all:
        parser.error("name one area or pass --all")
    if args.sweep and args.no_save:
        parser.error("--sweep saves the world before sweeping")

    deadline = time.monotonic() + args.timeout
    if args.world:
        while True:
            try:
                ready = call(args.port, {}, "IsWorkbenchRunning", timeout=5)
                if ready.get("ScriptsCompiled"):
                    projects = call(args.port, {}, "GetLoadedProjects")
                    project = args.world.split(":", 1)[0].lstrip("$")
                    state = call(args.port, {"action": "areas"})
                    loaded = (state.get("world") or "").lower() == args.world.lower()
                    if project in projects.get("Loaded Projects", []) and loaded and state.get("areas"):
                        break
            except (OSError, ConnectionError):
                pass
            if time.monotonic() >= deadline:
                sys.exit(f"Workbench did not load {args.world} with compiled scripts")
            time.sleep(1)
    listing = call(args.port, {"action": "areas"})
    if listing["status"] != "ok":
        sys.exit(listing["status"])
    areas = [args.arena] if args.arena else listing["areas"]
    before = {area: call(args.port, {"action": "status", "arena": area})["snapshot"] for area in areas}
    started = call(args.port, {"action": "refresh", "arena": args.arena or "", "sweep": args.sweep,
                               "keepReferences": args.keep_references})
    if started["status"] != "ok":
        sys.exit(started["status"])
    while True:
        status = call(args.port, {"action": "status"})
        if status["status"] != "ok":
            sys.exit(status["status"])
        if not status["pending"]:
            break
        if time.monotonic() > deadline:
            sys.exit(f"refresh still running after {args.timeout:g} s")
        time.sleep(1)
    snapshots = {}
    for area in areas:
        after = call(args.port, {"action": "status", "arena": area})["snapshot"]
        snapshots[area] = after
        print(f"{area}: snapshot {'changed to' if after != before[area] else 'unchanged at'} {after}")
    if args.sweep:
        print("World saved and swept.")
    elif not args.no_save:
        saved = call(args.port, {"action": "save"})
        if saved["status"] == "verify_on_disk":
            if not saved.get("areas") or len(saved["areas"]) != len(saved["layers"]):
                sys.exit("Missing layer verification details")
            for area, layer in zip(saved["areas"], saved["layers"]):
                snapshot = snapshots.get(area)
                path = Path(layer)
                if not snapshot or not path.is_absolute() or path.suffix != ".layer":
                    sys.exit(f"Invalid snapshot verification details for {area}")
                if f'm_rSnapshot "{snapshot}"' not in path.read_text(encoding="utf-8"):
                    sys.exit(f"Snapshot for {area} missing from {path}")
        elif saved["status"] != "ok":
            sys.exit(f"World not saved: {saved['status']}")
        print("World saved.")
    if args.all:
        validated = call(args.port, {"action": "validate"})
        if validated["status"] != "ok":
            sys.exit(f"Cache validation failed: {validated['status']}")
        print(f"Validated {len(validated['areas'])} areas.")


if __name__ == "__main__":
    main()
