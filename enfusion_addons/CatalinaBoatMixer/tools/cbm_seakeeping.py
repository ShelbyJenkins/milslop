"""Comparable driving cohorts and seakeeping measurements for reports and tune selection."""

import math

from cbm_trials_model import GRAVITY, KNOT

DRIVING_STAGES = ("AHEAD", "ASTERN", "SPIN", "COAST", "CRASH_STOP", "TURN", "ASTERN_TURN")
UNDERWAY_STAGES = ("AHEAD", "TURN")
#: The turn window uses the real boat's lowest top speed, or the variant's top speed.
UNDERWAY_SHARE = 0.75
REST_WINDOW_SECONDS = 10.0
#: Seakeeping quantities in table order, each under way and at rest, with their printed digits.
SEAKEEPING = {"keel_dry_pct": 1, "bow_top_under_pct": 1, "bow_top_under_max_m": 2, "bow_top_under_max_s": 2, "transom_top_under_pct": 1, "transom_top_under_max_m": 2,
              "aft_deck_under_max_m": 2,
              "transom_keel_dry_pct": 1,
              "bow_lift_off_pct": 1, "bow_lift_off_max_m": 2,
              "airborne_pct": 1, "airborne_max_s": 2, "skips_per_min": 1, "short_freefall_episodes_per_min": 1,
              "freefall_pct": 1, "freefall_max_s": 2, "both_ends_under_max_s": 2,
              "submerged_pct": 1, "submerged_max_m": 2, "submerged_max_s": 2,
              "pitch_sd_deg": 2, "pitch_max_deg": 2, "roll_sd_deg": 2, "roll_max_deg": 2,
              "az_rms_g": 2, "az_max_g": 2, "slam_g": 2, "heave_sd_m": 3, "engine_stops": 0}
SEAKEEPING.update({"departure_vy_max_ms": 2, "crest_pitch_reversal_max_s": 2,
                   "crest_unreversed_pct": 1, "entry_exit_vy_max_ms": 2,
                   "entry_exit_slam_max_g": 2})
#: Near-gravity downward acceleration over a tenth of a second. Moving-water drag can also
#: satisfy this threshold while the hull remains wet, so it is not proof of airborne motion.
FREEFALL_SHARE = 0.85
#: A flight shorter than this is a skip: the hull touching down and lifting clear again as the
#: surface falls away under it at speed, not a launch off a crest. A flight is a run of samples
#: with no native lift point wet, so a skip is one to three 10 Hz rows.
SKIP_SECONDS = 0.35
#: The hull's top along its length, the stem head, the gunwale amidships and the transom's top,
#: by their freeboard columns. With all three under the water the whole boat is: the sea has
#: risen over it, not only over a bow driven into a face or a stern pressed under.
HULL_TOPS = ("bow_top_freeboard", "freeboard", "transom_top_freeboard")


def submerged_depth(row):
    """How far under the water the highest of the hull's tops is, m: 0 while any of them is out,
    nan where the row lacks one."""
    freeboards = [row.get(name, float("nan")) for name in HULL_TOPS]
    if not all(math.isfinite(freeboard) for freeboard in freeboards):
        return float("nan")
    return max(0.0, -max(freeboards))


def vertical_accelerations(rows):
    """(row, acceleration) over each pair of contiguous 10 Hz rows, from the centre of mass's
    vertical velocity: the mean acceleration over the tenth of a second before the row, m/s2,
    gravity removed as the probe's own az columns remove it, so a free fall reads -g."""
    previous = None
    for row in rows:
        key = (row["slot"], row["stage"], row["sea"])
        velocity = row.get("vy", float("nan"))
        if not math.isfinite(velocity):
            previous = None
            continue
        if previous and key == previous[0] and 0 < row["run_s"] - previous[1] < 0.15:
            yield row, (velocity - previous[2]) / (row["run_s"] - previous[1])
        previous = (key, row["run_s"], velocity)


