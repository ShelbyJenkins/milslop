"""Measure the client and server observations from a paired rope-drive session."""

import argparse
import codecs
import json
import math
from pathlib import Path
import re


def events(path):
    rows = []
    with path.open("rb") as source:
        bom = source.read(4)
    encoding = "utf-8-sig"
    if bom.startswith((codecs.BOM_UTF32_LE, codecs.BOM_UTF32_BE)):
        encoding = "utf-32"
    elif bom.startswith((codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE)):
        encoding = "utf-16"
    with path.open(encoding=encoding, errors="replace") as stream:
        for line in stream:
            match = re.match(r"^(\d\d):(\d\d):(\d\d\.\d+)\s+SCRIPT.*?\[(LLG-[A-Z-]+)\] (.*)$", line)
            if match:
                hour, minute, second, tag, text = match.groups()
                fields = dict(re.findall(r"(\w+)=(<[^>]*>|.*?)(?= \w+=|$)", text))
                rows.append((3600 * int(hour) + 60 * int(minute) + float(second), tag, fields, text))
    return rows


def vector(fields, name):
    return tuple(map(float, fields.get(name, "0,0,0").strip("<>").split(",")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("session", type=Path)
    session = parser.parse_args().session
    peers = {p: events(session / p / "logs/run/script.log") for p in ("client", "server")}
    stages = [e for e in peers["client"] if e[1] == "LLG-DRIVE-STAGE"]
    result = next((e for e in reversed(peers["client"]) if e[1] == "LLG-DRIVE-RESULT"), None)
    print("Session:", session)
    print("Result:", result[3] if result else "MISSING - interrupted/incomplete run, not acceptance.")
    rows = []
    for start, _, stage, _ in stages:
        if stage.get("stage") != "3":
            continue
        following = next((event for event in stages if event[0] > start), None)
        end = (following or result or peers["client"][-1])[0]
        for peer, samples in peers.items():
            window = [(tag, fields) for t, tag, fields, _ in samples if start <= t < end]
            steps = [f for tag, f in window if tag == "LLG-STEP"]
            impulses = [f for tag, f in window if tag == "LLG-STEP-IMPULSE"]
            jumps = [f for tag, f in window if tag == "LLG-DRIVE-JUMP"]
            deltas = [math.dist(vector(f, "beforeV"), vector(f, "afterV")) for f in impulses]
            rows.append(dict(Cycle=int(stage["cycle"]), Peer=peer, HasFollowingStage=following is not None,
                             PeerObservedThroughWindow=bool(samples) and samples[-1][0] >= end,
                             WallSeconds=round(end - start, 3), Callbacks=len(steps),
                             SimSeconds=round(sum(float(f["dt"]) for f in steps), 3), Impulses=len(impulses),
                             ImpulseSeconds=round(sum(float(f["dt"]) for f in impulses), 3),
                             ImpulseNs=round(sum(math.hypot(*vector(f, "impulseNs")) for f in impulses), 1),
                             ImmediateDeltaVSum=round(sum(deltas), 3), ZeroImmediateDeltaV=sum(d < 1e-5 for d in deltas),
                             LoggedJumps=len(jumps), PeakLoggedResidual=round(max((float(f["residual"]) for f in jumps), default=0), 4)))
    if rows:
        print(json.dumps(rows, indent=2))
    for peer, samples in peers.items():
        totals = [e for e in samples if e[1] in {"LLG-STEP-TOTAL", "LLG-STEP-SUBMITTED", "LLG-STEP-STATE"}]
        for _, tag, _, text in totals[-3:]:
            print(peer, tag, text)


if __name__ == "__main__":
    main()
