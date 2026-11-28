import contextlib
import importlib.util
import io
import math
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest

spec = importlib.util.spec_from_file_location('check_deck_view', Path(__file__).resolve().parents[1] / 'Check-CBM_DeckView.py')
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)

FPS = 60
PLAYBACK = 0.15
JOIN = 25.0
BODIES = {'UH1H_x-9_z83': (-9.0, 18.3, 83.0), 'UH1H_x9_z83': (9.0, 18.3, 83.0), 'M151A2_x4_z0': (4.0, 18.3, 0.0)}
DECK_ROW = "K,-15,17.5,-100,15,17.5,100"
DECK_CORNERS = [(-15, 17.5, -100), (15, 17.5, -100), (-15, 17.5, 100), (15, 17.5, 100)]
PLAYER = (2.0, 16.5, -4.7)
BOUNDS = ((-4.0, -0.5, -8.0), (4.0, 3.5, 8.0))
QUANTUM = math.sqrt(2) / 1023


class TyreSoundTests(unittest.TestCase):
    def test_skid_threshold_and_missing_inputs(self):
        for slip, signals, present, fails in ((0, 8, True, False), (.05, 8, True, False),
                                              (.051, 8, True, True), (0, 7, True, True),
                                              (0, 8, False, True)):
            with self.subTest(slip=slip, signals=signals, present=present):
                sample = {'jeep': (4, signals, slip, slip, 0, 1, 0, 0, 0)} if present else {}
                recording = SimpleNamespace(tyres=[sample], entities=[{'jeep': ()}], times=[0], start=0, judged=lambda: [0])
                gate = check.Gate()
                with contextlib.redirect_stdout(io.StringIO()):
                    check.check_tyres(recording, 'client', gate)
                self.assertEqual(bool(gate.failures), fails)

    def test_later_seated_vehicle_still_requires_sound_inputs_and_rejects_squeal(self):
        for slip, missing in ((0, False), (.051, False), (0, True)):
            with self.subTest(slip=slip, missing=missing):
                row = (4, 8, slip, slip, 0, 1, 0, 0, 0)
                tyres = [{}, {}, {'jeep': row}, {} if missing else {'jeep': row}]
                recording = SimpleNamespace(tyres=tyres, entities=[{}, {}, {'jeep': ()}, {'jeep': ()}],
                                            times=[0, 1, 2, 3], start=0, judged=lambda: range(4))
                gate = check.Gate()
                with contextlib.redirect_stdout(io.StringIO()):
                    check.check_tyres(recording, 'client', gate)
                self.assertEqual(bool(gate.failures), missing or slip > .05)