def engine_stops(rows):
    """How often the engine went off after running within one boat's manoeuvre over rows."""
    stops, running, previous = 0, False, None
    for row in rows:
        key = (row["slot"], row["stage"], row["sea"])
        if key != previous:
            running, previous = False, key
        engine = row.get("engine", float("nan"))
        if not math.isfinite(engine):
            continue
        if engine:
            running = True
        elif running:
            stops += 1
            running = False
    return stops


def mean(values):
    values = [value for value in values if math.isfinite(value)]
    return sum(values) / len(values) if values else float("nan")


def deviation(values):
    values = [value for value in values if math.isfinite(value)]
    if len(values) < 2:
        return float("nan")
    centre = sum(values) / len(values)
    return math.sqrt(sum((value - centre) ** 2 for value in values) / len(values))


def peak(values):
    """Largest excursion from the mean."""
    values = [value for value in values if math.isfinite(value)]
    if not values:
        return float("nan")
    centre = sum(values) / len(values)
    return max(abs(value - centre) for value in values)


def rest_rows(rows):
    """The final ten seconds before a manoeuvre, after placement and wave build-up."""
    first = next((index for index, row in enumerate(rows) if row["stage"] in DRIVING_STAGES), 0)
    start = first
    while start > 0 and rows[start - 1]["stage"] == rows[first - 1]["stage"]:
        start -= 1
    resting = rows[start:first]
    return [row for row in resting if resting[-1]["run_s"] - row["run_s"] < REST_WINDOW_SECONDS]


def event_durations(rows, columns, holds):
    """Lengths, s, of the continuous events in the probe's 10 Hz samples; a gap, a boat or stage
    change or a row without the columns ends one. None where no row holds the columns."""
    durations, duration, valid = [], 0.0, 0
    previous = None
    for row in rows:
        values = [row.get(name, float("nan")) for name in columns]
        if not all(math.isfinite(value) for value in values):
            if duration:
                durations.append(duration)
            previous, duration = None, 0.0
            continue
        valid += 1
        key = (row["slot"], row["stage"], row["sea"])
        contiguous = previous and key == previous[0] and 0 < row["run_s"] - previous[1] < 0.15
        if holds(*values):
            if contiguous and duration:
                duration += row["run_s"] - previous[1]
            else:
                if duration:
                    durations.append(duration)
                duration = 0.1
        else:
            if duration:
                durations.append(duration)
            duration = 0.0
        previous = (key, row["run_s"])
    if duration:
        durations.append(duration)
    return durations if valid else None


def longest_event(rows, columns, holds):
    """Longest continuous event in the probe's 10 Hz samples; gaps and boat/stage changes end it."""
    durations = event_durations(rows, columns, holds)
    if durations is None:
        return float("nan")
    return max(durations) if durations else 0.0


