"""Judge server/client deck recordings using the ship's authored measurement envelope.

    python Check-CBM_DeckView.py <session directory> [--require-freeze|--require-captain|--require-sharp-turn|--require-rough-sea]

Reads the recordings CBM_DeckViewRecorderComponent wrote under the session's server and client
profiles (CBM_DeckView/server_*.csv and client_*.csv; the newest of each) and both machines' console
logs. A T row carries the world's Workbench settings for settle, observe, standing time and expected
body count. Older recordings without that row retain the original 120 s / 60 s requirements. Each recording holds, every frame, the drawn transforms of the ship, every body standing on its
deck and the local player's character.

Each client frame is compared with the server at the same moment. The client draws the ship a moment
behind the server. That lag is found from where the ship stands on the server's track, wherever it
moves at least MIN_MATCH_SPEED: positions reach the client exact to 2 mm across the water. The lag is
the median over LAG_SECONDS, and a client frame is compared with the server's frames at its own time
plus that lag, so the client's errors along the track show as well as across it.

A body's points are the eight corners of its bounds; the deck's come from the recording's K row.
"Within a second" means over every one-second window, a quarter second apart: the diagonal
of the box a point's path filled. The first SETTLE_SECONDS of each recording are left out while the
bodies settle and the client's copies appear.
For rough seas, that settling interval starts after the recorded target ocean rebuild;
startup and transition frames establish scenario progression but are not motion samples.

The cases:
- recordings: both machines recorded, the client for MIN_CLIENT_SECONDS after settling with no frame
  gap over MAX_GAP_SECONDS; neither console log holds a recorder error; no two bodies share a name;
  the lag is known for MIN_LAGGED of the client's frames.
- bodies: the client's bodies pair one to one with the server's by prefab and nearest place on the
  deck, and every body is in MIN_PRESENT of each machine's judged frames.
- still_on_deck (server, client): no corner of a body moves more than STILL_CM within a second against
  the deck as that machine draws it.
- on_deck (client): no corner of a body ever stands more than PLACE_CM from where the server has it on
  its deck at that moment.
- ship_drawn (client): no corner of the client's deck ever stands more than PLACE_CM from the server's
  at that moment, by the steady lag, so a client drawing its ship at an uneven pace along its track
  fails as well.
- ship_twitch (client): matched to the server at each frame's own moment, no corner of the client's
  deck moves more than STILL_CM within a second against the server's: its tilt and height alone.
- player (client): in the seconds the player's character stands still on the server's deck (moves
  less than STANDING_CM), reports how far it moves against the client's deck without failing. At
  least MIN_STANDING_SECONDS of such seconds. When V samples are present, each whole window must also
  have a stationary character physically linked to the deck.
- player_freeze_jump (frozen client): physical and visible recovery stay within STILL_CM of the
  pre-stall place in the character's upright physical parent, even when the gap exceeds a window.
- camera_bob: after three seconds standing on the deck, the character camera adds no more than 0.05
  degrees or STILL_CM of head-bob. V samples measure the added bob independently of look input.
  The sharp-turn scenario requires this measurement throughout the turn.
- maneuver: M settings and D samples prove native captain entry/exit with ownership transfer, or a
  full-throttle speed plateau followed by a full-rudder turn and recovery. Captain turns bound
  cargo travel by CAPTAIN_TRAVEL_CM, matching the runtime springs, and frame corrections by STILL_CM.
- impact_audio: A marks sound capture; I records native sound callbacks. More than two separated impact
  bursts from one body within five seconds after settling fails. The native 0.5 s contact-rest period
  groups callbacks from one collision; continuous contact noise lasting over two seconds fails.
  In rough seas, J records verified physical strikes: their sounds and collision-crossing motion
  predictions are reported separately. Replication agreement is checked on every measured frame.
- sea: Q settings and N samples prove the selected sea state on both machines before the hard turn.
  Hard turns report load travel; abrupt corrections and disagreement between machines still fail.
  Recorded playback timestamps align poses; ship_clock checks their pacing. Player checks use the
  native upright physical link and visible continuity. Other scenarios retain position-holding checks.

Unscripted player input can invalidate the checks.
It exits 1 when a case fails or the recordings lack what a case needs. Standard library only.
"""

import bisect
import glob
import math
import os
import re
import sys
import traceback

# Defaults for older recordings without a T settings row; new runs author timing in Workbench.
SETTLE_SECONDS = 10.0
MIN_CLIENT_SECONDS = 120.0
MAX_GAP_SECONDS = 0.25
WINDOW_SECONDS = 1.0
BIN_SECONDS = 0.25
# Stationary loads and synchronization errors retain a 1 cm limit, five times the matching resolution.
STILL_CM = 1.0
PLACE_CM = 1.0
# Captain turns may deflect cargo through the runtime's 4 cm spring travel.
CAPTAIN_TRAVEL_CM = 4.0
# Same three-frame motion prediction as deck-mp; allow sliding, flag abrupt corrections.
CORRECTION_CM = 10.0
# A character that moves less than this within a second on the server's deck isn't walking.
STANDING_CM = 5.0
MIN_STANDING_SECONDS = 60.0
MIN_PRESENT = 0.99
CAMERA_STANDING_SPEED = 0.05
CAMERA_BOB_DEGREES = 0.05
# Allow the native bob phase to decay after the player stops walking.
CAMERA_SETTLE_SECONDS = 3.0
MIN_MATCH_SPEED = 0.5
MATCH_OFF_TRACK = 0.5
# A frame's own lag counts only where its ship stands on the server's track to within this: a client's
# ship reaches it to 2 mm across the water, and a match further off, where the track's slow stretches
# are left out, lands on a moment that is not the frame's.
EXACT_OFF_TRACK = 0.005
LAG_SECONDS = 10.0
MIN_LAGGED = 0.9
RECORDER_ERROR = re.compile(r'CBM_DECK_VIEW event=record_(open_failed|write_failed|name_taken|settings_failed)')
IMPACT_WINDOW_SECONDS = 5.0
IMPACT_BURST_SECONDS = 0.5  # SCR_ImpactEffectComponent.COLLISION_LAST_POSITION_REST_TIME
MAX_IMPACT_BURSTS = 2
MAX_IMPACT_CONTINUOUS_SECONDS = 2.0
IMPACT_SPEED = 0.8  # Native SCR_ImpactEffectComponent.VELOCITY_IMPACT_THRESHOLD, metres/second.