class TurningIntegrityTests(unittest.TestCase):
    def test_freeze_uses_upright_parent_and_still_rejects_physical_or_visible_jumps(self):
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        times = [k / FPS for k in range(23 * FPS)]
        server = SimpleNamespace(freeze=(10, 1100), freezes={}, wall_times=times,
                                 judged=lambda: range(1, len(times)))
        for physical, visible in ((0, 0), (0.02, 0), (0, 0.02)):
            with self.subTest(physical=physical, visible=visible):
                kept = [t for t in times if not 10 < t <= 11.1]
                frames = []
                for t in kept:
                    shifted = t > 10
                    frames.append({'@ship': (0, 0, 3 * t) + tuple(v for row in rotation(0, 0.1 * math.sin(t)) for v in row),
                                   '@player': (2 + visible * shifted, 17, 3 * t - 5) + basis,
                                   '@player_link': (2 + physical * shifted, 17, -5) + basis,
                                   '@player_parent': (0, 0, 3 * t) + basis})
                client = SimpleNamespace(freeze=(10, 1100), freezes={kept.index(10): (10, 11.1)},
                                         times=kept, raw_times=kept, wall_times=kept, start=0,
                                         maneuver=None, entities=frames, clocks=[(0,) for t in kept],
                                         judged=lambda: range(1, len(kept)))
                gate = check.Gate()
                with contextlib.redirect_stdout(io.StringIO()):
                    check.check_freeze(server, client, gate, True)
                self.assertEqual(gate.failures, ['player_freeze_jump client'] if physical or visible else [])

    def sample(self):
        times = [k / FPS for k in range(30 * FPS)]
        return SimpleNamespace(times=times, start=0, standing_seconds=10, maneuver=None,
                               judged=lambda: range(5 * FPS, len(times)))

    def player(self, link_jump=0, drawn_jump=0, unlinked=False):
        client = self.sample()
        client.entities, client.view_bobs = [], []
        for t in client.times:
            rows = rotation(0, 0.1 * math.sin(t))
            ship = (0, 0, 3 * t) + tuple(v for row in rows for v in row)
            offset = drawn_jump if t >= 15 else 0
            client.entities.append({'@ship': ship, '@player': (2 + offset, 17, 3 * t - 5),
                                    '@player_link': (2 + (link_jump if t >= 15 else 0), 17 + math.sin(t), -5)})
            client.view_bobs.append((0 if unlinked and t >= 15 else 1, 0, 0, 0))
        gate = check.Gate()
        with contextlib.redirect_stdout(io.StringIO()):
            check.check_turning_player(client, gate)
        return gate.failures

    def test_native_upright_link_and_smooth_wave_motion_pass(self):
        self.assertEqual(self.player(), [])

    def test_physical_slip_and_visible_snap_both_fail(self):
        self.assertIn('player client physical link', self.player(link_jump=0.1))
        self.assertIn('player_correction client', self.player(drawn_jump=0.1))

    def test_losing_the_link_after_a_good_standing_window_fails(self):
        self.assertIn('player_link client', self.player(unlinked=True))

    def test_recorded_clock_allows_slew_but_rejects_a_jump(self):
        server, client = self.sample(), self.sample()
        for peer in (server, client):
            peer.maneuver_times = [1000 + t for t in peer.times]
            peer.maneuvers = [('sea', 0, 0, 10, 1, 0, tick * 1000) for tick in peer.maneuver_times]
        for jump in (0, 0.1):
            client.clocks = [(t * 1000, 0, 0, 0, (t - 0.15 + t * 0.0001 + (jump if t >= 15 else 0)) * 1000)
                             for t in client.times]
            gate = check.Gate()
            with contextlib.redirect_stdout(io.StringIO()):
                lags = check.playback_lags(server, client, gate)
            self.assertAlmostEqual(lags[10 * FPS], -0.149, places=6)
            self.assertEqual(gate.failures, ['ship_clock client'] if jump else [])

    def test_timestamp_rounding_does_not_hide_pose_errors(self):
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        server = SimpleNamespace(times=[0, 1], deck_corners=DECK_CORNERS, entities=[{'@ship': (0, 0, z) + basis} for z in (0, 20)])
        frame = {'@ship': (0, 0, 10) + basis}
        self.assertAlmostEqual(check.pose_error(server, frame, 0.501, True), 0)
        self.assertGreater(check.pose_error(server, frame, 0.501), 0.01)
        frame['@ship'] = (0.05, 0, 10) + basis
        self.assertGreater(check.pose_error(server, frame, 0.501, True), 0.04)

    def test_body_timestamps_allow_rounding_but_not_a_misplaced_load(self):
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        server = SimpleNamespace(times=[0, 1], bounds={'load': ((-1, -1, -1), (1, 1, 1))},
                                 entities=[{'@ship': (0, 0, z) + basis, 'load': (0, 0, 2 * z) + basis} for z in (0, 20)])
        frame = {'@ship': (0, 0, 10) + basis, 'load': (0, 0, 20) + basis}
        self.assertAlmostEqual(check.pose_error(server, frame, 0.501, True, ('load', 'load')), 0)
        frame['load'] = (0.05, 0, 20) + basis
        self.assertGreater(check.pose_error(server, frame, 0.501, True, ('load', 'load')), 0.04)

    def test_capped_simulation_steps_use_measured_playback_ticks(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'capped.csv'
            rows = []
            for t, tick in ((0, 10000), (50, 10050), (150, 10250), (200, 10300), (250, 10350)):
                rows.extend([f'F,{t},0.05', f'P,0,0,0,0,0,{tick}',
                             'E,@ship,0,0,0,1,0,0,0,1,0,0,0,1'])
            path.write_text('\n'.join(rows) + '\n')
            recording = check.Recording(path)
            for actual, expected in zip(recording.times, (0, 0.05, 0.25, 0.3)):
                self.assertAlmostEqual(actual, expected)

    def test_clock_can_start_after_replication_but_cannot_disappear_or_stop(self):
        for step in (40, None, 0, float('nan')):
            with self.subTest(step=step), tempfile.TemporaryDirectory() as folder:
                path = Path(folder) / 'startup.csv'
                rows = []
                for frame, delta in enumerate((None, None, 20, step, 20, 20)):
                    rows.extend([f'F,{frame * 20},0.02',
                                 'E,@ship,0,0,0,1,0,0,0,1,0,0,0,1'])
                    if delta is not None:
                        rows.append(f'P,0,0,0,0,0,{frame * 20},0,100,{delta}')
                path.write_text('\n'.join(rows) + '\n')
                if step != 40:
                    with self.assertRaisesRegex(ValueError, 'invalid playback time input'):
                        check.Recording(path)
                else:
                    recording = check.Recording(path)
                    self.assertEqual(len(recording.times), 5)
                    for actual, expected in zip(recording.times, (0, .02, .04, .08, .10)):
                        self.assertAlmostEqual(actual, expected)


class ImpactAudioTests(unittest.TestCase):
    def judge_impacts(self, times, marker=True):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'audio.csv'
            rows = ['T,5,20,10,1'] + (['A,1'] if marker else [])
            rows += ['B,load,-1,-1,-1,1,1,1', 'F,0,0.016',
                     'E,@ship,0,0,0,1,0,0,0,1,0,0,0,1']
            rows += [f'I,{time * 1000},load' for time in times]
            for time in (20000, 21000):
                rows += [f'F,{time},0.016', 'E,@ship,0,0,0,1,0,0,0,1,0,0,0,1']
            path.write_text('\n'.join(rows) + '\n')
            recording = check.Recording(path)
            gate = check.Gate()
            with contextlib.redirect_stdout(io.StringIO()) as output:
                check.check_impacts(recording, 'client', gate)
            return gate.failures, output.getvalue()

    def test_repeated_banging_fails(self):
        failures, output = self.judge_impacts([6, 7, 8])
        self.assertEqual(failures, ['impact_audio client'])
        self.assertIn('3 impact bursts in 5 s', output)

    def test_settling_one_burst_and_isolated_impacts_pass(self):
        failures, _ = self.judge_impacts([1, 2, 3, 6, 6.084, 6.183, 6.252, 7.884, 12, 19])
        self.assertEqual(failures, [])

    def test_continuous_contact_noise_is_not_one_endless_burst(self):
        failures, _ = self.judge_impacts([6 + k * 0.05 for k in range(60)])
        self.assertEqual(failures, ['impact_audio client'])

    def test_brief_sliding_contact_is_one_burst(self):
        failures, _ = self.judge_impacts([6, 6.15, 6.35, 6.6, 6.8, 7, 7.15])
        self.assertEqual(failures, [])

    def test_old_capture_does_not_claim_audio_pass(self):
        _, output = self.judge_impacts([], marker=False)
        self.assertIn('not recorded', output)
        self.assertNotIn('PASS', output)

    def test_nonfinite_sound_time_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'invalid impact sound'):
            self.judge_impacts([float('nan')])