def motion_events(rows):
    """Trace native lift-contact loss/recontact and burial/recovery at probe cadence.

    Events require an observed transition, recontact/emergence, and 0.5 s of
    contiguous follow-through. Boundary/gapped events are retained as incomplete,
    never scored as a successful recovery. Dry native lift points are a query
    proxy, not proof of flight or a wave crest. Do not use bow_keel_dry here:
    it also becomes zero when the water starts falling, without recontact.
    The session's water-quality gates still apply to every comparison.
    """
    events, block = [], []
    columns = ("lift_wet", "bow_top_freeboard", "transom_top_freeboard", "pitch_rate", "vy")

    def finish(samples):
        for kind, active in (("crest", lambda r: r["lift_wet"] == 0),
                             ("burial", lambda r: min(r["bow_top_freeboard"], r["transom_top_freeboard"]) < 0)):
            index = 0
            while index < len(samples):
                if not active(samples[index]):
                    index += 1
                    continue
                start = index
                while index < len(samples) and active(samples[index]):
                    index += 1
                emerged = index < len(samples)
                end = index if emerged else len(samples) - 1
                follow = end
                while follow + 1 < len(samples) and samples[follow]["run_s"] - samples[end]["run_s"] < 0.5:
                    follow += 1
                complete = start > 0 and emerged and samples[follow]["run_s"] - samples[end]["run_s"] >= 0.49
                cycle = samples[max(0, start - 1):follow + 1]
                reversal = next((r["run_s"] - samples[start]["run_s"] for r in samples[start:end + 1]
                                 if r["pitch_rate"] <= 0), None)
                events.append({"slot": samples[start]["slot"], "sea": samples[start]["sea"],
                               "stage": samples[start]["stage"], "kind": kind,
                               "start_s": samples[start]["run_s"], "end_s": samples[end]["run_s"],
                               "complete": complete, "entry_observed": start > 0, "exit_observed": emerged,
                               "departure_vy_ms": samples[start]["vy"],
                               "peak_vy_ms": max(r["vy"] for r in cycle),
                               "stern_under_m": max(0, -min(r["transom_top_freeboard"] for r in cycle)),
                               "pitch_reversal_s": reversal,
                               "slam_g": max((a / GRAVITY for _, a in vertical_accelerations(cycle)), default=0)})

    for row in rows:
        valid = all(math.isfinite(row.get(k, math.nan)) for k in columns)
        if block and (not valid or any(row[k] != block[-1][k] for k in ("slot", "stage", "sea"))
                      or not 0 < row["run_s"] - block[-1]["run_s"] < 0.15):
            finish(block)
            block = []
        if valid:
            block.append(row)
    finish(block)
    return events


def motion_event_metrics(rows):
    if not rows or any(not math.isfinite(row.get(k, math.nan)) for row in rows
                       for k in ("lift_wet", "bow_top_freeboard", "transom_top_freeboard", "pitch_rate", "vy")):
        return {key: math.nan for key in ("departure_vy_max_ms", "crest_pitch_reversal_max_s", "crest_unreversed_pct",
                                          "entry_exit_vy_max_ms", "entry_exit_slam_max_g")}
    observed = motion_events(rows)
    events = [e for e in observed if e["complete"]]
    crests = [e for e in events if e["kind"] == "crest"]
    burials = [e for e in events if e["kind"] == "burial"]
    result = {"departure_vy_max_ms": max([0] + [e["departure_vy_ms"] for e in crests]),
            "crest_pitch_reversal_max_s": max([0] + [e["pitch_reversal_s"] if e["pitch_reversal_s"] is not None
                                                       else e["end_s"] - e["start_s"] for e in crests]),
            "crest_unreversed_pct": 100 * sum(e["pitch_reversal_s"] is None for e in crests) / len(crests) if crests else 0,
            "entry_exit_vy_max_ms": max([0] + [e["peak_vy_ms"] for e in burials]),
            "entry_exit_slam_max_g": max([0] + [e["slam_g"] for e in burials])}
    # A censored episode alone proves no successful recovery. Absence of any
    # transition is zero exposure only when the hull never enters that state.
    for kind, complete, keys, active in (
        ("crest", crests, ("departure_vy_max_ms", "crest_pitch_reversal_max_s", "crest_unreversed_pct"),
         lambda r: r["lift_wet"] == 0),
        ("burial", burials, ("entry_exit_vy_max_ms", "entry_exit_slam_max_g"),
         lambda r: min(r["bow_top_freeboard"], r["transom_top_freeboard"]) < 0),
    ):
        if not complete and (any(e["kind"] == kind for e in observed) or any(active(r) for r in rows)):
            result.update({key: math.nan for key in keys})
    return result


