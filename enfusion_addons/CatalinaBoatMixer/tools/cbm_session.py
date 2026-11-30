"""Read a captured trial and validate the evidence used for tuning."""

import csv
import hashlib
import json
import math
import re
from pathlib import Path

from cbm_resources import (RESERVE_READBACK, SUITE, WORKSPACE, chain_tune, config_path,
                           read_chain, resource_path, trials_prefab)
from cbm_seakeeping import UNDERWAY_STAGES

EVENT_LINE = re.compile(r"CBM_TRIALS (event=.*)$")
EVENT_FIELD = re.compile(r'(\w+)=(<[^>]*>|"[^"]*"|\S+)')
SETTLING_STAGES = {"CALM", "SETTLE", "SEA_SETTLE"}
#: The probe writes bool columns such as `engine` as text.
BOOLEAN_VALUES = {"true": 1.0, "false": 0.0}
RUNTIME_RESOURCES = {".et", ".emat", ".conf", ".ct", ".gamemat", ".physmat", ".xob", ".gproj"}
RESOURCE_REF = re.compile(r'\{([0-9a-fA-F]{16})\}([^\s"\x00{}<>]+)')
BARE_RESOURCE_REF = re.compile(r'"([^"\x00{}]+\.(?:et|emat|conf|ct|gamemat|physmat|xob|gproj))"', re.I)


def parse_value(text):
    if len(text) >= 2 and text[0] == '"' and text[-1] == '"':
        return text[1:-1]
    try:
        if text.startswith("<") and text.endswith(">"):
            return tuple(float(part) for part in text[1:-1].split(","))
        return float(text)
    except ValueError:
        return text


def read_events(log_directory):
    """CBM_TRIALS events from script.log, or console.log when script.log has none, plus
    every script error and VM exception line from console.log."""
    def lines(name):
        path = log_directory / name
        return path.read_text(encoding="utf-8", errors="replace").splitlines() if path.exists() else []

    console = lines("console.log")
    errors = [line.strip() for line in console if re.search(r"SCRIPT\s+\(E\)|Virtual Machine Exception", line)]
    events = []
    for source in (lines("script.log"), console):
        for line in source:
            match = EVENT_LINE.search(line)
            if match:
                events.append({key: parse_value(value) for key, value in EVENT_FIELD.findall(match.group(1))})
        if events:
            break
    return events, errors


def read_samples(path):
    """Rows grouped by slot in time order, plus how many malformed rows were dropped."""
    by_slot, dropped = {}, 0
    if not path.exists():
        return by_slot, dropped
    with path.open(newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle)
        last_column = reader.fieldnames[-1] if reader.fieldnames else "contacts"
        for row in reader:
            if None in row or None in row.values() or not row.get(last_column):
                dropped += 1
                continue
            parsed = {}
            for key, value in row.items():
                if key == "stage":
                    parsed[key] = value
                    continue
                try:
                    parsed[key] = float(value)
                except ValueError:
                    parsed[key] = BOOLEAN_VALUES.get(value.lower(), float("nan"))
            slot, run_time = parsed.get("slot", math.nan), parsed.get("run_s", math.nan)
            if not math.isfinite(slot) or not slot.is_integer() or not math.isfinite(run_time) or not parsed.get("stage"):
                dropped += 1
                continue
            by_slot.setdefault(int(parsed["slot"]), []).append(parsed)
    for rows in by_slot.values():
        rows.sort(key=lambda row: row["run_s"])
    return by_slot, dropped


def read_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, ValueError) as error:
        raise SystemExit(f"Cannot read {path}: {error}") from error