def ship_state(t, speed, rest):
    """The true ship: at rest for `rest` seconds, then under way along +z at its 0.84 degree trim,
    heaving, pitching and rolling like the Adelaide in a calm sea."""
    run = max(0.0, t - rest)
    origin = (600.0, 1.4 + 0.05 * math.sin(2 * math.pi * 0.34 * t), 8000.0 + speed * run)
    return origin, rotation(-0.0147 + 0.0012 * math.sin(2 * math.pi * 0.34 * t), 0.001 * math.sin(2 * math.pi * 0.2 * t + 1))


def rotation(pitch, roll):
    """Rows: the world directions of the ship's right, up and forward, pitched about its right and
    rolled about its forward."""
    cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
    return [[cr, cp * sr, sp * sr], [-sr, cp * cr, sp * cr], [0.0, -sp, cp]]


def to_world(origin, rows, point):
    return tuple(origin[a] + sum(rows[k][a] * point[k] for k in range(3)) for a in range(3))


def quaternion(rows):
    m = [[rows[c][r] for c in range(3)] for r in range(3)]
    w = math.sqrt(max(0.0, 1 + m[0][0] + m[1][1] + m[2][2])) / 2
    return [(m[2][1] - m[1][2]) / (4 * w), (m[0][2] - m[2][0]) / (4 * w), (m[1][0] - m[0][1]) / (4 * w), w]


def from_quaternion(q):
    x, y, z, w = q
    m = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[m[r][c] for r in range(3)] for c in range(3)]


def rounded(rows):
    """The native codec: the three smallest quaternion components in 10 bits each."""
    q = quaternion(rows)
    largest = max(range(4), key=lambda i: abs(q[i]))
    if q[largest] < 0:
        q = [-v for v in q]
    for i in range(4):
        if i != largest:
            q[i] = round(q[i] / QUANTUM) * QUANTUM
    q[largest] = math.sqrt(max(0.0, 1 - sum(q[i] ** 2 for i in range(4) if i != largest)))
    return from_quaternion(q)


