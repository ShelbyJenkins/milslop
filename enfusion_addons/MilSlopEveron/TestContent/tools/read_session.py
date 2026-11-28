"""Check arena content, isolation or ownership in a saved server/client session."""

import argparse
from pathlib import Path
import re
import sys


def require(text, pattern):
    match = re.search(pattern, text)
    if not match:
        raise ValueError(f"Missing evidence for {pattern}")
    return match


def reject(text, pattern):
    match = re.search(pattern, text)
    if match:
        raise ValueError(f"Session failure: {match[0]}")


HOST_FAILURE = r"MS_HOST event=phase[^\r\n]*failure=(?!NONE)\w+"


def content(server, client):
    for generation in range(1, 4):
        event = f"generation={generation}"
        placements = re.findall(rf"MS_CONTENT_VALIDATION event=placement {event} index=\d+ registered=1 "
                                r"physicalParent=0 logical=1 transformError=([\d.eE+-]+)", server)
        if len(placements) != 13 or any(float(error) > 0.01 for error in placements):
            raise ValueError(f"Generation {generation} failed placement count or transform checks")
        batches = re.findall(rf"MS_CONTENT_VALIDATION event=batch {event} added=(\d+)", server)
        if len(batches) < 2 or max(map(int, batches)) > 8:
            raise ValueError(f"Generation {generation} exceeded its per-poll construction limit")
        complete = require(server, f"MS_ARENA_BUILD event=complete {event} placements=13 logical=13")
        start = require(server, rf"MS_CONTENT_VALIDATION event=mode_start {event}\b")
        if complete.start() > start.start():
            raise ValueError(f"Generation {generation} started gameplay before completing construction")
        disposed = require(server, rf"MS_CONTENT_VALIDATION event=disposed {event} remaining=0 barrelMoved=([\d.eE+-]+)")
        if float(disposed[1]) < 0.1:
            raise ValueError(f"Generation {generation} did not move its dynamic prop")
        require(client, f"MS_CONTENT_VALIDATION event=client_cleanup {event} present=0 previouslySeen=13")
    partial = require(server, r"MS_CONTENT_VALIDATION event=cancel generation=4 built=(\d+) total=13 stopped=1")
    if not 0 < int(partial[1]) < 13:
        raise ValueError("Expected cancellation during a nonempty partial build")
    reject(server, r"MS_CONTENT_VALIDATION event=mode_start generation=4\b")
    require(client, r"MS_CONTENT_VALIDATION event=client_cleanup generation=4 present=0 previouslySeen=[1-9]\d*")


def isolation(server, client):
    require(server, "MS_SNAPSHOT_PAIRING_TEST event=complete passed=14 total=14")
    for log, phase in ((server, "configured"), (client, "live")):
        reject(log, rf"Invalid delete request|MS_ISOLATION event=failed|{HOST_FAILURE}")
        for area in ("Vanilla", "Pils", "IslandedInAStreamOfStars", "SkauPoint", "WarmUpArea_1", "WarmUpArea_2"):
            require(log, rf"MS_ISOLATION event=originals phase={phase} area={area} recorded=[1-9]\d* remaining=0")
        require(log, r"MS_ISOLATION event=originals phase=\w+ area=IslandedInAStreamOfStars recorded=[1-9]\d* "
                r"remaining=0 configuration=[1-9]\d* missingConfiguration=0")
    for generation, arena in enumerate(("vanilla", "pils", "vanilla"), start=1):
        event = f"generation={generation}"
        for scope in ("warmup", "arena"):
            build = require(server, rf"MS_ISOLATION event=build {event} arena={arena} scope={scope} "
                            r"roots=([1-9]\d*) otherRoots=0 otherEntities=0\b")
            if scope == "warmup":
                require(server, rf"MS_WARMUP_BUILD event=started {event} areaId=1 placements={build[1]}\b")
        for peer, log in enumerate((server, client)):
            require(log, f"MS_ISOLATION event=live {event} client={peer} passed=1")
        require(server, rf"MS_MATCH_ROOT event=verify matchSequence={generation} succeeded=1 recorded=[1-9]\d* remaining=0 globalFlush=0")
        require(client, rf"MS_OWNERSHIP_VALIDATION event=client_cleanup {event} present=0 previouslySeen=[1-9]\d* unrelated=1")
        require(client, rf"MS_WARMUP_CLEANUP event=local_verified {event} revision=\d+ remaining=0 observed=[1-9]\d*")
    print("Door interaction and appearance require the attended checks in the validation guide.")


def ownership(server, client):
    reject(server, "MS_PREFAB_CENSUS event=survivor")
    for log in (server, client):
        reject(log, HOST_FAILURE)
    for generation in range(1, 5):
        event = f"generation={generation}"
        require(server, rf"MS_PREFAB_CENSUS event=verify {event} captured=[1-9]\d* remaining=0 complete=1")
        if re.search(rf"MS_PREFAB_CENSUS event=verify {event}[^\r\n]*assembly=1", server):
            require(server, rf"MS_PREFAB_CENSUS event=late_spawn {event} constructed=[1-9]\d* remaining=0 accepted=0")
            require(server, rf"MS_PREFAB_CENSUS event=late_verify {event} captured=\d+ remaining=0 complete=1")
        require(server, f"MS_OWNERSHIP_VALIDATION event=late_completion {event} spawned=1 accepted=0 alive=0 unrelated=1")
        require(client, rf"MS_OWNERSHIP_VALIDATION event=client_cleanup {event} present=0 previouslySeen=[1-9]\d* unrelated=1")
        if generation < 4:
            require(server, f"MS_OWNERSHIP_VALIDATION event=combat_possession {event} registered=1 warmupTracked=0 staleIntent=0")
            live = require(server, rf"MS_OWNERSHIP_VALIDATION event=live {event} recorded=\d+ replicated=\d+ "
                           r"logicalGroups=(\d+) physicalCharacters=0 looseItem=1 unrelated=1")
            if not int(live[1]):
                raise ValueError(f"Generation {generation} did not establish live logical groups")
            require(server, rf"MS_MATCH_ROOT event=verify matchSequence={generation} succeeded=1 recorded=\d+ remaining=0 globalFlush=0")
            require(server, f"MS_OWNERSHIP_VALIDATION event=disposed {event} remaining=0 unrelated=1")
            require(client, rf"MS_OWNERSHIP_VALIDATION event=client_live {event} present=[1-9]\d* unrelated=1")
    require(client, r"MS_SPAWN_BENCH event=client_controlled[^\r\n]*body=0x")
    require(server, "MS_OWNERSHIP_VALIDATION event=forced_preparation remaining=0 closed=1 unrelated=1")
    print("Movement, inventory and failure observations require the attended checks in the validation guide.")


if __name__ == "__main__":
    checks = {"ownership": ownership, "content": content, "isolation": isolation}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("check", choices=checks)
    parser.add_argument("session_directory", type=Path)
    args = parser.parse_args()
    try:
        checks[args.check](*((args.session_directory / peer / "logs/console.log").read_text(encoding="utf-8-sig")
                             for peer in ("server", "client")))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
    print(f"Passed {args.check} telemetry checks.")