def seakeeping_metrics(rows):
    """The SEAKEEPING quantities over rows, each nan where no row holds its probe column."""
    def column(name):
        return [row[name] for row in rows if math.isfinite(row.get(name, float("nan")))]

    def percent(name, holds):
        values = column(name)
        return 100 * sum(1 for value in values if holds(value)) / len(values) if values else float("nan")

    def largest(values):
        return max(abs(value) for value in values) if values else float("nan")

    shaking = column("az_rms")
    accelerations = [acceleration for _, acceleration in vertical_accelerations(rows)]
    falling = [row for row, acceleration in vertical_accelerations(rows) if acceleration <= -FREEFALL_SHARE * GRAVITY]
    # Each falling row stands for the tenth of a second before it; a row whose interval was not
    # contiguous never counts, so a run of them is a run of contiguous rows.
    def freefall_longest():
        longest, duration, previous = 0.0, 0.0, None
        for row in falling:
            key = (row["slot"], row["stage"], row["sea"])
            duration = duration + 0.1 if previous and key == previous[0] and 0 < row["run_s"] - previous[1] < 0.15 else 0.1
            longest = max(longest, duration)
            previous = (key, row["run_s"])
        return longest

    def skips_per_minute():
        flights = event_durations(rows, ("lift_wet",), lambda wet: wet == 0)
        minutes = len(column("lift_wet")) / 600
        if flights is None or minutes <= 0:
            return float("nan")
        return sum(1 for flight in flights if flight < SKIP_SECONDS) / minutes

    def short_freefall_per_minute():
        acceleration_rows = [dict(row, vertical_acceleration=acceleration) for row, acceleration in vertical_accelerations(rows)]
        episodes = event_durations(acceleration_rows, ("vertical_acceleration",), lambda acceleration: acceleration <= -FREEFALL_SHARE * GRAVITY)
        minutes = len(acceleration_rows) / 600
        return sum(duration < SKIP_SECONDS for duration in episodes) / minutes if episodes is not None and minutes > 0 else float("nan")

    submerged = [depth for depth in (submerged_depth(row) for row in rows) if math.isfinite(depth)]
    return {**motion_event_metrics(rows), "keel_dry_pct": percent("keel_depth", lambda depth: depth <= 0),
            "bow_top_under_pct": percent("bow_top_freeboard", lambda freeboard: freeboard < 0),
            "bow_top_under_max_m": max(0, -min(column("bow_top_freeboard"))) if column("bow_top_freeboard") else float("nan"),
            "bow_top_under_max_s": longest_event(rows, ("bow_top_freeboard",), lambda freeboard: freeboard < 0),
            "transom_top_under_pct": percent("transom_top_freeboard", lambda freeboard: freeboard < 0),
            "transom_top_under_max_m": max(0, -min(column("transom_top_freeboard"))) if column("transom_top_freeboard") else float("nan"),
            "aft_deck_under_max_m": max(column("aft_deck_under_max_m")) if column("aft_deck_under_max_m") else float("nan"),
            "transom_keel_dry_pct": percent("transom_keel_depth", lambda depth: depth <= 0),
            "bow_lift_off_pct": percent("bow_keel_dry", lambda lifted: lifted > 0),
            "bow_lift_off_max_m": largest(column("bow_keel_dry_max")),
            "airborne_pct": percent("lift_wet", lambda wet: wet == 0),
            "airborne_max_s": longest_event(rows, ("lift_wet",), lambda wet: wet == 0),
            # Short intervals with all queried native lift points dry; query faults can also produce them.
            "skips_per_min": skips_per_minute(),
            # Body-motion diagnostic alongside the native wet-point query proxy; neither alone proves flight.
            "short_freefall_episodes_per_min": short_freefall_per_minute(),
            # Measured from the hull's own motion, not from water queries: the share of tenths of a
            # second in which it fell with at least FREEFALL_SHARE of gravity, and the longest fall.
            "freefall_pct": 100 * len(falling) / len(accelerations) if accelerations else float("nan"),
            "freefall_max_s": freefall_longest() if accelerations else float("nan"),
            "both_ends_under_max_s": longest_event(rows, ("bow_top_freeboard", "transom_top_freeboard"),
                                                  lambda bow, stern: bow < 0 and stern < 0),
            # The whole boat under: the share of rows, how far under the highest of its tops went,
            # and the longest time before it came back out.
            "submerged_pct": 100 * sum(1 for depth in submerged if depth > 0) / len(submerged) if submerged else float("nan"),
            "submerged_max_m": max(submerged) if submerged else float("nan"),
            "submerged_max_s": longest_event(rows, HULL_TOPS, lambda bow, deck, stern: bow < 0 and deck < 0 and stern < 0),
            "pitch_sd_deg": deviation(column("pitch")), "pitch_max_deg": largest(column("pitch")),
            "roll_sd_deg": deviation(column("roll")), "roll_max_deg": largest(column("roll")),
            # Each row's RMS covers the physics steps since the row before, about as many for every row.
            "az_rms_g": math.sqrt(sum(value * value for value in shaking) / len(shaking)) / GRAVITY if shaking else float("nan"),
            "az_max_g": largest(column("az_max")) / GRAVITY,
            # The hardest landing: the largest upward acceleration over a tenth of a second. The
            # per-step peak above can be a single step's spike that the velocity never shows.
            "slam_g": max(accelerations) / GRAVITY if accelerations else float("nan"),
            "heave_sd_m": deviation(column("depth")),
            "engine_stops": float(engine_stops(rows))}


