"""Check the second client's view of the existing deck interaction sequences."""
import argparse
import bisect
import importlib.util
from pathlib import Path

spec = importlib.util.spec_from_file_location('deck_view', Path(__file__).with_name('Check-CBM_DeckView.py'))
view = importlib.util.module_from_spec(spec)
spec.loader.exec_module(view)


def local(recording, index, name, parent='@ship'):
    frame = recording.entities[index]
    return view.to_local(frame[parent], frame[name][:3]) if name in frame and parent in frame else None


def character_parent(recording, index, player):
    if player not in recording.peers[index] or not recording.peers[index][player][2]:
        return '@ship'
    return next((name for name in recording.entities[index]
                 if name.startswith(f'@peer{player}_vehicle_')), None)


def sample(recording, tick, name, player=None, times=None, parent='@ship'):
    at = view.server_at(recording, tick, times or recording.server_times)
    if at is None:
        return None
    k, fraction = at
    a, b = local(recording, k, name, parent), local(recording, k + 1, name, parent)
    if a is None or b is None or view.distance(a, b) > 1:
        return None
    if player and (player not in recording.peers[k] or player not in recording.peers[k + 1]
                   or recording.peers[k][player][0] != recording.peers[k + 1][player][0]):
        return None
    return tuple(x + fraction * (y - x) for x, y in zip(a, b))


def displayed_times(recording):
    if not getattr(recording, 'clocks', None):
        return recording.server_times
    return [t + (clock[4] - clock[0]) / 1000 if clock else t
            for t, clock in zip(recording.server_times, recording.clocks)]


def compare_player(source, observer, player, gate):
    name = f'@peer{player}'
    # Compare the rendered scenes at their authoritative ship moments, not each client's
    # estimate of server "now", which changes during a server stall.
    source_times, observer_times = displayed_times(source), displayed_times(observer)
    indices = [k for k in observer.judged()
               if source_times[0] + 1 < observer_times[k] < source_times[-1] - 1]
    parents = {k: character_parent(observer, k, player) for k in indices}
    if any(parent is None for parent in parents.values()):
        gate.fail(name, 'missing seated vehicle identity/pose')
        return
    state_frames = [k for k in range(1, len(source.times))
                    if player in source.peers[k] and player in source.peers[k - 1]
                    and source.peers[k][player][1:3] != source.peers[k - 1][player][1:3]]
    states = [(source.server_times[k], source.peers[k][player][1:3]) for k in state_frames]
    transitions = [source_times[k] for k in range(1, len(source.times))
                   if (local(source, k, name) is None) != (local(source, k - 1, name) is None)
                   or (local(source, k, name) and local(source, k - 1, name)
                       and view.distance(local(source, k, name), local(source, k - 1, name)) > 1)]
    transitions += [source_times[k] for k in state_frames if not all(source.peers[k][player][1:3])]
    moving = set()
    for k in indices:
        if parents[k] != '@ship':
            continue
        tick = observer_times[k]
        before, after = (sample(source, tick + offset, name, player, source_times) for offset in (-.1, .1))
        if before and after and view.distance(before, after) > .05 and not any(abs(tick - t) < .5 for t in transitions):
            moving.add(k)
    # One fixed native replication delay per track; never fit away individual corrections.
    # Stationary frames cannot establish animation delay and otherwise swamp short interactions.
    candidates = []
    for delay_ms in range(-300, 301, 20):
        errors = {}
        for k in indices:
            # The pilot predicts flight while the observer plays the server's vehicle track.
            # Compare occupants in their identified vehicle frame; its world pose is gated below.
            expected = sample(source, observer_times[k] - delay_ms / 1000, name, player, source_times, parents[k])
            actual = local(observer, k, name, parents[k])
            if expected is not None and actual is not None:
                errors[k] = view.distance(actual, expected)
        if errors:
            motion_errors = [error for k, error in errors.items() if k in moving]
            candidates.append((view.percentile(motion_errors or list(errors.values()), .95), delay_ms, errors))
    if not candidates:
        gate.fail(name, 'no shared character track')
        return
    _, delay_ms, errors = min(candidates, key=lambda entry: entry[0])
    gate.line(f'{name}: fixed replication delay {delay_ms} ms, {len(errors)} matched frames')
    # Native parent changes and scripted placement are discontinuous; require recovery in 0.5 s.
    judged = {observer.times[k]: error for k, error in errors.items()
              if not any(abs(observer_times[k] - tick) < .5 for tick in transitions)}
    gate.judge('peer_character', name, judged, 50, 'off the acting peer in the ship or seated vehicle frame')
    for index, (tick, state) in enumerate(states):
        if index + 1 < len(states) and states[index + 1][0] - tick < .5:
            continue
        # A final transition may already have arrived before recording ends inside its deadline.
        at = bisect.bisect_right(observer.server_times, tick + .5) - 1
        if at < 0 or observer.server_times[at] < tick or player not in observer.peers[at] or observer.peers[at][player][1:3] != state:
            gate.fail(name, f'parent/compartment state did not reach {state} within 0.5 s at {tick:.2f} s')
    expected_frames = len(indices)
    missing_since = None
    for k in indices:
        # A respawning actor can intentionally have no controlled character on either peer.
        at = view.server_at(source, observer_times[k] - delay_ms / 1000, source_times)
        absent = at is not None and all(name not in source.entities[i] for i in (at[0], at[0] + 1))
        if absent:
            expected_frames -= 1
        if k in errors or absent:
            missing_since = None
        elif missing_since is None:
            missing_since = observer.server_times[k]
        elif observer.server_times[k] - missing_since > .5:
            gate.fail(name, 'character missing for more than half a second')
            break
    if len(errors) < expected_frames * .95:
        gate.fail(name, 'less than 95% of the shared track could be matched')