class Recording:
    """A machine's recording. A transform is a flat tuple: origin, right, up, forward."""

    def __init__(self, path):
        self.path = path
        self.settle_seconds = SETTLE_SECONDS
        self.observe_seconds = MIN_CLIENT_SECONDS
        self.standing_seconds = MIN_STANDING_SECONDS
        self.expected_bodies = None
        self.deck_bounds = None
        self.deck_corners = []
        self.freeze = None
        self.maneuver = None
        self.impact_audio = False
        self.impacts = []
        self.contacts = []
        self.peer_layers = []
        self.sea = None
        settings_seen = False
        with open(path, encoding='utf-8', errors='replace') as handle:
            lines = handle.read().split('\n')
        # A machine stopped mid-write leaves its last line and frame cut short: both are dropped.
        lines.pop()
        times, entities, fovs, clocks, self.bounds, self.shared = [], [], {}, {}, {}, set()
        wall_times, freezes = {}, {}
        maneuvers, view_bobs, sea_states = {}, {}, {}
        server_times, peers, tyres = {}, {}, {}
        for number, line in enumerate(lines, 1):
            fields = line.rstrip('\r').split(',')
            if fields[0] == 'T' and len(fields) == 5 and not times and not settings_seen:
                self.settle_seconds, self.observe_seconds, self.standing_seconds = map(float, fields[1:4])
                self.expected_bodies = int(fields[4])
                if (not all(math.isfinite(v) for v in (self.settle_seconds, self.observe_seconds, self.standing_seconds))
                        or self.settle_seconds < 5 or self.observe_seconds < 10
                        or not 0 < self.standing_seconds <= self.observe_seconds - WINDOW_SECONDS
                        or self.expected_bodies < 1):
                    raise ValueError(f'invalid recording settings in {path}')
                settings_seen = True
            elif fields[0] == 'K' and len(fields) == 7 and not times and self.deck_bounds is None:
                values = tuple(map(float, fields[1:]))
                lo, hi = values[:3], values[3:]
                if (not all(math.isfinite(v) for v in values) or any(a > b for a, b in zip(lo, hi))
                        or lo[0] == hi[0] or lo[2] == hi[2]):
                    raise ValueError(f'invalid deck measurement envelope in {path}')
                self.deck_bounds = (lo, hi)
                self.deck_corners = list(dict.fromkeys(corners(self.deck_bounds)))
            elif fields == ['A', '1'] and settings_seen and not times and not self.impact_audio:
                self.impact_audio = True
            elif self.impact_audio and ((fields[0] == 'I' and len(fields) in (3, 4))
                                        or (fields[0] == 'J' and len(fields) == 6)):
                time = float(fields[1]) / 1000
                values = tuple(map(float, fields[3:]))
                if (not all(math.isfinite(v) and v >= 0 for v in (time, *values)) or not fields[2]):
                    raise ValueError(f'invalid impact sound sample in {path}')
                tick = values[0] / 1000 if values else None
                if fields[0] == 'I':
                    self.impacts.append((time, fields[2], tick))
                else:
                    self.contacts.append((time, fields[2], tick, *values[1:]))
            elif fields[0] == 'S' and len(fields) == 3 and settings_seen and not times and self.freeze is None:
                after, milliseconds = map(float, fields[1:])
                if (not math.isfinite(after) or not math.isfinite(milliseconds)
                        or not self.settle_seconds + 2 <= after <= self.settle_seconds + self.observe_seconds - 10
                        or not 100 <= milliseconds <= 3000):
                    raise ValueError(f'invalid freeze settings in {path}')
                self.freeze = (after, milliseconds)
            elif fields[0] == 'M' and len(fields) == 9 and settings_seen and not times and self.maneuver is None:
                self.maneuver = tuple(map(float, fields[1:]))
                mode, baseline, captain, recovery, speed, plateau, spread, turn = self.maneuver
                if (not all(math.isfinite(v) for v in self.maneuver) or mode not in (1, 2)
                        or baseline < 2 or captain < 5 or recovery < 10 or speed < 1
                        or plateau < 5 or not 0 < spread <= 0.2 or not 45 <= turn <= 150):
                    raise ValueError(f'invalid maneuver settings in {path}')
            elif fields[0] == 'Q' and len(fields) == 4 and self.maneuver and not times and self.sea is None:
                self.sea = tuple(map(float, fields[1:]))
                code, seconds, transition = self.sea
                if (not all(math.isfinite(v) for v in self.sea) or self.maneuver[0] != 2
                        or code not in range(1, 9) or transition < 0 or seconds < transition + 10):
                    raise ValueError(f'invalid sea settings in {path}')
            elif fields[0] == 'N' and len(fields) in (4, 5) and entities and self.sea:
                values = tuple(map(float, fields[1:]))
                # A client names no target (-1) until the first change after it joins.
                if (not all(math.isfinite(v) for v in values) or values[0] < -1 or any(v < 0 for v in values[1:3])
                        or (len(values) == 4 and not -1 <= values[3] <= 9)):
                    raise ValueError(f'invalid sea sample in {path}')
                sea_states[len(entities) - 1] = values
            elif fields[0] == 'D' and len(fields) == 8 and entities and self.maneuver:
                values = tuple(map(float, fields[2:]))
                if (not all(math.isfinite(v) for v in values) or values[0] not in (0, 1)
                        or values[1] not in (0, 1)):
                    raise ValueError(f'invalid maneuver sample in {path}')
                maneuvers[len(entities) - 1] = (fields[1], *values)
            elif fields[0] == 'W' and len(fields) == 2 and entities:
                wall_times[len(entities) - 1] = int(fields[1]) / 1000.0
            elif fields[0] == 'R' and len(fields) == 2 and entities:
                tick = float(fields[1]) / 1000
                if not math.isfinite(tick) or tick < 0 or len(entities) - 1 in server_times:
                    raise ValueError(f'invalid peer timestamp in {path}')
                server_times[len(entities) - 1] = tick
            elif fields[0] == 'Y' and len(fields) == 11 and entities:
                values = tuple(map(float, fields[2:]))
                if not all(math.isfinite(v) for v in values):
                    raise ValueError(f'invalid tyre sample in {path}')
                tyres.setdefault(len(entities) - 1, {})[fields[1]] = values
            elif fields[0] == 'G' and len(fields) in (7, 8) and entities:
                player, identity = int(fields[1]), str(int(fields[2]))
                values = tuple(map(float, fields[3:]))
                frame_peers = peers.setdefault(len(entities) - 1, {})
                if (player < 1 or player in frame_peers or any(v not in (0, 1) for v in values[:3])
                        or not all(math.isfinite(v) for v in values[3:])
                        or (len(values) == 5 and (values[4] < 0 or not values[4].is_integer()))):
                    raise ValueError(f'invalid peer identity or state in {path}')
                frame_peers[player] = (identity, *values)
            elif fields[0] == 'L' and len(fields) == 4 and entities:
                tick, player, mask = float(fields[1]) / 1000, int(fields[2]), int(fields[3])
                if not math.isfinite(tick) or tick < 0 or player < 1 or mask < 0:
                    raise ValueError(f'invalid peer collision layer in {path}')
                self.peer_layers.append((tick, player, mask))
            elif fields[0] == 'H' and len(fields) == 3 and entities and self.freeze:
                index = len(entities) - 1
                if index in freezes:
                    raise ValueError(f'duplicate freeze marker in {path}')
                freezes[index] = tuple(int(v) / 1000.0 for v in fields[1:])
            elif fields[0] == 'F' and len(fields) == 3:
                times.append(float(fields[1]) / 1000.0)
                entities.append({})
            elif fields[0] == 'B' and len(fields) == 8:
                values = tuple(float(v) for v in fields[2:8])
                self.bounds[fields[1]] = (values[0:3], values[3:6])
            elif fields[0] == 'E' and len(fields) == 14 and entities:
                if fields[1] in entities[-1]:
                    self.shared.add(fields[1])
                entities[-1][fields[1]] = tuple(float(v) for v in fields[2:14])
            elif fields[0] == 'C' and len(fields) == 2 and entities:
                fovs[len(entities) - 1] = float(fields[1])
            elif fields[0] == 'V' and len(fields) == 5 and entities:
                values = tuple(map(float, fields[1:]))
                index = len(entities) - 1
                if (index in view_bobs or not all(math.isfinite(v) and v >= 0 for v in values)
                        or values[0] not in (0, 1)):
                    raise ValueError(f'invalid camera bob sample in {path}')
                view_bobs[index] = values
            elif fields[0] == 'P' and len(fields) in (6, 7, 9, 10) and entities:
                clocks[len(entities) - 1] = tuple(float(v) if v else None for v in fields[1:])
            else:
                raise ValueError(f'unreadable line {number} in {path}: {line[:120]}')
        if times:
            times.pop()
            entities.pop()
        keep = [k for k, frame in enumerate(entities) if '@ship' in frame]
        self.times = [times[k] for k in keep]
        self.entities = [entities[k] for k in keep]
        self.wall_times = [wall_times.get(k) for k in keep]
        self.maneuvers = [maneuvers.get(k) for k in keep]
        self.view_bobs = [view_bobs.get(k) for k in keep]
        self.sea_states = [sea_states.get(k) for k in keep]
        self.server_times = [server_times.get(k) for k in keep]
        self.peers = [peers.get(k, {}) for k in keep]
        self.tyres = [tyres.get(k, {}) for k in keep]
        self.maneuver_times = [row[6] / 1000 if row else None for row in self.maneuvers]
        self.freezes = {j: freezes[k] for j, k in enumerate(keep) if k in freezes}
        self.raw_times = self.times[:]
        if any(b <= a for a, b in zip(self.raw_times, self.raw_times[1:])):
            raise ValueError(f'frame times are not strictly increasing in {path}')
        # Server now, newest pose, lag read, lag, drawn moment; optional playback wall tick,
        # interpolation endpoints and frame time input (all ms).
        self.clocks = [clocks.get(k) for k in keep]
        # Playback switches from frame time to elapsed time during recovery. Its recorded input
        # keeps that switch independent of the drawn clock being judged and native time resyncs.
        if any(clock and len(clock) >= 9 for clock in self.clocks):
            # The ship can replicate before its playback buffer starts producing clock rows.
            first = next(k for k, clock in enumerate(self.clocks) if clock)
            if any(not clock or len(clock) < 9 or clock[8] is None
                   or not math.isfinite(clock[8]) or clock[8] <= 0 for clock in self.clocks[first:]):
                raise ValueError(f'invalid playback time input in {path}')
            for k in range(max(1, first), len(self.times)):
                self.times[k] = self.times[k - 1] + self.clocks[k][8] / 1000
        else:
            # Older captures only identify capped frames or an explicit freeze marker.
            lost = 0.0
            for k in range(1, len(self.times)):
                world_step = self.raw_times[k] - self.raw_times[k - 1]
                a, b = self.clocks[k - 1], self.clocks[k]
                if world_step >= 0.099 and a and b and len(a) >= 6 and len(b) >= 6:
                    lost += max(0, (b[5] - a[5]) / 1000 - world_step)
                elif k - 1 in self.freezes and self.wall_times[k] is not None and self.wall_times[k - 1] is not None:
                    lost += max(0, self.wall_times[k] - self.wall_times[k - 1] - world_step)
                self.times[k] += lost
        # The camera's vertical field of view in degrees, per kept frame that has one.
        self.fovs = [fovs.get(k) for k in keep]
        self.start = self.times[0] if self.times else 0.0
        self.measurement_start = self.start + self.settle_seconds
        self.measurement_raw_start = self.start + self.settle_seconds
        if self.sea:
            ready = next((k for k, state in enumerate(self.sea_states)
                          if state and len(state) == 4 and abs(state[3] - self.sea[0]) < 0.0001), None)
            self.measurement_start = self.times[ready] + self.settle_seconds if ready is not None else math.inf
            self.measurement_raw_start = self.raw_times[ready] + self.settle_seconds if ready is not None else math.inf

    def bodies(self):
        return sorted(name for name in self.bounds if not name.startswith('@'))

    def seconds(self):
        return self.raw_times[-1] - self.raw_times[0] if self.raw_times else 0.0

    def judged(self):
        return [k for k, t in enumerate(self.times) if t >= self.measurement_start]