def snapped(point):
    """The native position codec: 2 mm across the water, 2 cm up."""
    return (round(point[0] / 0.002) * 0.002, round(point[1] / 0.02) * 0.02, round(point[2] / 0.002) * 0.002)


def tilted(rows, angle):
    """The rows turned nose-down by a further angle about the ship's right."""
    c, s = math.cos(angle), math.sin(angle)
    right, up, forward = rows
    return [right, [c * up[a] - s * forward[a] for a in range(3)], [s * up[a] + c * forward[a] for a in range(3)]]


def line(name, origin, rows):
    """A recorder row: the origin to 4 decimals and the axes to 6."""
    return 'E,' + name + ',' + ','.join([f'{v:.4f}' for v in origin] + [f'{v:.6f}' for row in rows for v in row])


def recording(path, machine, seconds, speed=3.0, rest=0.0, names=None, round_rotation=False, snap=False,
              lift=None, tilt=0.0, jump=None, along=0.0, gap=None, missing=None, walk=False, bounce=None, cut=False,
              freeze=None, player_jump=0.0):
    """A recorder file. The server records from its start; a client from JOIN, drawing the server's
    ship PLAYBACK behind. Each body is placed from the true ship, as the engine places a proxy from
    its own position."""
    names = list(BODIES) if names is None else names
    lines = [f'T,5,25,10,{len(names)}', f'S,{freeze[0]},{freeze[1]}'] if freeze else []
    lines.append(DECK_ROW)
    lines.extend(f'B,{name},' + ','.join(f'{v:.4f}' for v in BOUNDS[0] + BOUNDS[1]) for name in names)
    lines.append('B,@ship,-18,-9,-116,17,41,113')
    lines.append('B,@player,-0.5,0,-0.5,0.5,1.8,0.5')
    frame = 0
    while frame < seconds * FPS:
        clock = frame / FPS
        frame += 1
        if gap and gap[0] <= clock % gap[2] < gap[0] + gap[1]:
            continue
        if freeze and machine == 'client' and freeze[0] < clock <= freeze[0] + freeze[1] / 1000:
            continue
        shown = clock + JOIN - PLAYBACK if machine == 'client' else clock
        origin, rows = ship_state(shown, speed, rest)
        ship_origin, ship_rows = origin, rows
        if round_rotation:
            ship_rows = rounded(rows)
        if tilt:
            ship_rows = tilted(rows, tilt)
        if along:
            ship_origin = (origin[0], origin[1], origin[2] + along * (clock % 1.0))
        lines.append(f'F,{clock * 1000:.2f},{1 / FPS:.5f}')
        if freeze:
            tick = round((100 + (JOIN if machine == 'client' else 0) + clock) * 1000)
            lines.append(f'W,{tick}')
            if machine == 'client':
                lines.append('P,0,0,0,0,0')
                if clock == freeze[0]:
                    lines.append(f'H,{tick},{tick + freeze[1]}')
        lines.append(line('@ship', snapped(ship_origin) if snap else ship_origin, ship_rows))
        for name in names:
            if name.startswith('M151A2'):
                lines.append(f'Y,{name},4,8,0,0,0,0,0,0,0')
            if missing and missing[0] == name and missing[1] <= clock < missing[2]:
                continue
            spot = list(BODIES[name])
            if bounce == name:
                spot[1] += 0.05 * math.sin(2 * math.pi * clock)
            if lift and lift[0] == name:
                spot[1] += lift[1]
            if jump and jump[0] == name and clock % jump[2] < 0.3:
                spot[1] += jump[1]
            body_origin, body_rows = to_world(origin, rows, spot), (rounded(rows) if round_rotation else rows)
            if along:
                body_origin = (body_origin[0], body_origin[1], body_origin[2] + along * (clock % 1.0))
            lines.append(line(name, snapped(body_origin) if snap else body_origin, body_rows))
        player = list(PLAYER)
        if freeze and clock > freeze[0]:
            player[0] += player_jump
        if walk:
            player[2] += 20 * math.sin(2 * math.pi * clock / 40)
        lines.append(line('@player', to_world(origin, rows, player), rows))
    text = '\n'.join(lines) + '\n'
    if cut:
        text = text[:-4]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding='utf-8')