def compare_bodies(server, observer, gate, driven=None):
    pairs = {}
    k = observer.judged()[0]
    tick = observer.server_times[k]
    options = []
    for c in observer.bodies():
        for s in server.bodies():
            expected = sample(server, tick, s)
            actual = local(observer, k, c)
            if view.prefab(c) == view.prefab(s) and expected and actual:
                options.append((view.distance(actual, expected), c, s))
    for _, c, s in sorted(options):
        if c not in pairs and s not in pairs.values():
            pairs[c] = s
    if len(pairs) != server.expected_bodies or len(pairs) != observer.expected_bodies:
        gate.fail('peer_bodies', f'paired {len(pairs)} bodies; expected {server.expected_bodies}')
    for c, s in pairs.items():
        errors = {}
        for k in observer.judged():
            clock = observer.clocks[k]
            if not clock:
                continue
            tick = observer.server_times[k] + (clock[4] - clock[0]) / 1000
            at = view.server_at(server, tick, server.server_times)
            if at and c in observer.entities[k] and view.blended(server, at, s):
                i, share = at
                time = server.times[i] + share * (server.times[i + 1] - server.times[i])
                interval = view.playback_interval(server, observer.server_times[k], clock, server.server_times)
                if len(clock) >= 8 and interval is None:
                    continue
                errors[observer.times[k]] = view.pose_error(server, observer.entities[k], time, True, (c, s), interval)
        native = s == driven
        if len(errors) < len(observer.judged()) * .95:
            gate.fail('peer_bodies', f'{c}: less than 95% of frames matched')
        gate.judge('peer_vehicle' if native else 'peer_cargo', c, errors, 1,
                   'off the server in ship space at the displayed ship time')


def check_stall_collision(actor, observer, gate):
    if not actor.freezes:
        return
    frame, (begin, end) = next(iter(actor.freezes.items()))
    start = actor.server_times[frame]
    stop = start + end - begin
    rows = [(t, peers.get(1)) for t, peers in zip(observer.server_times, observer.peers)
            if start - 0.5 <= t <= stop + 3]
    if not rows or any(row is None or len(row) < 6 for _, row in rows):
        gate.fail('peer_collision', 'missing collision-layer samples around the stall')
        return
    normal = int(rows[0][1][5])
    # EPhysicsLayerDefs.CharCollide in the base game's physics settings.
    suppressed = normal & ~(1 << 19)
    masks = [int(row[5]) for _, row in rows]
    recovery = [int(row[5]) for t, row in rows if t >= stop + 2]
    # Physics hooks can suppress and restore the capsule before the next PostFrame sample.
    transitions = [(t, mask) for t, player, mask in observer.peer_layers
                   if player == 1 and start - 0.5 <= t <= stop + 3]
    masks.extend(mask for _, mask in transitions)
    if normal == suppressed or suppressed not in masks:
        gate.fail('peer_collision', 'stale-capsule protection was not exercised')
    elif any(mask not in (normal, suppressed) for mask in masks):
        gate.fail('peer_collision', 'a layer other than character push collision changed')
    elif not recovery or any(mask != normal for mask in recovery):
        gate.fail('peer_collision', 'normal collision did not return after the stall')
    else:
        gate.line('PASS peer_collision: only stale character push collisions suppressed; original layers restored')