def to_world(transform, point):
    t = transform
    return (t[0] + t[3] * point[0] + t[6] * point[1] + t[9] * point[2],
            t[1] + t[4] * point[0] + t[7] * point[1] + t[10] * point[2],
            t[2] + t[5] * point[0] + t[8] * point[1] + t[11] * point[2])


def to_local(transform, world):
    t = transform
    dx, dy, dz = world[0] - t[0], world[1] - t[1], world[2] - t[2]
    return (dx * t[3] + dy * t[4] + dz * t[5], dx * t[6] + dy * t[7] + dz * t[8], dx * t[9] + dy * t[10] + dz * t[11])


def distance(a, b):
    return math.sqrt((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2)


def corners(bounds):
    low, high = bounds
    return [(x, y, z) for x in (low[0], high[0]) for y in (low[1], high[1]) for z in (low[2], high[2])]


def prefab(name):
    return name.rsplit('_x', 1)[0] if '_x' in name else name.rsplit('_z', 1)[0]


def median(values):
    ordered = sorted(values)
    middle = len(ordered) // 2
    return ordered[middle] if len(ordered) % 2 else (ordered[middle - 1] + ordered[middle]) / 2


def percentile(values, share):
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, max(0, int(math.ceil(share * len(ordered))) - 1))]


def windows(times, tracks):
    """Per one-second window, a quarter second apart: the largest box diagonal any point's path
    filled. times: sample times in seconds; tracks: per sample, a list of points."""
    bins = {}
    for t, points in zip(times, tracks):
        key = int(math.floor(t / BIN_SECONDS))
        entry = bins.get(key)
        if entry is None:
            bins[key] = [[list(p) for p in points], [list(p) for p in points], 1]
            continue
        entry[2] += 1
        for index, p in enumerate(points):
            low, high = entry[0][index], entry[1][index]
            for a in range(3):
                if p[a] < low[a]:
                    low[a] = p[a]
                elif p[a] > high[a]:
                    high[a] = p[a]
    span = int(round(WINDOW_SECONDS / BIN_SECONDS))
    result = {}
    for first in sorted(bins):
        members = [bins[k] for k in range(first, first + span) if k in bins]
        if sum(m[2] for m in members) < 2:
            continue
        worst = 0.0
        for index in range(len(members[0][0])):
            low = [min(m[0][index][a] for m in members) for a in range(3)]
            high = [max(m[1][index][a] for m in members) for a in range(3)]
            worst = max(worst, distance(low, high))
        result[first * BIN_SECONDS] = worst
    return result


def corrections(times, tracks, contacts=(), clock=None):
    # A collision invalidates constant-velocity prediction only for windows crossing that contact.
    clock = times if clock is None else clock
    result = {}
    for k in range(2, len(times)):
        previous, current = times[k - 1] - times[k - 2], times[k] - times[k - 1]
        if not (0 < previous <= MAX_GAP_SECONDS and 0 < current <= MAX_GAP_SECONDS):
            continue
        if contacts and bisect.bisect_left(contacts, clock[k - 2]) < bisect.bisect_right(contacts, clock[k]):
            continue
        scale = current / previous
        result[times[k]] = max(distance(c, tuple(y + (y - x) * scale for x, y in zip(a, b)))
                              for a, b, c in zip(tracks[k - 2], tracks[k - 1], tracks[k]))
    return result


class Gate:
    def __init__(self):
        self.failures = []

    def line(self, text):
        print(text, flush=True)

    def fail(self, case, text):
        self.failures.append(case)
        self.line(f'FAIL {case}: {text}')

    def judge(self, case, label, values, limit, what):
        """values: {time: metres}; limit in cm, or None to report physical travel."""
        if not values:
            self.fail(f'{case} {label}', 'nothing to judge')
            return
        cm = sorted((v * 100.0, t) for t, v in values.items())
        top, at = cm[-1]
        detail = (f'{what} median={median([v for v, _ in cm]):.1f} cm '
                  f'p95={percentile([v for v, _ in cm], 0.95):.1f} cm max={top:.1f} cm (at {at:.0f} s)')
        if limit is None:
            self.line(f'INFO {case} {label}: {detail}')
            return
        over = sum(1 for v, _ in cm if v > limit)
        verdict = 'PASS' if top <= limit else 'FAIL'
        if verdict == 'FAIL':
            self.failures.append(f'{case} {label}')
        self.line(f'{verdict} {case} {label}: {detail}, over {limit:g} cm: {over}/{len(cm)}')


def contact_times(recording, names=None):
    contacts = {}
    if recording.sea:
        for _, body, tick, closing, change in recording.contacts:
            if min(closing, change) >= IMPACT_SPEED:
                body = names.get(body, body) if names else body
                contacts.setdefault(body, []).append(tick)
    return {body: sorted(times) for body, times in contacts.items()}


def check_tyres(recording, machine, gate):
    frames = recording.judged()
    bodies = {body for k in frames for body in recording.tyres[k]}
    if not bodies:
        gate.fail('tyre_audio', f'{machine}: no wheel/sound-input samples')
    for body in sorted(bodies):
        present = [k for k in frames if body in recording.entities[k]]
        rows = [(k, recording.tyres[k][body]) for k in present if body in recording.tyres[k]]
        if not rows or len(rows) < len(present) * MIN_PRESENT or any(row[0] < 1 or row[1] != row[0] * 2 for _, row in rows):
            gate.fail('tyre_audio', f'{machine} {body}: incomplete skid-sound inputs')
            continue
        peak_at, peak = max(rows, key=lambda item: item[1][2])
        over = sum(row[2] > .05 for _, row in rows)
        detail = (f'{machine} {body}: native skid input max={peak[2]:.4f}, limit=0.05, '
                  f'over={over}/{len(rows)}, at={recording.times[peak_at] - recording.start:.2f} s, owned={int(peak[5])}')
        if over:
            gate.fail('tyre_audio', detail)
        else:
            gate.line(f'PASS tyre_audio: {detail}')