class DeckViewCheckTests(unittest.TestCase):
    def run_check(self, session, require_freeze=False, client_profile='client'):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            old = check.sys.argv
            check.sys.argv = ['Check-CBM_DeckView.py', str(session)]
            check.sys.argv += ['--client-profile', client_profile]
            if require_freeze:
                check.sys.argv.append('--require-freeze')
            try:
                code = check.main()
            finally:
                check.sys.argv = old
        return code, output.getvalue()

    def session(self, root, seconds=150, speed=3.0, rest=0.0, server_bounce=None, freeze=None, **client):
        session = Path(root) / 'play'
        recording(session / 'server' / 'profile' / 'CBM_DeckView' / 'server_1.csv', 'server', JOIN + seconds + 2,
                  speed=speed, rest=rest, bounce=server_bounce, freeze=freeze)
        recording(session / 'client' / 'profile' / 'CBM_DeckView' / 'client_1.csv', 'client', seconds,
                  speed=speed, rest=rest, freeze=freeze, **client)
        return session

    def verdict(self, require_freeze=False, **kwargs):
        with tempfile.TemporaryDirectory() as root:
            code, output = self.run_check(self.session(root, **kwargs), require_freeze=require_freeze)
        failed = {text.split(':')[0][5:] for text in output.splitlines() if text.startswith('FAIL ')}
        return code, failed, output

    def assertFailsOnly(self, cases, **kwargs):
        code, failed, output = self.verdict(**kwargs)
        self.assertEqual(code, 1, output)
        self.assertEqual(failed, set(cases), output)

    def test_a_client_drawing_the_server_passes(self):
        code, failed, output = self.verdict()
        self.assertEqual(code, 0, output)
        self.assertIn('CBM_DECK_VIEW_CHECK result=PASS', output)

    def test_the_rounded_ship_rotation_fails_on_the_client_only(self):
        code, failed, output = self.verdict(round_rotation=True, snap=True)
        self.assertEqual(code, 1, output)
        self.assertTrue({'still_on_deck client UH1H_x9_z83', 'on_deck client UH1H_x9_z83', 'ship_drawn client deck corners',
                         'ship_twitch client deck corners'} <= failed, output)
        self.assertFalse([case for case in failed if ' server ' in f' {case} '], output)

    def test_the_rounded_ship_rotation_alone_twitches(self):
        code, failed, output = self.verdict(round_rotation=True)
        self.assertEqual(code, 1, output)
        self.assertIn('ship_twitch client deck corners', failed)

    def test_the_ships_height_rounded_to_2_cm_twitches(self):
        code, failed, output = self.verdict(snap=True)
        self.assertEqual(code, 1, output)
        self.assertIn('ship_twitch client deck corners', failed)

    def test_a_body_held_steady_above_its_place_fails(self):
        self.assertFailsOnly({'on_deck client UH1H_x9_z83'}, lift=('UH1H_x9_z83', 0.38))

    def test_a_steady_tilt_of_the_client_deck_fails(self):
        code, failed, output = self.verdict(tilt=0.003)
        self.assertEqual(code, 1, output)
        self.assertIn('ship_drawn client deck corners', failed)
        # A tilt that never changes is misplaced, not moving.
        self.assertNotIn('ship_twitch client deck corners', failed)

    def test_a_short_jump_every_half_minute_fails(self):
        self.assertFailsOnly({'still_on_deck client UH1H_x-9_z83', 'on_deck client UH1H_x-9_z83'}, jump=('UH1H_x-9_z83', 0.09, 30.0))

    def test_the_ship_and_its_deck_jumping_along_the_track_fail(self):
        code, failed, output = self.verdict(along=0.12)
        self.assertEqual(code, 1, output)
        self.assertIn('ship_drawn client deck corners', failed)

    def test_a_frame_hitch_fails(self):
        code, failed, output = self.verdict(gap=(10.0, 0.6, 60.0))
        self.assertEqual(code, 1, output)
        self.assertIn('recordings client', failed)

    def test_a_frozen_client_staying_on_its_place_passes(self):
        for milliseconds in (100, 1100, 3000):
            with self.subTest(milliseconds=milliseconds):
                code, failed, output = self.verdict(seconds=32, freeze=(10, milliseconds), require_freeze=True)
                self.assertEqual(code, 0, output)
                self.assertIn('PASS player_freeze_jump client', output)

    def test_a_player_jump_hidden_inside_a_long_freeze_fails(self):
        self.assertFailsOnly({'player_freeze_jump client'}, seconds=32, freeze=(10, 1100),
                             player_jump=1.0, require_freeze=True)

    def test_a_body_missing_for_a_while_on_the_client_fails(self):
        code, failed, output = self.verdict(missing=('UH1H_x9_z83', 60.0, 70.0))
        self.assertEqual(code, 1, output)
        self.assertIn('bodies client UH1H_x9_z83', failed)

    def test_a_body_bouncing_on_the_server_fails(self):
        code, failed, output = self.verdict(server_bounce='UH1H_x-9_z83')
        self.assertEqual(code, 1, output)
        self.assertIn('still_on_deck server UH1H_x-9_z83', failed)

    def test_a_ship_at_rest_cannot_be_lined_up_and_fails(self):
        self.assertFailsOnly({'recordings lag'}, speed=0.0)

    def test_a_client_joining_a_ship_at_rest_is_lined_up_once_it_sails(self):
        code, failed, output = self.verdict(rest=JOIN + 12.0)
        self.assertEqual(code, 0, output)

    def test_a_short_client_session_fails(self):
        code, failed, output = self.verdict(seconds=100)
        self.assertEqual(code, 1, output)
        self.assertIn('recordings client', failed)

    def test_a_missing_body_on_the_client_fails(self):
        code, failed, output = self.verdict(names=['UH1H_x-9_z83', 'M151A2_x4_z0'])
        self.assertEqual(code, 1, output)
        self.assertIn('bodies', failed)

    def test_bodies_sharing_a_name_fail(self):
        code, failed, output = self.verdict(names=['UH1H_x-9_z83', 'UH1H_x-9_z83', 'M151A2_x4_z0'])
        self.assertEqual(code, 1, output)
        self.assertIn('recordings client', failed)

    def test_a_player_who_never_stands_still_fails(self):
        self.assertFailsOnly({'player client'}, walk=True)

    def test_a_recording_cut_mid_line_still_passes(self):
        code, failed, output = self.verdict(cut=True)
        self.assertEqual(code, 0, output)

    def test_a_recorder_error_in_a_log_fails(self):
        with tempfile.TemporaryDirectory() as root:
            session = self.session(root)
            log = session / 'client' / 'logs' / 'play' / 'console.log'
            log.parent.mkdir(parents=True)
            log.write_text('12:00:00.000   SCRIPT    (F): CBM_DECK_VIEW event=record_name_taken name=UH1H_x9_z83\n', encoding='utf-8')
            code, output = self.run_check(session)
        self.assertEqual(code, 1, output)
        self.assertIn('FAIL recordings: client recorder error', output)

    def test_a_missing_client_recording_fails(self):
        with tempfile.TemporaryDirectory() as root:
            session = Path(root) / 'play'
            recording(session / 'server' / 'profile' / 'CBM_DeckView' / 'server_1.csv', 'server', 20)
            code, output = self.run_check(session)
        self.assertEqual(code, 1, output)
        self.assertIn('FAIL recordings: no client recording', output)

    def test_an_additional_client_cannot_borrow_the_first_clients_pass(self):
        with tempfile.TemporaryDirectory() as root:
            session = self.session(root)
            code, output = self.run_check(session, client_profile='client2')
            self.assertEqual(code, 1, output)
            (session / 'client').rename(session / 'client2')
            code, output = self.run_check(session, client_profile='client2')
            self.assertEqual(code, 0, output)
            log = session / 'client2' / 'logs' / 'play' / 'console.log'
            log.parent.mkdir(parents=True)
            log.write_text('CBM_DECK_VIEW event=record_write_failed path=test\n')
            code, output = self.run_check(session, client_profile='client2')
            self.assertEqual(code, 1, output)


