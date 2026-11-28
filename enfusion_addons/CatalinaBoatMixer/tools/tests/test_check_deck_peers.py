import contextlib
import importlib.util
import io
from pathlib import Path
from types import SimpleNamespace
import unittest

spec = importlib.util.spec_from_file_location('deck_peers', Path(__file__).resolve().parents[1] / 'Check-CBM_DeckPeers.py')
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)


class PeerTrackTests(unittest.TestCase):
    def test_impulse_between_transmitted_samples_keeps_the_one_centimetre_gate(self):
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        times = [k / 100 for k in range(5)]
        server = SimpleNamespace(times=times, bounds={'cargo': ((-1, -1, -1), (1, 1, 1))},
                                 entities=[{'@ship': (0, 0, 10 * t) + basis,
                                            'cargo': (max(0, 4 * (t - .02)), 17, 10 * t) + basis}
                                           for t in times])
        frame = {'@ship': (0, 0, .2) + basis, 'cargo': (.02, 17, .2) + basis}
        interval = check.view.playback_interval(server, .02, (20, 40, 0, 0, 20, 20, 10, 30), times)
        self.assertEqual(interval, [.01, .03])
        self.assertGreater(check.view.pose_error(server, frame, .02, pair=('cargo', 'cargo')), .01)
        self.assertLess(check.view.pose_error(server, frame, .02, pair=('cargo', 'cargo'), interval=interval), .001)
        frame['cargo'] = (.04, 17, .2) + basis
        self.assertGreater(check.view.pose_error(server, frame, .02, True, ('cargo', 'cargo'), (.01, .03)), .01)

    def test_stall_guard_preserves_other_layers_and_restores_collision(self):
        normal, suppressed = (1 << 19) | (1 << 14), 1 << 14
        actor = SimpleNamespace(freezes={0: (0, 1.1)}, server_times=[10])
        times = [9 + k / 30 for k in range(180)]
        for case in ('valid', 'never_guarded', 'never_restored', 'hit_geometry_lost', 'missing'):
            with self.subTest(case=case):
                peers = []
                for t in times:
                    mask = normal
                    if 10.1 <= t <= 11.1 or (case == 'never_restored' and t > 10.1):
                        mask = suppressed
                    if case == 'never_guarded':
                        mask = normal
                    if case == 'hit_geometry_lost' and mask == suppressed:
                        mask = 0
                    row = ('1', 1, 0, 1, 100, mask)
                    peers.append({1: row[:-1] if case == 'missing' else row})
                gate = check.view.Gate()
                with contextlib.redirect_stdout(io.StringIO()):
                    check.check_stall_collision(actor, SimpleNamespace(server_times=times, peers=peers, peer_layers=[]), gate)
                self.assertEqual(gate.failures, [] if case == 'valid' else ['peer_collision'])

    def recording(self, offset=0, delay=0, missing=False, teleport=False):
        times = [k / 30 for k in range(30 * 30)]
        basis = (1, 0, 0, 0, 1, 0, 0, 0, 1)
        frames, peers = [], []
        for t in times:
            x = t - delay + offset
            if teleport and t - delay >= 15:
                x += 10
            frame = {'@ship': (0, 0, 10 * t) + basis,
                     '@peer1_vehicle_42': (0, 0, 10 * t) + basis}
            if not missing or not 12 < t < 13:
                frame['@peer1'] = (x, 17, 10 * t) + basis
            frames.append(frame)
            peers.append({1: ('101', 1, 0, 1, 100)})
        return SimpleNamespace(times=times, server_times=times, entities=frames, peers=peers,
                               judged=lambda: range(150, len(times)))

    def verdict(self, actor, observer):
        gate = check.view.Gate()
        with contextlib.redirect_stdout(io.StringIO()):
            check.compare_player(actor, observer, 1, gate)
        return gate.failures

    def test_native_delay_passes(self):
        self.assertEqual(self.verdict(self.recording(), self.recording(delay=.2)), [])

    def test_server_clock_adjustment_does_not_shift_rendered_scene_comparison(self):
        actor, observer = self.recording(), self.recording()
        for recording, remote in ((actor, False), (observer, True)):
            recording.clocks = []
            for k, t in enumerate(recording.times):
                bias = .4 if remote and t >= 15 else 0
                pose = recording.entities[k]['@peer1']
                recording.entities[k]['@peer1'] = (4 * t,) + pose[1:]
                recording.server_times[k] = t + bias
                recording.clocks.append(((t + bias) * 1000, 0, 0, 0, t * 1000))
        self.assertEqual(self.verdict(actor, observer), [])

    def test_short_animation_among_stationary_frames_establishes_delay(self):
        actor, observer = self.recording(), self.recording()
        for recording, delay in ((actor, 0), (observer, .2)):
            for k, t in enumerate(recording.times):
                pose = recording.entities[k]['@peer1']
                recording.entities[k]['@peer1'] = (min(2, max(0, (t - delay - 15) * 3)),) + pose[1:]
        self.assertEqual(self.verdict(actor, observer), [])

    def test_observer_only_shift_fails(self):
        self.assertTrue(self.verdict(self.recording(), self.recording(offset=2)))

    def test_missing_remote_character_fails(self):
        self.assertTrue(self.verdict(self.recording(), self.recording(missing=True)))

    def test_scripted_placement_on_both_peers_passes(self):
        self.assertEqual(self.verdict(self.recording(teleport=True), self.recording(delay=.2, teleport=True)), [])

    def test_observer_only_teleport_fails(self):
        self.assertTrue(self.verdict(self.recording(), self.recording(teleport=True)))

    def test_respawn_is_not_interpolated_between_characters(self):
        recording = self.recording()
        recording.peers[301][1] = ('202', 1, 0, 1, 100)
        self.assertIsNone(check.sample(recording, 10.01, '@peer1', 1))

    def test_delayed_compartment_change_passes(self):
        actor, observer = self.recording(), self.recording(delay=.2)
        for recording, exit_at in ((actor, 15), (observer, 15.2)):
            for k, t in enumerate(recording.times):
                recording.peers[k][1] = ('101', 1, int(t < exit_at), 1, 100)
        self.assertEqual(self.verdict(actor, observer), [])

    def test_stuck_remote_compartment_state_fails(self):
        actor, observer = self.recording(), self.recording()
        for k, t in enumerate(actor.times):
            actor.peers[k][1] = ('101', 1, int(t < 15), 1, 100)
            observer.peers[k][1] = ('101', 1, 1, 1, 100)
        self.assertTrue(self.verdict(actor, observer))

    def test_final_parent_change_must_arrive_before_the_recording_ends(self):
        actor, observer = self.recording(), self.recording()
        for recording, delay in ((actor, 0), (observer, .2)):
            for k, t in enumerate(recording.times):
                recording.peers[k][1] = ('101', int(t < recording.times[-1] - .3 + delay), 0, 1, 100)
        self.assertEqual(self.verdict(actor, observer), [])
        observer.peers[-1][1] = ('101', 1, 0, 1, 100)
        self.assertTrue(self.verdict(actor, observer))

    def test_transient_detachment_recovers_to_the_final_state(self):
        actor, observer = self.recording(), self.recording(delay=.2)
        for recording, delay in ((actor, 0), (observer, .2)):
            for k, t in enumerate(recording.times):
                recording.peers[k][1] = ('101', int(t - delay < 15), int(t - delay >= 15.1), 1, 100)
        self.assertEqual(self.verdict(actor, observer), [])
        for row in observer.peers:
            row[1] = ('101', 1, 0, 1, 100)
        self.assertTrue(self.verdict(actor, observer))


if __name__ == '__main__':
    unittest.main()