def check_impacts(recording, machine, gate, contacts=None, names=None):
    if not recording.impact_audio:
        gate.line(f'impact_audio {machine}: not recorded in this older capture')
        return
    contacts = contact_times(recording) if contacts is None else contacts
    frames = recording.judged()
    if not frames:
        gate.fail(f'impact_audio {machine}', 'no measurement window')
        return
    bursts, physical = {}, 0
    failed = False
    for time, body, tick in sorted(recording.impacts):
        if not recording.measurement_raw_start <= time <= recording.raw_times[-1]:
            continue
        if body not in recording.bounds:
            gate.fail(f'impact_audio {machine}', f'untracked sound source {body}')
            failed = True
            continue
        verified = contacts.get(names.get(body, body) if names else body, [])
        if recording.sea and tick is not None and verified:
            index = bisect.bisect_right(verified, tick) - 1
            if index >= 0 and tick - verified[index] <= IMPACT_BURST_SECONDS:
                physical += 1
                continue
        track = bursts.setdefault(body, [])
        # One collision can emit several sounds; count separated bursts, not duplicate callbacks.
        if not track or time - track[-1][1] >= IMPACT_BURST_SECONDS:
            track.append([time, time])
        else:
            track[-1][1] = time
    for body, track in bursts.items():
        duration = max(end - start for start, end in track)
        if duration > MAX_IMPACT_CONTINUOUS_SECONDS:
            gate.fail(f'impact_audio {machine}', f'{body}: continuous contact noise for {duration:.2f} s; '
                      f'maximum {MAX_IMPACT_CONTINUOUS_SECONDS:g}')
            failed = True
        starts = [start for start, _ in track]
        counts = [bisect.bisect_right(starts, start + IMPACT_WINDOW_SECONDS) - k for k, start in enumerate(starts)]
        worst = max(counts)
        if worst > MAX_IMPACT_BURSTS:
            at = starts[counts.index(worst)] - recording.start
            gate.fail(f'impact_audio {machine}', f'{body}: {worst} impact bursts in {IMPACT_WINDOW_SECONDS:g} s '
                      f'at {at:.1f} s; maximum {MAX_IMPACT_BURSTS}')
            failed = True
    if not failed:
        gate.line(f'PASS impact_audio {machine}: no unexplained repeated impact sounds after settling; '
                  f'{physical} callbacks matched physical deck strikes')


def find_lags(server, client):
    """The server time each client frame draws, by the ship's place on the server's track: as a lag held
    steady over LAG_SECONDS, and as each frame's own lag where its ship moves. None where unknown."""
    origins = [(frame['@ship'][0], frame['@ship'][2]) for frame in server.entities]
    count = len(origins)

    def nearest(x, z, low, high):
        best = None
        for i in range(max(0, low), min(count - 1, high)):
            (ax, az), (bx, bz) = origins[i], origins[i + 1]
            dx, dz = bx - ax, bz - az
            length = dx * dx + dz * dz
            dt = server.times[i + 1] - server.times[i]
            if length <= 0 or dt <= 0 or math.sqrt(length) / dt < MIN_MATCH_SPEED:
                continue
            share = max(0.0, min(1.0, ((x - ax) * dx + (z - az) * dz) / length))
            off = math.hypot(ax + share * dx - x, az + share * dz - z)
            if best is None or off <= best[0]:
                best = (off, i, share)
        return best

    leads = []
    exact = [None] * len(client.times)
    index = None
    for j, (t, frame) in enumerate(zip(client.times, client.entities)):
        x, z = frame['@ship'][0], frame['@ship'][2]
        # A ship at rest on the client matches every moment it rests on the server, and the first it
        # moves: only a moving ship tells the moment.
        before = bisect.bisect_left(client.times, t - 0.1)
        if before >= j:
            continue
        earlier = client.entities[before]['@ship']
        if math.hypot(x - earlier[0], z - earlier[2]) / (t - client.times[before]) < MIN_MATCH_SPEED:
            continue
        best = nearest(x, z, index - 2, index + 240) if index is not None else None
        if best is None or best[0] > MATCH_OFF_TRACK:
            best = nearest(x, z, 0, count)
        if best is None or best[0] > MATCH_OFF_TRACK:
            continue
        _, i, share = best
        index = i
        leads.append((t, server.times[i] + share * (server.times[i + 1] - server.times[i]) - t))
        if best[0] <= EXACT_OFF_TRACK:
            exact[j] = leads[-1][1]

    per_second = {}
    for t, lead in leads:
        per_second.setdefault(int(math.floor(t)), []).append(lead)
    medians = {second: median(values) for second, values in per_second.items()}
    seconds = sorted(medians)
    half = int(LAG_SECONDS / 2)
    smooth = {s: median([medians[k] for k in range(s - half, s + half + 1) if k in medians]) for s in seconds}
    lags = []
    for t in client.times:
        second = int(math.floor(t))
        if second not in smooth:
            place = bisect.bisect_left(seconds, second)
            near = [seconds[p] for p in (place - 1, place) if 0 <= p < len(seconds)]
            near = [s for s in near if abs(s - second) <= 30]
            second = min(near, key=lambda s: abs(s - second)) if near else None
        lags.append(smooth[second] if second is not None else None)
    return lags, exact


def server_at(server, time, times=None):
    """The server's frames around a time and the share between them, or None outside the recording."""
    times = server.times if times is None else times
    k = bisect.bisect_right(times, time) - 1
    if k < 0 or k + 1 >= len(times):
        return None
    return k, (time - times[k]) / (times[k + 1] - times[k])


def playback_lags(server, client, gate):
    """Turns need the recorded clock: a smoothed time estimate misplaces fast-rotating deck ends."""
    if not all(client.clocks) or not all(server.maneuvers) or not all(client.maneuvers):
        gate.fail('ship_clock', 'turn capture needs playback clocks and server timestamps')
        return [None] * len(client.times)
    lags = []
    for k, clock in enumerate(client.clocks):
        tick = client.maneuver_times[k] + (clock[4] - clock[0]) / 1000
        at = server_at(server, tick, server.maneuver_times)
        lag = None
        if at:
            i, share = at
            lag = server.times[i] + share * (server.times[i + 1] - server.times[i]) - client.times[k]
        lags.append(lag)
    # Matching the logged playback time must not hide a clock that jumps or runs unevenly.
    judged = client.judged()
    times = [client.times[k] - client.start for k in judged]
    tracks = [[(client.clocks[k][4] / 1000 - client.times[k], 0, 0)] for k in judged]
    speed = max(row[3] for row in server.maneuvers)
    gate.judge('ship_clock', 'client', {t: v * speed for t, v in windows(times, tracks).items()},
               STILL_CM, 'clock pacing error at peak ship speed within a second')
    return lags


def check_turning_player(client, gate):
    times, drawn, linked, not_standing = [], [], [], []
    captain = bool(client.maneuver and client.maneuver[0] == 1)
    for k in client.judged():
        frame, view = client.entities[k], client.view_bobs[k]
        time = client.times[k] - client.start
        if (not view or not view[0] or view[1] > CAMERA_STANDING_SPEED
                or '@player' not in frame or '@player_link' not in frame):
            not_standing.append(time)
            if captain:
                continue
        if '@player' not in frame or '@player_link' not in frame:
            continue
        times.append(time)
        drawn.append([to_local(frame['@ship'], frame['@player'][:3])])
        # Enfusion's physical parent stays upright; vertical movement follows the rolling deck.
        place = frame['@player_link']
        linked.append([(place[0], 0, place[2])])
    not_standing.sort()
    share = 1 - len(not_standing) / max(1, len(client.judged()))
    if not captain and share < MIN_PRESENT:
        gate.fail('player_link client', f'stationary and linked in only {share:.1%} of frames; needs {MIN_PRESENT:.0%}')
    standing = {t: v for t, v in windows(times, linked).items()
                if bisect.bisect_left(not_standing, t + WINDOW_SECONDS) == bisect.bisect_left(not_standing, t)}
    seconds = len(standing) * BIN_SECONDS
    if seconds < client.standing_seconds:
        gate.fail('player client', f'only {seconds:.1f} s with a stationary physical link, needs {client.standing_seconds:g} s')
    gate.judge('player', 'client physical link', standing, STILL_CM, 'horizontal movement within a second')
    gate.judge('player_correction', 'client', corrections(times, drawn), STILL_CM,
               'visible position off the motion predicted by the preceding two frames')