def run(session, check, gate):
    recordings = {}
    for profile in ('server', 'client', 'client2'):
        path = view.newest(session, 'server' if profile == 'server' else 'client', profile)
        if not path:
            gate.fail('recordings', f'missing {profile}')
            return
        recordings[profile] = view.Recording(path)
        r = recordings[profile]
        if not r.times or any(t is None for t in r.server_times):
            gate.fail('recordings', f'{profile} has no per-frame server timestamps')
            return
        if any(b < a for a, b in zip(r.server_times, r.server_times[1:])):
            gate.fail('recordings', f'{profile} timestamps went backwards')
            return
        if r.seconds() < 20:
            gate.fail('recordings', f'{profile} recorded less than 20 seconds')
        if not r.judged():
            gate.fail('recordings', f'{profile} has no measurement window after settling')
            return
        for player in (1, 2):
            identities = {row[player][0] for row in r.peers if player in row}
            expected = 5 if check == 'spawnpoint' and player == 1 else 1
            if len(identities) != expected:
                gate.fail('peer_identity', f'{profile} player {player}: {len(identities)} characters; expected {expected}')
        if any(row[1][0] == row[2][0] for row in r.peers if 1 in row and 2 in row):
            gate.fail('peer_identity', f'{profile} players share a character')
    server, actor, observer = (recordings[n] for n in ('server', 'client', 'client2'))
    for name, recording in recordings.items():
        if check != 'deck-helicopters' or any(recording.tyres):
            view.check_tyres(recording, name, gate)
    check_stall_collision(actor, observer, gate)
    for player in (1, 2):
        expected = {row[player][0] for row in server.peers if player in row}
        for profile, r in (('client', actor), ('client2', observer)):
            if {row[player][0] for row in r.peers if player in row} != expected:
                gate.fail('peer_identity', f'{profile} player {player}: different replicated characters from server')
    for player in (1, 2):
        source = actor if player == 1 else observer
        remote = observer if player == 1 else actor
        compare_player(source, remote, player, gate)
    driven = None
    if check in ('deck-mp', 'deck-helicopters'):
        occupied = {}
        for k, row in enumerate(server.peers):
            if 1 in row and row[1][2] and '@peer1' in server.entities[k]:
                options = [(view.distance(local(server, k, '@peer1'), local(server, k, body)), body)
                           for body in server.bodies() if local(server, k, body)]
                if options:
                    body = min(options)[1]
                    occupied[body] = occupied.get(body, 0) + 1
        driven = max(occupied, key=occupied.get) if occupied else None
        if driven is None:
            gate.fail('peer_vehicle', 'actor was never seated in a recorded vehicle')
    compare_bodies(server, observer, gate, driven)
    if check == 'deck-helicopters':
        gate.line('Acting client: independently compare rendered poses with the server recording')
        compare_bodies(server, actor, gate, driven)
    view.check_impacts(observer, 'client2', gate)
    if not gate.failures:
        gate.line('PASS paired observer: distinct players, both character tracks and deck bodies')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session')
    parser.add_argument('--check', default='play', choices=('play', 'deck-mp', 'deck-helicopters', 'movement', 'spawnpoint'))
    args = parser.parse_args()
    gate = view.Gate()
    try:
        run(args.session, args.check, gate)
    except (ValueError, OSError, IndexError) as error:
        gate.fail('recordings', str(error))
    return bool(gate.failures)


if __name__ == '__main__':
    raise SystemExit(main())
