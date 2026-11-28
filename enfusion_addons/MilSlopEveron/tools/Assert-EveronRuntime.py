"""Verify shared-runtime startup, curtain lookup and match rotation in an Everon authority log."""

import argparse
from collections import Counter
from pathlib import Path
import re
import sys


PHASE = re.compile(r"MS_HOST event=phase phase=(\w+) sequence=(\d+) generation=(\d+) entry=(\S*) arena=(\S*) "
                   r"mode=(\S*) ruleset=(\S*) failure=(\S+) reason=(.*)$")
NEXT = dict(zip(("SELECTING", "PREPARING", "STARTING", "LIVE", "COMPLETE", "TEARDOWN"),
                ("PREPARING", "STARTING", "LIVE", "COMPLETE", "TEARDOWN", "SELECTING")))
FAILURE = re.compile(r"MS_HOST event=(configuration_failed|start_failed|lobby_retry_rejected)\b|"
                     r"SCRIPT\s+\([WE]\):\s+MS_(?:REMOVAL\b|RemovalEntity:)|RV_RUNTIME event=start_failed\b|"
                     r"(MS_RV_RUNTIME_VALIDATION|MS_WARMUP_TEARDOWN_VALIDATION|AL_LIFECYCLE_VALIDATION) .*result=FAIL\b|"
                     r"MS_AUTHORING_LIVE .*result=failed\b", re.I)


def check(lines, matches, areas, names):
    counts = Counter()
    phase = ""
    generation = sequence = 0
    identity = ("", "", "", "")
    arenas = set()
    for number, line in enumerate(lines, 1):
        if "Could not find SCR_FactionManager" in line or "NULL pointer to instance. Variable 'm_FactionManager'" in line:
            raise ValueError(f"faction_catalog_initialization_failed line={number} detail={line.strip()}")
        if FAILURE.search(line):
            raise ValueError(f"runtime_failure line={number} detail={line.strip()}")
        if re.search(r"MS_HOST event=started worldId=everon\s*$", line):
            counts["host"] += 1
        if re.search(r"RV_RUNTIME event=started\b", line):
            counts["runtime"] += 1
        if re.search(r"MS_RV_RUNTIME_VALIDATION event=curtain_lookup result=PASS\b", line):
            counts["lookup"] += 1
        if re.search(r"MS_WARMUP_TEARDOWN_VALIDATION event=checked .*result=PASS\b", line):
            counts["teardown"] += 1
        author = re.search(r"MS_AUTHORING_LIVE event=complete passed=\d+ failed=(\d+)\s*$", line)
        if author:
            if int(author[1]):
                raise ValueError(f"authoring_failure line={number}")
            counts["authoring"] += 1
        if not re.search(r"MS_HOST event=phase\b", line):
            continue
        row = PHASE.search(line)
        if not row:
            raise ValueError(f"malformed_host_phase line={number}")
        new_phase = row[1]
        sequence_now, generation_now = int(row[2]), int(row[3])
        identity_now = row.groups()[3:7]
        if row[8] != "NONE":
            raise ValueError(f"host_failure line={number} failure={row[8]} detail={row[9]}")
        if not phase:
            if (new_phase, sequence_now, generation_now, identity_now) != ("SELECTING", 0, 0, identity):
                raise ValueError(f"cold_start_missing line={number}")
        elif NEXT[phase] != new_phase:
            raise ValueError(f"phase_order line={number} previous={phase} next={new_phase}")
        elif new_phase == "PREPARING":
            if sequence_now != sequence + 1 or generation_now != generation + 1 or not all(identity_now):
                raise ValueError(f"match_identity line={number}")
            sequence, generation, identity = sequence_now, generation_now, identity_now
        elif (sequence_now, generation_now) != (sequence, generation):
            raise ValueError(f"generation_changed_within_match line={number}")
        elif new_phase == "SELECTING":
            if any(identity_now):
                raise ValueError(f"selection_retained_match line={number}")
        elif identity != identity_now:
            raise ValueError(f"identity_changed_within_match line={number}")
        phase = new_phase
        counts[phase] += 1
        if phase == "LIVE":
            arenas.add(row[5])

    if counts["host"] != 1 or counts["runtime"] != 1:
        raise ValueError(f"startup_count hosts={counts['host']} runtimes={counts['runtime']} expected=1 use_one_fresh_session")
    if counts["lookup"] != 1 or counts["authoring"] != 1:
        raise ValueError(f"loaded_world_checks_missing_or_repeated lookup={counts['lookup']} authoring={counts['authoring']}")
    live, completed = counts["LIVE"], counts["COMPLETE"]
    if live < matches or completed < matches - 1 or len(arenas) < areas:
        raise ValueError(f"rotation_incomplete live={live}/{matches} completed={completed} arenas={len(arenas)}/{areas} lastPhase={phase}")
    if counts["teardown"] != live:
        raise ValueError(f"warmup_teardown_unchecked live={live} checked={counts['teardown']}")
    for name in names:
        if name not in arenas:
            raise ValueError(f"arena_not_live name={name} live={','.join(sorted(arenas))}")
    print(f"MS_EVERON_RUNTIME_CHECK result=PASS live={live} completed={completed} arenas={len(arenas)} sharedRuntime=1 curtainLookup=PASS")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--required-live-matches", type=int, default=2)
    parser.add_argument("--required-arenas", type=int, default=2)
    parser.add_argument("--required-arena-names", nargs="+", default=[])
    args = parser.parse_args()
    if not (2 <= args.required_live_matches <= 1000 and 1 <= args.required_arenas <= 1000):
        parser.error("required live matches must be 2–1000 and required arenas 1–1000")
    try:
        with args.log.open(encoding="utf-8-sig", errors="replace") as log:
            check(log, args.required_live_matches, args.required_arenas, args.required_arena_names)
    except (ValueError, OSError) as error:
        sys.exit(f"MS_EVERON_RUNTIME_CHECK result=FAIL reason={error}")