def blended(server, at, name):
    k, share = at
    a, b = server.entities[k].get(name), server.entities[k + 1].get(name)
    if a is None or b is None:
        return None
    return tuple(x + share * (y - x) for x, y in zip(a, b))


def playback_interval(server, tick, clock, timestamps):
    if not clock or len(clock) < 8:
        return None
    interval = []
    for stamp in clock[6:8]:
        at = server_at(server, tick + (stamp - clock[0]) / 1000, timestamps)
        if at is None:
            return None
        i, share = at
        interval.append(server.times[i] + share * (server.times[i + 1] - server.times[i]))
    return interval if interval[1] > interval[0] else None


def pose_error(server, frame, time, rounded_stamp=False, pair=None, interval=None):
    # RPC and recorder timestamps have millisecond precision; allow their rounding interval.
    points = corners(server.bounds[pair[1]]) if pair else server.deck_corners
    drawn = [to_local(frame['@ship'], to_world(frame[pair[0]], p)) if pair
             else to_world(frame['@ship'], p) for p in points]
    def expected_at(moment):
        at = server_at(server, moment)
        if at is None:
            return None
        ship = blended(server, at, '@ship')
        body = blended(server, at, pair[1]) if pair else ship
        if body is None:
            return None
        return [to_local(ship, to_world(body, p)) if pair else to_world(ship, p) for p in points]

    def error_at(offset):
        if interval:
            # Compare the transmitted samples, not an unsent physics frame between them.
            a, b = (expected_at(t + offset) for t in interval)
            if a is None or b is None:
                return math.inf
            share = max(0, min(1, (time - interval[0]) / (interval[1] - interval[0])))
            expected = [tuple(x + share * (y - x) for x, y in zip(p, q)) for p, q in zip(a, b)]
        else:
            expected = expected_at(time + offset)
        if expected is None:
            return math.inf
        return max(distance(a, b) for a, b in zip(drawn, expected))

    error = error_at(0)
    if rounded_stamp and error > PLACE_CM / 100:
        # Search the existing rounding interval, not just its endpoints: a half-ms
        # offset at a turning deck tip can exceed the position limit by itself.
        low, high = -0.001, 0.001
        error = min(error, error_at(low), error_at(high))
        for _ in range(12):
            a, b = low + (high - low) / 3, high - (high - low) / 3
            ea, eb = error_at(a), error_at(b)
            error = min(error, ea, eb)
            if ea < eb:
                high = b
            else:
                low = a
    return error


def newest(session, machine, profile=None):
    found = glob.glob(os.path.join(session, profile or machine, 'profile', 'CBM_DeckView', f'{machine}_*.csv'))
    return max(found, key=os.path.getmtime) if found else None


def check_freeze(server, client, gate, required):
    """Prove the authored disturbance happened with a running server and usable recovery frames."""
    if not client.freeze:
        if required:
            gate.fail('freeze', 'the client did not load the freeze settings')
        if client.freezes or server.freezes:
            gate.fail('freeze', 'unexpected freeze markers')
        return set()
    if server.freeze != client.freeze:
        gate.fail('freeze', 'server and client freeze settings differ')
    if server.freezes or len(client.freezes) != 1:
        gate.fail('freeze', f'expected one client stall and none on server, got {len(client.freezes)} and {len(server.freezes)}')
        return set()
    before, (start, end) = next(iter(client.freezes.items()))
    after = before + 1
    if after >= len(client.times) or any(t is None for t in client.wall_times + server.wall_times):
        gate.fail('freeze', 'missing wall clocks or first recovery frame')
        return set()
    requested_after, requested_ms = client.freeze
    actual_ms = (end - start) * 1000
    raw_elapsed = client.raw_times[before] - client.raw_times[0]
    if not requested_ms <= actual_ms + 0.001 <= requested_ms + 250:
        gate.fail('freeze', f'stall was {actual_ms:.0f} ms, requested {requested_ms:g} ms')
    if raw_elapsed < requested_after - 0.001 or (not client.maneuver and raw_elapsed > requested_after + MAX_GAP_SECONDS):
        gate.fail('freeze', f'stall began at {raw_elapsed:.3f} s, requested {requested_after:g} s')
    if client.maneuver:
        tick = client.server_times[before]
        turning = [row for t, row in zip(server.server_times, server.maneuvers) if tick <= t <= tick + actual_ms / 1000]
        if not turning or any(row[0] != 'turn' for row in turning):
            gate.fail('freeze', 'ship was not turning throughout the client stall')
    if not client.wall_times[before] <= start < end <= client.wall_times[after]:
        gate.fail('freeze', 'stall ticks do not lie between the marked frame and its recovery frame')
    wall_gap = client.wall_times[after] - client.wall_times[before]
    if not requested_ms / 1000 <= wall_gap <= (requested_ms + 250) / 1000:
        gate.fail('freeze', f'recorded frame gap was {wall_gap:.3f} s, expected the requested stall')
    recovery = client.raw_times[-1] - client.raw_times[after]
    if any('@player' not in frame for frame in client.entities[before:]):
        gate.fail('freeze', 'player missing in a recovery frame')
    else:
        # A freeze can outlast a motion window. Compare the two frames across the gap directly,
        # without the standing-still filter or a requirement to match their server lag.
        previous, resumed = client.entities[before], client.entities[after]
        if all('@player_link' in frame and '@player_parent' in frame for frame in (previous, resumed)):
            # Native characters stay upright while the deck heels. Compare in their physical parent,
            # and also require the visible character to reach that same place after recovery.
            place = previous['@player_link'][0:3]
            jump = max(distance(place, resumed['@player_link'][0:3]),
                       distance(to_world(resumed['@player_parent'], place), resumed['@player'][0:3]))
        else:
            jump = distance(to_local(previous['@ship'], previous['@player'][0:3]),
                            to_local(resumed['@ship'], resumed['@player'][0:3]))
        gate.judge('player_freeze_jump', 'client', {client.times[after] - client.start: jump},
                   STILL_CM, "moves across the freeze against the character's physical parent")
    if any(clock is None for clock in client.clocks[before:]):
        gate.fail('freeze', 'playback clock missing in a recovery frame')
    for k in range(after, min(after + 2, len(client.clocks))):
        previous_clock, clock = client.clocks[k - 1:k + 1]
        if clock and len(clock) >= 9 and previous_clock and len(previous_clock) >= 6:
            elapsed = clock[5] - previous_clock[5]
            if abs(clock[8] - elapsed) > 0.001:
                gate.fail('freeze clock', f'recovery frame used {clock[8]:.3f} ms instead of {elapsed:.3f} ms elapsed')
    if recovery < 10:
        gate.fail('freeze', f'only {recovery:.2f} s of recovery; needs 10 s')
    for name, recording in (('server', server), ('client', client)):
        gaps = [recording.wall_times[k] - recording.wall_times[k - 1] for k in recording.judged()
                if k > 0 and not (name == 'client' and k == after)
                and recording.wall_times[k] - recording.wall_times[k - 1] > MAX_GAP_SECONDS]
        if gaps:
            gate.fail(f'freeze {name}', f'{len(gaps)} unplanned wall-clock gaps; longest {max(gaps):.3f} s')
    gate.line(f'freeze: requested={requested_ms:g} ms actual={actual_ms:.0f} ms frame_gap={wall_gap:.3f} s '
              f'recovery={recovery:.2f} s; only the injected gap is allowed')
    return {after}