class ManeuverCheckTests(unittest.TestCase):
    """Tripwires for the recording gate, not a simulation of native seating or boat physics."""

    def verdict(self, mode=1, wrong_owner=False, no_seat=False, speed=10, rudder=1, drift=0, incomplete=False,
                repeated_stamp=False, sea=False, missing_sea=False, client_sea=8, client_calm=0, observer=False,
                late_join=None, captain_controls=True, captain_reverse=False):
        with tempfile.TemporaryDirectory() as root:
            recordings = []
            for machine in (('server', 'client', 'observer') if observer else ('server', 'client')):
                path = Path(root) / (machine + '.csv')
                lines = [f'T,5,20,10,1', DECK_ROW, f'M,{mode},5,10,10,9,5,0.1,90',
                         'B,M151A2_x4_z0,-1,0,-2,1,2,2']
                if sea:
                    lines.append('Q,8,30,20')
                phases = [(0, 'baseline'), (10, 'boarding'), (11, 'captain'), (21, 'leaving'), (22, 'recovery'), (32, 'done')]
                if mode == 2:
                    phases = [(0, 'baseline'), (10, 'accelerate'), (20, 'turn'), (30, 'recovery'), (40, 'done')]
                    if sea:
                        phases = [(0, 'baseline'), (10, 'accelerate'), (20, 'sea'), (50, 'turn'), (60, 'recovery'), (70, 'done')]
                turn_at = 50 if sea else 20
                for frame in range(int((phases[-1][0] + 2) * 20)):
                    t = frame / 20
                    if machine == 'client' and late_join is not None and t < late_join:
                        continue
                    if incomplete and t >= phases[-1][0] - 5:
                        break
                    stage = next(name for begin, name in reversed(phases) if t >= begin)
                    captain = mode == 1 and 11 <= t < 22
                    owned = (not captain) if machine == 'server' else captain
                    if wrong_owner and machine == 'client':
                        owned = False
                    if machine == 'observer':
                        owned = wrong_owner
                    seated = captain and not no_seat
                    active = (machine == 'client') == (mode == 1)
                    throttle = 1 if mode == 2 and t >= 10 else 0.1
                    steering = rudder if mode == 2 and turn_at < t < turn_at + 10 else 0
                    if mode == 1 and captain_controls:
                        throttle, steering = 1, rudder
                        if captain and captain_reverse:
                            steering = -steering
                    if mode == 2 and machine == 'client':
                        throttle, steering = 0, 0
                    angle = math.radians(min(90, max(0, (t - turn_at) * 9))) if mode == 2 else math.radians(max(0, t - 11) * 2)
                    rows = [[math.cos(angle), 0, -math.sin(angle)], [0, 1, 0], [math.sin(angle), 0, math.cos(angle)]]
                    origin = (0, 0, 3 * t)
                    offset = drift * max(0, t - 10) if machine == 'client' else 0
                    body = to_world(origin, rows, (4 + offset, 18, 0))
                    stamp = math.floor(t * 10) * 100 if repeated_stamp and machine == 'client' else t * 1000
                    lines.extend([f'F,{t * 1000},0.05',
                                  f'W,{int(t * 1000) + (100000 if machine == "server" else 200000)}',
                                  f'D,{stage if active else "observe"},{int(owned)},{int(seated)},{speed},{throttle},{steering},{stamp}',
                                  line('@ship', origin, rows), line('M151A2_x4_z0', body, rows)])
                    if sea and not (missing_sea and machine == 'client'):
                        code = client_sea if machine == 'client' else 8
                        calm = client_calm if machine == 'client' else 0
                        lines.append(f'N,{code if t >= 20 else calm},30,0.4,{code if t >= 40 else 0}')
                    if machine == 'client' and not owned:
                        lines.append('P,0,0,0,0,0')
                path.write_text('\n'.join(lines) + '\n', encoding='utf-8')
                recordings.append(check.Recording(path))
            gate = check.Gate()
            with contextlib.redirect_stdout(io.StringIO()) as output:
                check.check_maneuver(recordings[0], recordings[-1], gate, 'rough-sea' if sea else ('captain' if mode == 1 else 'sharp-turn'),
                                     controller=recordings[1] if observer else None, late_join=late_join is not None)
            return gate.failures, output.getvalue()

    def test_native_captain_evidence_and_steady_load_pass(self):
        failures, output = self.verdict()
        self.assertEqual(failures, [], output)

    def test_coasting_without_captain_input_cannot_pass(self):
        failures, output = self.verdict(captain_controls=False)
        self.assertIn('captain', failures, output)

    def test_captain_cannot_reverse_the_authored_turn(self):
        failures, output = self.verdict(captain_reverse=True)
        self.assertIn('captain', failures, output)

    def test_captain_observer_uses_actor_sequence_but_checks_own_ownership(self):
        failures, output = self.verdict(observer=True)
        self.assertEqual(failures, [], output)
        failures, output = self.verdict(observer=True, wrong_owner=True)
        self.assertIn('captain', failures, output)

    def test_late_join_must_actually_join_during_the_turn(self):
        failures, output = self.verdict(mode=2, late_join=25)
        self.assertEqual(failures, [], output)
        for at in (15, 35):
            failures, output = self.verdict(mode=2, late_join=at)
            self.assertIn('late_join', failures, output)

    def test_stage_labels_without_real_seat_or_ownership_fail(self):
        for fault in ('wrong_owner', 'no_seat'):
            with self.subTest(fault=fault):
                failures, output = self.verdict(**{fault: True})
                self.assertIn('captain', failures, output)

    def test_repeated_client_server_timestamps_keep_every_frame(self):
        failures, output = self.verdict(repeated_stamp=True)
        self.assertEqual(failures, [], output)

    def test_slow_drift_from_the_pre_entry_place_fails(self):
        failures, output = self.verdict(drift=0.002)
        self.assertTrue(any(name.startswith('maneuver_place client') for name in failures), output)

    def test_captain_turn_allows_centimetre_spring_deflection(self):
        failures, output = self.verdict(drift=0.0005)
        self.assertEqual(failures, [], output)

    def test_full_speed_hard_turn_and_steady_load_pass(self):
        failures, output = self.verdict(mode=2)
        self.assertEqual(failures, [], output)

    def test_rough_sea_requires_weather_on_both_machines(self):
        failures, output = self.verdict(mode=2, sea=True)
        self.assertEqual(failures, [], output)
        for fault in ({'missing_sea': True}, {'client_sea': 0}, {'client_sea': -1}):
            with self.subTest(fault=fault):
                failures, output = self.verdict(mode=2, sea=True, **fault)
                self.assertIn('sea client', failures, output)

    def test_a_client_without_a_target_before_the_first_change_is_judged(self):
        failures, output = self.verdict(mode=2, sea=True, client_calm=-1)
        self.assertEqual(failures, [], output)

    def test_hard_turn_reports_travel_without_requiring_grip(self):
        for sea in (False, True):
            with self.subTest(sea=sea):
                failures, output = self.verdict(mode=2, sea=sea, drift=0.2)
                self.assertEqual(failures, [], output)
                self.assertIn('INFO maneuver_motion client turn', output)

    def test_sliding_and_stopping_are_allowed_but_snapback_fails(self):
        times = [frame / 60 for frame in range(360)]
        slide = [[(min(3.0, t), 0, 0)] for t in times]
        snapback = [points if t < 4 else [(0, 0, 0)] for t, points in zip(times, slide)]
        for name, track, failed in [('slide', slide, False), ('snapback', snapback, True)]:
            with self.subTest(name=name), contextlib.redirect_stdout(io.StringIO()):
                gate = check.Gate()
                gate.judge('body_correction', name, check.corrections(times, track), check.CORRECTION_CM, 'correction')
                self.assertEqual(bool(gate.failures), failed)

    def test_a_slow_or_unsteered_turn_cannot_pass(self):
        for fault, expected in [({'speed': 3}, 'full_speed'), ({'rudder': 0}, 'sharp_turn')]:
            with self.subTest(fault=fault):
                failures, output = self.verdict(mode=2, **fault)
                self.assertIn(expected, failures, output)

    def test_a_truncated_recovery_cannot_pass(self):
        for mode in (1, 2):
            with self.subTest(mode=mode):
                failures, output = self.verdict(mode=mode, incomplete=True)
                self.assertIn('maneuver', failures, output)