class TrialSession:
    """Manifest, captured boat config, events and samples from one runner session.

    Legacy sessions can use their original config only while its captured hash matches.
    Reports may inspect incomplete runs; tuning explicitly requires a completed driving run.
    """

    def __init__(self, directory):
        self.directory = Path(directory)
        self.manifest = read_json(self.directory / "manifest.json")
        run_id = self.manifest.get("runId", "")
        if not re.fullmatch(r"[A-Za-z0-9_-]+", run_id):
            raise SystemExit("The session manifest has no valid runId.")
        self.source_hashes = {name.replace("\\", "/"): value.lower()
                              for name, value in self.manifest.get("sourceHashes", {}).items()}
        self.source_root = WORKSPACE if self.manifest.get("sourceRoot") == "repository" else SUITE
        snapshot = self.directory / "boat-config.json"
        if snapshot.is_file():
            expected = self.manifest.get("boatConfigSha256", "").lower()
        else:
            snapshot = Path(self.manifest.get("boatConfig", ""))
            source_config = config_path(self.manifest.get("boat"))
            expected = self.source_hashes.get(source_config.relative_to(self.source_root).as_posix(), "")
        if not expected or not snapshot.is_file() or hashlib.sha256(snapshot.read_bytes()).hexdigest() != expected:
            raise SystemExit("The session's boat configuration is missing or changed. Run trials again to capture it.")
        self.config = read_json(snapshot)
        self.events, self.errors = read_events(self.directory / "server/logs/cbm")
        self.run_directory = self.directory / "server/profile/CatalinaBoatMixer" / run_id
        self.samples, self.dropped = read_samples(self.run_directory / "samples.csv")
        self.schedule = next((event for event in self.events if event.get("event") == "schedule"), {})
        self.watched = {event["slot"] for event in self.events if event.get("event") == "ship" and event.get("watch_only") == 1}
        self.contact_mismatches = [event for event in self.events if event.get("event") == "water_contact_mismatch"
                                   and event.get("stage") not in SETTLING_STAGES and event.get("slot") not in self.watched]
        self.surface_gaps = self.find_surface_gaps()
        self.engine_stops = self.find_engine_stops()

    def driven_rows(self):
        """Sample rows of boats under orders, after the settling stages that precede the first order."""
        return [row for slot, rows in self.samples.items() if slot not in self.watched
                for row in rows if row["stage"] not in SETTLING_STAGES]

    def find_engine_stops(self):
        """Where a driven boat's engine went off after running in the same manoeuvre, and when it ran again.

        The simulation throttle stays open through a drowning shutdown, so only the engine state
        or a zero rpm shows the boat coasting. The trial driver starts the engine again once the
        controller lets it; each stop records its slot, stage, sea, run_s and the restart's run_s,
        None where the manoeuvre ended with the engine off. The seakeeping measurements keep the
        rows between a stop and the boat regaining way: the drowning is the tune's failure.
        """
        stops, running, previous, open_stop = [], False, None, None
        for row in self.driven_rows():
            key = (int(row["slot"]), row["stage"], row["sea"])
            if key != previous:
                running, previous, open_stop = False, key, None
            engine = row.get("engine", math.nan)
            if not math.isfinite(engine):
                continue
            if engine:
                if open_stop is not None:
                    open_stop["restart_s"] = row["run_s"]
                    open_stop = None
                running = True
            elif running:
                open_stop = {"slot": key[0], "stage": key[1], "sea": key[2], "run_s": row["run_s"], "restart_s": None}
                stops.append(open_stop)
                running = False
        return stops

    def find_surface_gaps(self):
        """Flag a moving sea abruptly becoming exactly flat across the sampled hull for 0.3 s.

        Require a recent wave in the same stage and a sea state of at least 2, so calm water
        and the beginning of a sea build are not mistaken for missing ocean-query data.
        """
        seas = {event["index"]: event.get("state", 0) for event in self.events if event.get("event") == "sea"}
        bases = {int(event["slot"]): round(event["base"], 4) for event in self.events
                 if event.get("event") == "survey" and event.get("ocean") == 1}
        gaps = []
        for slot, rows in self.samples.items():
            if slot not in bases:
                continue
            base, previous, last_wave, count = bases[slot], None, -math.inf, 0
            for row in rows:
                key = (row["stage"], row["sea"])
                if previous is None or previous[0] != key or not 0 < row["run_s"] - previous[1] < 0.15:
                    last_wave, count = -math.inf, 0
                previous = (key, row["run_s"])
                if seas.get(row["sea"], 0) < 2:
                    continue
                if abs(row.get("water", math.nan) - base) > 0.1:
                    last_wave = row["run_s"]
                flat = (row.get("water") == base and row.get("wp_mean") == base
                        and row.get("grad_x") == 0 and row.get("grad_z") == 0)
                count = count + 1 if flat and row["run_s"] - last_wave < 5 else 0
                if count == 3:
                    gaps.append((slot, row["run_s"]))
        return gaps

    def require_native_buoyancy(self, slots=None):
        """A helm at handling 1 can still receive scripted buoyancy forces."""
        if slots is None:
            slots = {event["slot"] for event in self.events
                     if event.get("event") == "ship" and event.get("watch_only") != 1}
        native = {event["slot"] for event in self.events if event.get("event") == "reserve"
                  and event.get("result") == "OK" and event.get("water_motion") == 0
                  and (event.get("gain") == 0 or event.get("displacement") == 0)}
        native |= {event["slot"] for event in self.events if event.get("event") == "reserve_activity"
                   and event.get("active") in (0, "false")}
        if not slots or not slots <= native:
            raise SystemExit("Native buoyancy tuning requires readbacks proving scripted reserve lift and water motion are disabled on every tested boat.")

    def require_comparison_buoyancy(self):
        """Validate native candidates independently of the production reference's force mode."""
        ships = {int(e["slot"]): str(e["variant"]).split(" handling ")[0] for e in self.events
                 if e.get("event") == "ship" and e.get("watch_only") != 1}
        native = {slot for slot, name in ships.items() if name.startswith("native_")}
        if not native:
            self.require_reference_buoyancy({slot for slot, name in ships.items() if name == "shipped"})
            return
        if set(ships.values()) - {"shipped"} - {name for name in ships.values() if name.startswith("native_")}:
            raise SystemExit("A native comparison needs shipped, native_control and named native_ candidates.")
        if "shipped" not in ships.values() or "native_control" not in ships.values():
            raise SystemExit("Native candidate comparisons must retain both shipped and native_control.")
        self.require_native_buoyancy(native)
        self.require_reference_buoyancy({slot for slot, name in ships.items() if name == "shipped"})

    def comparison_settings(self):
        """Effective settings by variant, excluding placement and manoeuvre orders.

        A reference may evolve between experiments, but one ranked comparison
        must not silently combine different tunes under the same label.
        """
        result = {}
        for ship in self.events:
            if ship.get("event") != "ship" or ship.get("watch_only") == 1:
                continue
            name = str(ship["variant"]).split(" handling ")[0]
            settings = {"body": {key: ship.get(key) for key in ("mass", "com", "mins", "maxs")}}
            for event in self.events:
                if event.get("slot") == ship["slot"] and event.get("event") in (
                        "readback", "thrust", "reserve", "reserve_activity"):
                    settings[event["event"]] = {key: value for key, value in event.items()
                                                if key not in ("event", "slot", "manoeuvre", "turn_side")}
            if name in result and result[name] != settings:
                raise SystemExit(f"Variant {name} has different effective tunes within one run; label each tune separately.")
            result[name] = settings
        return result

    def require_reference_buoyancy(self, slots):
        """Verify the selected reference slots match production's assistance switches and gains."""
        if not slots:
            raise SystemExit("No production reference slots were recorded.")
        expected = chain_tune(read_chain(resource_path(self.config["prefab"])))
        activity = {int(e["slot"]): e for e in self.events if e.get("event") == "reserve_activity"}
        readings = {int(e["slot"]): e for e in self.events if e.get("event") == "reserve" and e.get("result") == "OK"}
        for slot in slots:
            state = activity.get(slot, {})
            active = state.get("active")
            enabled = state.get("enabled", 0 if state.get("present") == 0 else None)
            if enabled not in (0, 1, "true", "false") or (enabled in (1, "true")) != bool(expected["Enabled"]):
                raise SystemExit("The shipped reference's Enabled readback differs from production or is missing.")
            has_forces = expected["m_fWaterMotion"] > 0 or (expected["m_fGain"] > 0 and expected["m_fDisplacement"] > 0)
            if (expected["Enabled"] and has_forces and active not in (1, "true")) or (
                    not expected["Enabled"] and active not in (0, "false")):
                raise SystemExit("The shipped reference's active force mode differs from production or is missing.")
            if expected["Enabled"]:
                for attribute, key in RESERVE_READBACK.items():
                    if attribute == "Enabled":
                        continue
                    actual = readings.get(slot, {}).get(key, math.nan)
                    if not isinstance(actual, (float, int)) or not math.isclose(actual, expected[attribute], rel_tol=1e-5, abs_tol=1e-5):
                        raise SystemExit(f"The shipped reference's {attribute} readback differs from production or is missing.")

    def require_driving(self, boat, sea_state=None, native_buoyancy=False, allow_engine_stops=False):
        if self.manifest.get("boat") != boat or self.manifest.get("trial") != "Driving":
            raise SystemExit(f"Expected a driving session for {boat}.")
        kinds = {event.get("event") for event in self.events}
        if "complete" not in kinds or kinds & {"failed", "budget_stop"} or self.dropped:
            raise SystemExit("Tuning requires a completed trial without failed stages or malformed sample rows.")
        if not self.samples or self.schedule.get("programme") != "DRIVING":
            raise SystemExit("The session has no driving schedule or samples.")
        if kinds & {"guard", "release"} or self.manifest.get("releaseAfter"):
            raise SystemExit("A shoal guard or throttle-release experiment interrupted the driving orders; run clean trials.")
        if self.contact_mismatches:
            raise SystemExit("Native water contact disagreed with the sampled sea. Inspect the run and repeat with one boat before tuning.")
        if self.surface_gaps:
            raise SystemExit("The ocean query abruptly became flat across the hull in a moving sea. Inspect the ocean material before tuning the boat.")
        if not any(math.isfinite(row.get("engine", math.nan)) for row in self.driven_rows()):
            raise SystemExit("The samples do not record the engine state. Run trials again with the current probe.")
        # Tuning measures the ahead and turn manoeuvres alone; a stop in another is reported, not measured.
        if not allow_engine_stops and any(stop["restart_s"] is None and stop["stage"] in UNDERWAY_STAGES for stop in self.engine_stops):
            raise SystemExit("The engine stopped during an ahead or turn manoeuvre and did not run again; the rest of it is a coast. Repeat the run before tuning.")
        handling = self.manifest.get("handling")
        driven_slots = {event["slot"] for event in self.events
                        if event.get("event") == "ship" and event.get("watch_only") != 1}
        native_slots = {event["slot"] for event in self.events
                        if event.get("event") == "helm" and event.get("handling") == 1}
        if (handling is not None and float(handling) != 1) or not driven_slots <= native_slots:
            raise SystemExit("Tuning requires native handling (1).")
        if native_buoyancy:
            self.require_native_buoyancy()
        if sea_state is not None:
            if self.schedule.get("driving_state") != sea_state:
                raise SystemExit(f"Expected driving sea state {sea_state}; the session ran {self.schedule.get('driving_state')}.")
            if sea_state != 0 and not any(event.get("event") == "sea" and event.get("index") == 1
                    and event.get("state") == sea_state and event.get("accepted") in (1, "true") for event in self.events):
                raise SystemExit("The session does not confirm that the requested driving sea was accepted.")

    def require_sources(self, paths):
        """Do not apply a captured tune against different source files."""
        for path in paths:
            name = path.resolve().relative_to(self.source_root).as_posix()
            expected = self.source_hashes.get(name)
            if not expected or not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
                raise SystemExit(f"{name} changed or was not captured by the run. Run trials again before selecting a tune.")

    def runtime_sources(self, roots=None):
        """The boat's resource closure, game scripts and captured sea resources.

        The audit also captures other boats and Workbench plugins because Trials loads
        their projects. Their assets and editor code are not this boat's physics.
        GUIDs disambiguate resources with the same virtual path in different projects;
        path fallback is used only where no metadata provides a conflicting GUID.
        """
        captured = {name: self.source_root / name for name in self.source_hashes}
        resources = {name: path for name, path in captured.items() if path.suffix.lower() in RUNTIME_RESOURCES}
        by_guid, virtual_paths, resource_guids = {}, {}, {}
        projects = {}
        for name, path in resources.items():
            meta = path.with_name(path.name + ".meta")
            match = re.search(r'Name\s+"\{([0-9a-fA-F]{16})\}([^"\r\n]+)"',
                              meta.read_text(encoding="utf-8", errors="replace")) if meta.is_file() else None
            if match:
                guid, virtual = match.group(1).lower(), match.group(2).replace("\\", "/").lower()
                resource_guids[name] = guid
                by_guid.setdefault(guid, []).append(name)
                virtual_paths.setdefault(virtual, []).append(name)
            if path.suffix.lower() == ".gproj":
                projects[path.parent] = name

        def resolve(guid, virtual):
            virtual = virtual.replace("\\", "/").lower()
            names = by_guid.get(guid.lower(), []) if guid else []
            if not names:
                names = virtual_paths.get(virtual, []) or [name for name in resources
                        if name.lower().endswith("/" + virtual)]
                if guid:
                    conflicting = [name for name in names if name in resource_guids]
                    if conflicting:
                        raise SystemExit(f"The local resource reference {{{guid}}}{virtual} conflicts with its "
                                         "current metadata GUID. Restore the registered resource or run fresh trials.")
            if len(names) > 1:
                raise SystemExit(f"The captured resource reference {{{guid}}}{virtual} is ambiguous; "
                                 "register unique resource GUIDs before tuning.")
            return names[0] if names else None

        if roots is None:
            _, trial = trials_prefab(self.config)
            model = resource_path(f"Assets/Vehicles/Boats/{self.manifest['boat']}/"
                                  f"{self.config['collision']['model']}.xob")
            production = resource_path(self.config["prefab"])
            if not production or not model:
                raise SystemExit("Runtime validation needs the boat's current prefab and compiled hull model.")
            roots = [trial, production, model]
        roots = list(roots)
        if not roots:
            raise SystemExit("Runtime validation needs the boat's current prefab and compiled hull roots.")
        pending = []
        for root in roots:
            name = Path(root).resolve().relative_to(self.source_root).as_posix()
            if name not in resources:
                raise SystemExit(f"{name} was not captured by the run. Run fresh trials before tuning.")
            pending.append(name)
        required = {name for name in captured if any("/scripts/" + module + "/" in "/" + name.lower()
                    for module in ("game", "gamelib")) and Path(name).suffix.lower() == ".c"}
        # Nobody's Sea selects templates and materials at runtime, so keep its full
        # captured runtime resource set instead of guessing which sea codes were used.
        pending += [name for name in resources if "/nobodyssea/" in "/" + name.lower()]
        visited = set()
        while pending:
            name = pending.pop()
            if name in visited:
                continue
            visited.add(name)
            required.add(name)
            path = resources[name]
            meta = path.with_name(path.name + ".meta")
            if meta.is_file() or name + ".meta" in captured:
                required.add(name + ".meta")
            for directory in path.parents:
                if directory in projects:
                    required.add(projects[directory])
                    break
            # Resource files can include references to physical materials.
            text = path.read_bytes().decode("utf-8", errors="replace") if path.is_file() else ""
            refs = list(RESOURCE_REF.findall(text))
            refs += [("", virtual) for virtual in BARE_RESOURCE_REF.findall(text)]
            for guid, virtual in refs:
                if Path(virtual).suffix.lower() not in RUNTIME_RESOURCES:
                    continue
                dependency = resolve(guid, virtual)
                if dependency:
                    pending.append(dependency)
        return [self.source_root / name for name in sorted(required)]

    def require_script_inventory(self):
        """New game scripts can change physics even while every old file still matches."""
        expected = {name.lower() for name in self.source_hashes if Path(name).suffix.lower() == ".c"
                    and any("/scripts/" + module + "/" in "/" + name.lower() for module in ("game", "gamelib"))}
        current = set()
        project_roots = {self.source_root / Path(name).parent for name in self.source_hashes
                         if Path(name).suffix.lower() == ".gproj"}
        for project in project_roots:
            for module in ("Game", "GameLib"):
                directory = project / "Scripts" / module
                if directory.is_dir():
                    current.update(path.relative_to(self.source_root).as_posix().lower()
                                   for path in directory.rglob("*") if path.is_file() and path.suffix.lower() == ".c")
        if current != expected:
            added, removed = sorted(current - expected), sorted(expected - current)
            details = ("added " + ", ".join(added) if added else "removed " + ", ".join(removed))
            raise SystemExit("The loaded Game/GameLib script inventory changed (" + details
                             + "). Run fresh trials before calibration or tune selection.")

    def require_runtime(self, roots=None):
        """Verify the engine and runtime resources that can affect this boat's trial."""
        if self.manifest.get("sourceRoot") != "repository":
            raise SystemExit("This run did not capture local sea dependencies. Run trials again before selecting a tune.")
        executable = self.manifest.get("engineExecutable")
        expected = self.manifest.get("engineSha256")
        if not isinstance(executable, str) or not executable or not isinstance(expected, str) \
                or not re.fullmatch(r"[0-9a-fA-F]{64}", expected):
            raise SystemExit("The run did not capture its engine executable and SHA256. "
                             "Run fresh trials with the current runner before calibration or tune selection.")
        executable = Path(executable)
        if not executable.is_absolute() or not executable.is_file():
            raise SystemExit("The captured engine executable is unavailable. Run fresh trials before tuning.")
        digest = hashlib.sha256()
        with executable.open("rb") as handle:
            for chunk in iter(lambda: handle.read(1024 * 1024), b""):
                digest.update(chunk)
        if digest.hexdigest() != expected.lower():
            raise SystemExit("The engine executable changed since the run. Run fresh trials before tuning.")
        self.require_script_inventory()
        self.require_sources(self.runtime_sources(roots))