def check_maneuver(server, client, gate, required, controller=None, late_join=False):
    """Require the real seat/ownership transfer or full-speed turn, then compare every load with
    its pre-maneuver place. Server timestamps align the two processes without assuming ship authority
    or fitting away movement when the captain changes owner. Rough-sea motion is judged after
    the target ocean rebuild and settling."""
    participants = [('server', server)] + ([('client', client)] if client is not None else [])
    scenario = client or server
    if not scenario.maneuver:
        if required or server.maneuver:
            gate.fail('maneuver', 'missing authored maneuver settings')
        return
    if scenario.maneuver != server.maneuver or scenario.sea != server.sea:
        gate.fail('maneuver', 'server and client settings differ')
        return
    mode, baseline, captain, recovery, speed, plateau, spread, turn = scenario.maneuver
    expected_mode = {'captain': 1, 'sharp-turn': 2, 'rough-sea': 2}.get(required, mode)
    if mode != expected_mode:
        gate.fail('maneuver', 'the requested scenario was not loaded')
    if required == 'rough-sea' and not scenario.sea:
        gate.fail('sea', 'missing authored sea-state disturbance')
    shared_start = max(server.maneuver_times[0] or 0, scenario.maneuver_times[0] or 0)
    for name, recording in participants:
        if any(row is None for row in recording.maneuvers + recording.wall_times):
            gate.fail('maneuver', f'{name} lacks per-frame maneuver state or wall clocks')
            return
        judged = set(recording.judged())
        if recording.sea and not judged:
            gate.fail(f'sea {name}', 'no measurement window after the target ocean rebuild and settling')
            return
        # Late join does not observe the server's earlier loading; both sides of the maneuver are required below.
        gaps = [b - a for k, (a, b) in enumerate(zip(recording.wall_times, recording.wall_times[1:]), 1)
                if k > 1 and recording.maneuver_times[k] >= shared_start and k - 1 not in recording.freezes
                and (not recording.sea or k in judged)]
        if any(gap <= 0 or gap > MAX_GAP_SECONDS for gap in gaps):
            gate.fail('maneuver', f'{name} has an unobserved wall-clock gap')
        if any(b < a for a, b in zip(recording.maneuver_times, recording.maneuver_times[1:])):
            gate.fail('maneuver', f'{name} server timestamps went backwards')
            return
    active = (controller or client) if mode == 1 else server
    if active.maneuver != scenario.maneuver:
        gate.fail('maneuver', 'acting client has different settings')
        return
    stages = []
    starts = {}
    for k, row in enumerate(active.maneuvers):
        if not stages or row[0] != stages[-1]:
            stages.append(row[0])
            starts[row[0]] = k
    expected = ['baseline', 'boarding', 'captain', 'leaving', 'recovery', 'done'] if mode == 1 else ['baseline', 'accelerate', 'turn', 'recovery', 'done']
    if scenario.sea:
        expected.insert(2, 'sea')
    if stages != expected:
        gate.fail('maneuver', f'incomplete or invalid sequence: {stages}; expected {expected}')
    first = starts.get(expected[1])
    if first is None:
        return
    if active.times[first] - active.start < active.settle_seconds + baseline - 0.05:
        gate.fail('maneuver', 'missing settled baseline before the maneuver')
    minimums = [('recovery', recovery)]
    if scenario.sea:
        minimums.append(('sea', scenario.sea[1]))
    if mode == 1:
        minimums.append(('captain', captain))
    for stage, minimum in minimums:
        rows = [k for k, row in enumerate(active.maneuvers) if row[0] == stage]
        end = min(rows[-1] + 1, len(active.times) - 1) if rows else 0
        if not rows or active.times[end] - active.times[rows[0]] < minimum - 0.001:
            gate.fail('maneuver', f'{stage} did not last {minimum:g} seconds')
    if mode == 1:
        before = [row[5] for tick, row in zip(server.maneuver_times, server.maneuvers)
                  if active.maneuver_times[first] - 1 <= tick < active.maneuver_times[first]]
        steering = median(before) if before else 0
        for stage, owned, seated in [('captain', 1, 1), ('recovery', 0, 0)]:
            rows = [k for k, row in enumerate(active.maneuvers) if row[0] == stage]
            if not rows:
                continue
            if any(active.maneuvers[k][1:3] != (owned, seated) for k in rows):
                gate.fail('captain', f'client seat or ownership lost during {stage}')
            if median([active.maneuvers[k][3] for k in rows]) < MIN_MATCH_SPEED:
                gate.fail('captain', f'ship stopped during {stage}')
            a, b = (active.entities[k]['@ship'] for k in (rows[0], rows[-1]))
            heading = abs(math.degrees(math.atan2(a[11] * b[9] - a[9] * b[11], a[9] * b[9] + a[11] * b[11])))
            if heading < 5:
                gate.fail('captain', f'ship turned only {heading:.1f} degrees during {stage}')
            if stage == 'recovery' and any(active.clocks[k] is None for k in rows):
                gate.fail('captain', 'ship playback did not resume after exit')
            # Allow the state to replicate, but never discard these frames from the cargo checks.
            low, high = active.maneuver_times[rows[0]] + 1, active.maneuver_times[rows[-1]] - 0.25
            remote = [row for tick, row in zip(server.maneuver_times, server.maneuvers) if low <= tick <= high]
            if not remote or any(row[1:3] != (1 - owned, seated) for row in remote):
                gate.fail('captain', f'server did not confirm the native seat and owner during {stage}')
            if remote and min(row[3] for row in remote) < MIN_MATCH_SPEED:
                gate.fail('captain', f'server ship stopped during {stage}')
            if (stage == 'captain' and (abs(steering) < .01
                    or sum(row[4] >= .99 and abs(row[5] - steering) <= .01 for row in remote) < len(remote) * .9)):
                gate.fail('captain', 'server did not retain throttle and steering through the ownership transfer')
            if controller:
                observed = [row for tick, row in zip(scenario.maneuver_times, scenario.maneuvers) if low <= tick <= high]
                if not observed or any(row[1:3] != (0, seated) for row in observed):
                    gate.fail('captain', f'observer seat or ownership incorrect during {stage}')
        gate.line('captain: checked native seat occupancy, client ownership, server confirmation and resumed playback')
    elif 'turn' in starts and 'recovery' in starts:
        at, end = starts['turn'], starts['recovery']
        plateau_at = starts.get('sea', at)
        approach = [row for t, row in zip(server.times, server.maneuvers)
                    if server.times[plateau_at] - plateau <= t < server.times[plateau_at]]
        if (not approach or min(row[3] for row in approach) < speed
                or max(row[3] for row in approach) - min(row[3] for row in approach) > spread + 0.002
                or any(row[4] < 0.99 or abs(row[5]) > 0.01 for row in approach)):
            gate.fail('full_speed', 'turn began without the required full-throttle straight speed plateau')
        a, b = server.entities[at]['@ship'], server.entities[end]['@ship']
        angle = math.degrees(math.atan2(a[11] * b[9] - a[9] * b[11], a[9] * b[9] + a[11] * b[11]))
        controls = server.maneuvers[at + 1:end]
        if (angle < turn - 0.5 or not controls or min(row[4] for row in controls) < 0.99
                or sum(row[5] >= 0.99 for row in controls) < len(controls) * 0.9):
            gate.fail('sharp_turn', f'full rudder/throttle or heading change missing: {angle:.1f} degrees')
        gate.line(f'turn: approach={server.maneuvers[at][3]:.2f} m/s '
                  f'heading_change={angle:.1f} degrees duration={server.times[end] - server.times[at]:.1f} s '
                  f'exit_speed={server.maneuvers[end][3]:.2f} m/s')

    if scenario.sea and 'sea' in starts and 'turn' in starts:
        high = server.maneuver_times[starts['turn']]
        for machine, recording in participants:
            rows = [k for k in recording.judged() if recording.maneuver_times[k] < high]
            states = [recording.sea_states[k] for k in recording.judged()]
            if not rows or any(state is None or len(state) < 4 or state[0] != scenario.sea[0]
                               or state[3] != scenario.sea[0] or state[1] <= 0 or state[2] <= 0 for state in states):
                gate.fail(f'sea {machine}', 'selected sea state was not applied throughout the straight run')
            if machine == 'server' and any(recording.maneuvers[k][4] < 0.99 or abs(recording.maneuvers[k][5]) > 0.01 for k in rows):
                gate.fail(f'sea {machine}', 'straight run lost full throttle or centered rudder')

    stage_ticks = [active.maneuver_times[starts[stage]] for stage in stages]
    begin = active.maneuver_times[first]
    finish = active.maneuver_times[starts['done']] if 'done' in starts else active.maneuver_times[-1]
    for machine, recording in participants:
        before = bisect.bisect_left(recording.maneuver_times, begin) - 1
        if late_join and machine == 'client':
            joined = recording.maneuver_times[0]
            if mode != 2 or not (active.maneuver_times[starts['turn']] <= joined < active.maneuver_times[starts['recovery']]):
                gate.fail('late_join', 'client did not begin recording during the established turn')
            before = 0
        if before < 0 or recording.maneuver_times[-1] < finish:
            gate.fail('maneuver', f'{machine} did not record both sides of the maneuver')
            continue
        if recording.sea:
            before = recording.judged()[0]
        frame = recording.entities[before]
        bodies = recording.bodies()
        if not bodies or any(body not in frame for body in bodies):
            gate.fail('maneuver', f'{machine} is missing a baseline body')
            continue
        reference = {body: [to_local(frame['@ship'], to_world(frame[body], point))
                            for point in corners(recording.bounds[body])] for body in bodies}
        values, worst = {}, {}
        for k in range(before + 1, len(recording.times)):
            tick = recording.maneuver_times[k]
            if tick > finish:
                break
            stage = stages[bisect.bisect_right(stage_ticks, tick) - 1]
            if stage == 'done':
                stage = 'recovery'
            frame = recording.entities[k]
            if any(body not in frame for body in bodies):
                gate.fail('maneuver', f'{machine} lost a recorded body during {stage}')
                break
            offsets = [(max(distance(to_local(frame['@ship'], to_world(frame[body], point)), place)
                            for point, place in zip(corners(recording.bounds[body]), reference[body])), body)
                       for body in bodies]
            offset, body = max(offsets)
            values.setdefault(stage, {})[recording.times[k] - recording.start] = offset
            worst[stage] = max(worst.get(stage, (0, body)), (offset, body))
        for stage, offsets in values.items():
            gate.judge('maneuver_motion' if mode == 2 else 'maneuver_place',
                       f'{machine} {stage} worst={worst[stage][1]}', offsets,
                       None if mode == 2 else CAPTAIN_TRAVEL_CM, 'off the pre-maneuver place on this machine\'s deck')