class DeckGeometryTests(unittest.TestCase):
    def read(self, header):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'geometry.csv'
            path.write_text(header + '\nF,0,0.016\nF,16,0.016\n')
            return check.Recording(path)

    def test_small_offset_deck_uses_its_own_corners(self):
        recorded = self.read('K,2,4,-6,8,4,10')
        self.assertEqual(set(recorded.deck_corners), {(2, 4, -6), (8, 4, -6), (2, 4, 10), (8, 4, 10)})

    def test_invalid_or_duplicate_geometry_is_rejected(self):
        for row in ('K,0,0,0,0,1,2', 'K,4,0,0,2,1,2', 'K,0,0,0,nan,1,2', DECK_ROW + '\n' + DECK_ROW):
            with self.subTest(row=row), self.assertRaises(ValueError):
                self.read(row)

    def test_gate_rejects_missing_or_mismatched_peer_geometry(self):
        for client_header in ('T,5,20,10,1', 'K,-1,0,-1,1,0,1'):
            with self.subTest(header=client_header), tempfile.TemporaryDirectory() as folder:
                for machine, header in [('server', DECK_ROW), ('client', client_header)]:
                    path = Path(folder) / machine / 'profile' / 'CBM_DeckView' / (machine + '_1.csv')
                    path.parent.mkdir(parents=True)
                    path.write_text(header + '\nF,0,0.016\nF,16,0.016\n')
                gate = check.Gate()
                with contextlib.redirect_stdout(io.StringIO()):
                    check.run(folder, gate)
                self.assertEqual(gate.failures, ['deck_geometry'])

    def test_rotation_error_scales_with_authored_deck(self):
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        server = SimpleNamespace(times=[0, 1], deck_corners=[(1, 0, 0)],
                                 entities=[{'@ship': (0, 0, 0) + basis}] * 2)
        frame = {'@ship': (0, 0, 0) + tuple(v for row in rotation(0.001, 0) for v in row)}
        small = check.pose_error(server, frame, 0.5)
        server.deck_corners = [(100, 0, 0)]
        self.assertAlmostEqual(check.pose_error(server, frame, 0.5), 100 * small)


if __name__ == '__main__':
    unittest.main()
