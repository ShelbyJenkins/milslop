"""Check three arena lifecycles in one saved authority/client session."""
import argparse
from math import dist
from pathlib import Path
import re
import sys


LABELS = ("arena", "structures", "wall", "barrel", "vehicle", "group", "walker", "leaver", "casualty",
          "loose_pickup", "physical_control_root", "physical_control", "unrelated")


def position(text, cycle):
    matches = re.findall(fr"\[ALT-SAMPLE\] server=\d cycle={cycle} phase=3 label=barrel exists=1 pos=<([^>]+)>", text)
    if not matches:
        raise ValueError(f"No barrel position before deletion in cycle {cycle}")
    x, y, z = map(float, matches[-1].split(","))
    return x, y, z


def validate(session, clients):
    def log(peer, name):
        return (session / peer / "logs/run" / name).read_text(encoding="utf-8-sig", errors="replace")

    authority = log("server", "script.log")
    terminal = list(re.finditer(r"\[ALT-RESULT\] cycles=(\d+) failures=(\d+) players=(\d+)", authority))
    if not terminal:
        raise ValueError("No terminal server result in this session")
    if tuple(map(int, terminal[-1].groups())) != (3, 0, clients):
        raise ValueError(f"Incomplete or failed server run: {terminal[-1][0]}")
    print(terminal[-1][0])
    for peer in ["server", *(f"client{i}" for i in range(1, clients + 1))]:
        script = authority if peer == "server" else log(peer, "script.log")
        errors = re.search(r"^.*(?:\bException\b|\bERROR\b|\bmismatch\b|cannot load|failed to load).*$",
                           script + "\n" + log(peer, "console.log"), re.I | re.M)
        if errors:
            raise ValueError(f"{peer} runtime error: {errors[0]}")
        for cycle in range(1, 4):
            sample = fr"\[ALT-SAMPLE\] server=\d cycle={cycle} phase=[1-3] label="
            for label in LABELS:
                if not re.search(sample + fr"{label} exists=1\b", script):
                    raise ValueError(f"{peer} never observed {label} before deletion in cycle {cycle}")
            ids = set(re.findall(sample + r"\S+ exists=1 .*?rpl=(-?\d+)", script))
            if peer == "server":
                for check in ("scope_empty", "unrelated_survives"):
                    if not re.search(fr"cycle={cycle} phase=5 check={check} ok=1\b", script):
                        raise ValueError(f"Server did not complete {check} in cycle {cycle}")
            else:
                cleanups = re.findall(fr"\[ALT-CLIENT-CLEANUP\] cycle={cycle} remaining=(\d+) unrelated=(\d+) observed=(\d+)", script)
                if not cleanups or cleanups[-1][:2] != ("0", "1") or int(cleanups[-1][2]) < len(ids):
                    raise ValueError(f"{peer} cleanup was incomplete in cycle {cycle}")
                distance = dist(position(authority, cycle), position(script, cycle))
                if not distance <= 0.25:
                    raise ValueError(f"{peer} barrel did not converge in cycle {cycle}: {distance} metres")
            print(f"{peer} cycle={cycle} liveReplicationIds={len(ids)} cleanup=empty unrelated=present")
    print("Telemetry checks satisfied. Complete the live observations in docs/validation.md before accepting behavior.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    parser.add_argument("--clients", type=int, choices=[1, 2], default=2)
    args = parser.parse_args()
    try:
        validate(args.session, args.clients)
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