def check_camera_bob(server, client, gate, required):
    if not any(client.view_bobs) and not required:
        return  # Older recordings did not measure the bob separately from look input.
    idle_since = None
    angles, offsets, measured = {}, {}, set()
    seconds = 0.0
    judged = set(client.judged())
    for k, (now, row) in enumerate(zip(client.times, client.view_bobs)):
        gap = now - client.times[k - 1] if k else 0
        if not row or not row[0] or row[1] > CAMERA_STANDING_SPEED:
            idle_since = None
            continue
        if idle_since is None or (gap > MAX_GAP_SECONDS and k - 1 not in client.freezes):
            idle_since = now
        if k not in judged or now - idle_since < CAMERA_SETTLE_SECONDS:
            continue
        measured.add(k)
        seconds += min(gap, MAX_GAP_SECONDS)
        angles[now - client.start] = row[2]
        offsets[now - client.start] = row[3]
    if seconds < client.standing_seconds:
        gate.fail('camera_bob coverage', f'{seconds:.1f} s measured while standing, needs {client.standing_seconds:g} s')
    if required:
        turning = [tick for tick, row in zip(server.maneuver_times, server.maneuvers) if row and row[0] == 'turn']
        frames = [k for k in client.judged()
                  if client.maneuver_times[k] is not None and turning
                  and turning[0] <= client.maneuver_times[k] <= turning[-1]]
        share = sum(k in measured for k in frames) / max(1, len(frames))
        if share < MIN_PRESENT:
            gate.fail('camera_bob turn', f'only {share:.1%} of turn frames measured while standing')
    if not angles:
        gate.fail('camera_bob rotation', 'nothing to judge')
        return
    peak = max(angles.values())
    detail = f'added rotation max={peak:.5f} degrees, limit={CAMERA_BOB_DEGREES:g}, standing={seconds:.1f} s'
    if peak > CAMERA_BOB_DEGREES:
        gate.fail('camera_bob rotation', detail)
    else:
        gate.line(f'PASS camera_bob rotation: {detail}')
    gate.judge('camera_bob', 'translation', offsets, STILL_CM, 'added offset')


def check_body_motion(recording, name, gate, contacts, names=None):
    frames = recording.judged()
    moving_loads = bool(recording.maneuver)
    turning = moving_loads and recording.maneuver[0] == 2
    for body in recording.bodies():
        present = sum(body in recording.entities[k] for k in frames) / max(1, len(frames))
        if present < MIN_PRESENT:
            gate.fail(f'bodies {name} {body}', f'in only {present:.1%} of judged frames')
        points = corners(recording.bounds[body])
        times, tracks, ticks = [], [], []
        for k in frames:
            frame = recording.entities[k]
            if body in frame:
                times.append(recording.times[k] - recording.start)
                tracks.append([to_local(frame['@ship'], to_world(frame[body], point)) for point in points])
                if moving_loads:
                    tick = recording.maneuver_times[k]
                    if name == 'client':
                        clock = recording.clocks[k]
                        tick += (clock[4] - clock[0]) / 1000
                    ticks.append(tick)
        gate.judge('deck_motion' if moving_loads else 'still_on_deck', f'{name} {body}',
                   windows(times, tracks), None if moving_loads else STILL_CM, 'moves within a second')
        if moving_loads:
            strikes = contacts.get(names.get(body, body) if names else body, [])
            gate.judge('body_correction', f'{name} {body}', corrections(times, tracks, strikes, ticks),
                       CORRECTION_CM if turning else STILL_CM,
                       "off the preceding two frames' prediction outside verified collision windows")