def driving_columns(ships, samples):
    """One ship per manoeuvre per variant, plus duplicate slots for the report to identify."""
    columns, repeated = {}, []
    for slot in sorted(samples):
        if ships.get(slot, {}).get("watch_only") == 1:
            continue
        stages = {row["stage"] for row in samples[slot] if row["stage"] in DRIVING_STAGES}
        if not stages:
            continue
        name = str(ships.get(slot, {}).get("variant", slot))
        column = columns.setdefault(name, {"slots": [], "rows": [], "stages": set()})
        overlap = stages & column["stages"]
        if overlap:
            repeated.append((slot, overlap))
            continue
        column["slots"].append(slot)
        column["rows"] += samples[slot]
        column["stages"] |= stages
    return columns, repeated


def underway_floor(real):
    """One turn speed threshold for every variant when the scaled vessel band is available."""
    band = (real or {}).get("manoeuvring", {}).get("max_speed_kn", {}).get("value")
    if band is None:
        return None
    return UNDERWAY_SHARE * (min(band) if isinstance(band, list) else band) * KNOT


def compare_seakeeping(columns, samples, real=None):
    """Measure only manoeuvres present in every variant, including their own rest windows.

    A sweep supplies AHEAD candidates, so the baseline is measured over AHEAD too. A full
    driving run without sweep candidates can compare AHEAD and TURN. The complete AHEAD
    window includes startup and wave climbs; TURN retains its speed threshold. Missing
    measurements remain NaN; callers must never turn missing evidence into a pass.
    """
    floor = underway_floor(real)
    common = set(UNDERWAY_STAGES)
    for column in columns.values():
        common &= column["stages"]
    stages = tuple(stage for stage in UNDERWAY_STAGES if stage in common) if columns else ()
    results, counts, waiting = {}, {}, set()
    for name, column in columns.items():
        slots = [slot for slot in column["slots"] if any(row["stage"] in stages for row in samples[slot])]
        driven = [row for slot in slots for row in samples[slot]
                  if row["stage"] in stages and math.isfinite(row["speed"])]
        top = max((row["speed"] for row in driven), default=float("nan"))
        threshold = UNDERWAY_SHARE * top if floor is None else floor
        underway, started = [], set()
        for row in driven:
            key = (row["slot"], row["stage"], row["sea"])
            if row["stage"] == "AHEAD" or (threshold > 0 and row["speed"] >= threshold):
                started.add(key)
            # A wave can slow or stop a bad tune, or drown its engine. Keep that failure in the
            # measured window: the burial that drowned the engine and the coast after it.
            if key in started:
                underway.append(row)
        rest = [row for slot in slots for row in rest_rows(samples[slot])]
        waiting |= {row["stage"] for row in rest}
        results[name] = {"underway": seakeeping_metrics(underway), "rest": seakeeping_metrics(rest)}
        results[name]["underway"]["engine_stops"] = float(engine_stops(driven))
        counts[name] = (top, len(underway), len(rest))
    return results, counts, waiting, stages