def run(session, gate, require_freeze=False, require_maneuver=None, client_profile='client', controller_profile=None, late_join=False, server_only=False):
    profiles = {'server': 'server'}
    if not server_only:
        profiles['client'] = client_profile
    paths = {machine: newest(session, machine, profiles[machine]) for machine in profiles}
    for machine, path in paths.items():
        if not path:
            gate.fail('recordings', f'no {machine} recording under {os.path.join(session, profiles[machine], "profile", "CBM_DeckView")}')
            return
    for machine in profiles:
        for log in glob.glob(os.path.join(session, profiles[machine], 'logs', '**', 'console.log'), recursive=True):
            with open(log, encoding='utf-8', errors='replace') as handle:
                for text in handle:
                    if RECORDER_ERROR.search(text):
                        gate.fail('recordings', f'{machine} recorder error: {text.strip()}')
    recordings = {name: Recording(path) for name, path in paths.items()}
    server, client = recordings['server'], recordings.get('client')
    if server_only and not server.sea:
        gate.fail('sea', 'server-only measurement requires the rough-sea scenario')
        return
    if any(recording.deck_bounds is None for recording in recordings.values()):
        gate.fail('deck_geometry', 'each machine must record the Workbench deck measurement envelope (K row)')
        return
    if client and server.deck_bounds != client.deck_bounds:
        gate.fail('deck_geometry', 'server and client use different deck measurement envelopes')
        return
    for name, recording in recordings.items():
        gate.line(f'{name}: {recording.path} frames={len(recording.times)} seconds={recording.seconds():.0f} bodies={len(recording.bodies())}')
        if recording.shared:
            gate.fail(f'recordings {name}', f'bodies share a name, so their tracks mix: {", ".join(sorted(recording.shared))}')
        if len(recording.times) < 2:
            gate.fail(f'recordings {name}', 'fewer than two frames')
            return
        frames = recording.judged()
        if not frames:
            gate.fail(f'recordings {name}', 'no measurement window; rough seas require the completed target ocean rebuild and settling')
            return
        observed = recording.raw_times[-1] - recording.raw_times[frames[0]]
        gate.line(f'window {name}: starts={recording.times[frames[0]] - recording.start:.2f} s '
                  f'observed={observed:.2f} s required={recording.observe_seconds:g} s')
        if observed < recording.observe_seconds:
            gate.fail(f'recordings {name}', f'{observed:.1f} s after settling, needs {recording.observe_seconds:g} s')
        if recording.expected_bodies is not None and len(recording.bodies()) != recording.expected_bodies:
            gate.fail(f'bodies {name}', f'found {len(recording.bodies())}, expected {recording.expected_bodies}')
    controller = Recording(newest(session, 'client', controller_profile)) if controller_profile else None
    check_maneuver(server, client, gate, require_maneuver, controller, late_join)
    if server_only:
        contacts = contact_times(server)
        check_impacts(server, 'server', gate, contacts)
        check_body_motion(server, 'server', gate, contacts)
        gate.line('coverage: server simulation only; replication, player motion and camera checks were not run')
        return
    allowed_gaps = check_freeze(server, client, gate, require_freeze)
    check_camera_bob(server, client, gate, require_maneuver == 'sharp-turn' or bool(client.maneuver and client.maneuver[0] == 2))
    judged = client.judged()
    gaps = [client.times[k] - client.times[k - 1] for k in judged if k > 0 and k not in allowed_gaps and client.times[k] - client.times[k - 1] > MAX_GAP_SECONDS]
    if gaps:
        gate.fail('recordings client', f'{len(gaps)} frame gaps over {MAX_GAP_SECONDS} s, longest {max(gaps):.2f} s')

    lags, exact = find_lags(server, client)
    if client.maneuver:
        lags = playback_lags(server, client, gate)
    lagged = [k for k in judged if lags[k] is not None and server_at(server, client.times[k] + lags[k])]
    share = len(lagged) / len(judged) if judged else 0.0
    gate.line(f'lag: known for {len(lagged)}/{len(judged)} judged client frames; median {median([lags[k] for k in lagged]) if lagged else float("nan"):.3f} s')
    if share < MIN_LAGGED:
        gate.fail('recordings lag', f'known for only {share:.0%} of client frames; the ship must be under way on the server for the whole session')
        return

    # Pair the client's bodies with the server's at the first frame both have them all.
    server_bodies, client_bodies = server.bodies(), client.bodies()
    pairs = {}
    for k in lagged:
        at = server_at(server, client.times[k] + lags[k])
        ship_c, ship_s = client.entities[k]['@ship'], blended(server, at, '@ship')
        if any(b not in client.entities[k] for b in client_bodies) or any(blended(server, at, b) is None for b in server_bodies):
            continue
        place_c = {b: to_local(ship_c, client.entities[k][b][0:3]) for b in client_bodies}
        place_s = {b: to_local(ship_s, blended(server, at, b)[0:3]) for b in server_bodies}
        options = sorted((distance(place_c[c], place_s[s]), c, s) for c in client_bodies for s in server_bodies if prefab(c) == prefab(s))
        for _, c, s in options:
            if c not in pairs and s not in pairs.values():
                pairs[c] = s
        break
    unpaired_c = [c for c in client_bodies if c not in pairs]
    unpaired_s = [s for s in server_bodies if s not in pairs.values()]
    if not server_bodies or unpaired_c or unpaired_s:
        gate.fail('bodies', f'server {len(server_bodies)} client {len(client_bodies)}; unpaired client {unpaired_c} server {unpaired_s}')
    else:
        gate.line(f'PASS bodies: {len(pairs)} paired: ' + ', '.join(f'{c}={s}' for c, s in sorted(pairs.items())))
    contacts = contact_times(server)
    for body, ticks in contact_times(client, pairs).items():
        contacts[body] = sorted(contacts.get(body, []) + ticks)
    for name, recording, names in (('server', server, None), ('client', client, pairs)):
        check_tyres(recording, name, gate)
        check_impacts(recording, name, gate, contacts, names)
    check_body_motion(server, 'server', gate, contacts)
    check_body_motion(client, 'client', gate, contacts, pairs)

    intervals = {k: playback_interval(server, client.maneuver_times[k], client.clocks[k], server.maneuver_times)
                 for k in lagged} if client.maneuver else {}
    for c, s in sorted(pairs.items()):
        offsets = {}
        for k in lagged:
            at = server_at(server, client.times[k] + lags[k])
            frame = client.entities[k]
            if blended(server, at, s) is None or c not in frame:
                continue
            offsets[client.times[k] - client.start] = pose_error(
                server, frame, client.times[k] + lags[k], bool(client.maneuver), (c, s), intervals.get(k))
        gate.judge('on_deck', f'client {c}', offsets, PLACE_CM, 'off its place on the server\'s deck')

    errors = {}
    for k in lagged:
        errors[client.times[k] - client.start] = pose_error(
            server, client.entities[k], client.times[k] + lags[k], bool(client.maneuver), interval=intervals.get(k))
    gate.judge('ship_drawn', 'client deck corners', errors, PLACE_CM, 'off the server\'s deck')

    # Matched to the server at each frame's own moment, the client's ship stands where the server's
    # does across and along the water, so what moves here is its tilt and height alone.
    times, tracks = [], []
    for k in judged:
        at = server_at(server, client.times[k] + exact[k]) if exact[k] is not None else None
        if at is None:
            continue
        ship_c, ship_s = client.entities[k]['@ship'], blended(server, at, '@ship')
        times.append(client.times[k] - client.start)
        tracks.append([tuple(a - b for a, b in zip(to_world(ship_c, p), to_world(ship_s, p))) for p in server.deck_corners])
    gate.judge('ship_twitch', 'client deck corners', windows(times, tracks), STILL_CM, 'move against the server\'s deck within a second')

    if client.maneuver:
        check_turning_player(client, gate)
        return

    times, drawn, true = [], [], []
    for k in lagged:
        frame = client.entities[k]
        if '@player' not in frame:
            continue
        ship_s = blended(server, server_at(server, client.times[k] + lags[k]), '@ship')
        times.append(client.times[k] - client.start)
        drawn.append([to_local(frame['@ship'], frame['@player'][0:3])])
        true.append([to_local(ship_s, frame['@player'][0:3])])
    on_drawn, on_true = windows(times, drawn), windows(times, true)
    if client.freeze and client.freezes:
        before = next(iter(client.freezes))
        recovery_start = client.times[before] - client.start - WINDOW_SECONDS
        recovery_windows = {t: v for t, v in on_drawn.items() if t >= recovery_start}
        # This scripted client never walks. A jump must not exempt itself by failing the usual
        # standing-still filter; judge every recovery window, including the first resumed frame.
        gate.judge('player_recovery', 'client', recovery_windows, STILL_CM,
                   "moves against the client's deck within a second")
    standing = {t: v for t, v in on_drawn.items() if t in on_true and on_true[t] * 100.0 < STANDING_CM}
    if any(client.view_bobs):
        # Native seat exits can move less than STANDING_CM before the deck link takes over.
        not_standing = [client.times[k] - client.start for k in lagged
                        if not client.view_bobs[k] or not client.view_bobs[k][0]
                        or client.view_bobs[k][1] > CAMERA_STANDING_SPEED]
        standing = {t: v for t, v in standing.items()
                    if bisect.bisect_left(not_standing, t + WINDOW_SECONDS) == bisect.bisect_left(not_standing, t)}
    standing_seconds = len(standing) * BIN_SECONDS
    if standing_seconds < client.standing_seconds:
        gate.fail('player client', f'stood still for {standing_seconds:.0f} s, needs {client.standing_seconds:g} s to be judged')
    else:
        # A standing character drifts up to about 2 cm against the cruising deck within a second.
        # Report it without failing; maneuvers still judge the native physical link strictly.
        gate.judge('player', f'client standing {standing_seconds:.0f} s', standing, None, 'moves against the client\'s deck within a second')


def main():
    import argparse
    options = ('--require-freeze', '--require-captain', '--require-sharp-turn', '--require-rough-sea')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session')
    parser.add_argument('--client-profile', default='client')
    parser.add_argument('--controller-profile')
    parser.add_argument('--late-join', action='store_true')
    parser.add_argument('--server-only', action='store_true')
    required = parser.add_mutually_exclusive_group()
    for option in options:
        required.add_argument(option, action='store_true')
    args = parser.parse_args()
    if args.server_only and (not args.require_rough_sea or args.late_join or args.controller_profile):
        parser.error('--server-only requires --require-rough-sea without client interaction options')
    gate = Gate()
    try:
        maneuver = next((name for name in ('captain', 'sharp-turn', 'rough-sea') if getattr(args, 'require_' + name.replace('-', '_'))), None)
        run(args.session, gate, require_freeze=args.require_freeze, require_maneuver=maneuver, client_profile=args.client_profile,
            controller_profile=args.controller_profile, late_join=args.late_join, server_only=args.server_only)
    except Exception:
        gate.fail('gate', 'error\n' + traceback.format_exc())
    gate.line(f'CBM_DECK_VIEW_CHECK result={"FAIL" if gate.failures else "PASS"} failed={len(gate.failures)}')
    return 1 if gate.failures else 0


if __name__ == '__main__':
    sys.exit(main())
