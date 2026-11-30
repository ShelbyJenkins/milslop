import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import validate_hull_effects as hull


def fixture(mode=1):
    rows = []
    for phase_index, phase in enumerate(hull.PHASES + ('coast', 'disabled')):
        for step in range(81):
            disabled = phase == 'disabled'
            reverse = phase.startswith('astern') or phase == 'coast'
            sources = []
            if not disabled:
                for index in range(2 if mode == 1 else 4):
                    sources.append(dict(index=index, birth=50, requested=50, life=.2, count=10,
                                        contact=1, blocked=0, margin=.4, source=(index+.1, 0, 0), anchor=(index, 0, 0)))
            rows.append(dict(t=phase_index*20.25+step*.25, phase=phase, mode=mode,
                             speed=-5 if reverse else 5, wet=1, enabled=int(not disabled),
                             reverse=int(reverse), birth=50*len(sources), count=10*len(sources),
                             retired=0, yaw=-.02 if phase.endswith('left') else .02 if phase.endswith('right') else 0,
                             rudder=-.7 if phase.endswith('left') else .7 if phase.endswith('right') else 0,
                             start_mps=.55, beam=2.66, length=7, sources=sources))
    return rows


class HullValidationTests(unittest.TestCase):
    def fails(self, rows, name):
        checks = {c['check']: c['status'] for c in hull.analyze(rows, True)}
        self.assertEqual(checks[name], 'fail')

    def test_complete_mist_and_wake_mechanics(self):
        for mode in (1, 2):
            checks = hull.analyze(fixture(mode), True)
            self.assertEqual(hull.status(checks), 'pass', checks)

    def test_empty_and_incomplete_are_not_passes(self):
        self.assertNotEqual(hull.status(hull.analyze([], False)), 'pass')
        self.assertNotEqual(hull.status(hull.analyze(fixture()[:30], False)), 'pass')

    def test_no_sources_cannot_pass_clearance_by_silence(self):
        rows = fixture()
        for r in rows:
            r.update(sources=[], count=0, birth=0)
        self.fails(rows, 'ahead_emitters')

    def test_one_side_starved(self):
        rows = fixture()
        for r in rows:
            if r['sources']:
                r['sources'][0]['count'] = 0
                r['count'] -= 10
        self.fails(rows, 'ahead_source_0_production')

    def test_native_rate_clipping(self):
        rows = fixture()
        rows[0]['sources'][0]['birth'] = 2
        self.fails(rows, 'births_match')

    def test_hull_sweeps_faster_than_effect(self):
        rows = fixture()
        rows[0]['sources'][0]['margin'] = -.1
        self.fails(rows, 'outward_margin')

    def test_blocked_source_emits(self):
        rows = fixture()
        rows[0]['sources'][0]['blocked'] = 1
        self.fails(rows, 'source_gating')

    def test_wrong_end_during_reverse(self):
        rows = fixture()
        for r in rows:
            r['reverse'] = 0
        self.fails(rows, 'direction_from_velocity')

    def test_turn_command_without_turning(self):
        rows = fixture()
        for r in rows:
            r['yaw'] = 0
        self.fails(rows, 'ahead_left_turn_exercised')

    def test_same_turn_direction_both_legs(self):
        rows = fixture()
        for r in rows:
            r['yaw'] = abs(r['yaw'])
        self.fails(rows, 'ahead_opposite_turns')

    def test_retired_particles_must_drain(self):
        rows = fixture()
        rows[-1]['retired'] = 10
        self.fails(rows, 'disabled_drain')

    def test_dry_emission_rejected(self):
        rows = fixture()[:30]
        for r in rows:
            r['wet'] = 0
        checks = hull.analyze(rows, False, dry=True)
        self.assertEqual(hull.status(checks), 'fail')

    def test_missing_samples(self):
        rows = fixture()
        del rows[20:30]
        self.fails(rows, 'sampling')

    def test_far_source(self):
        rows = fixture()
        rows[0]['sources'][0]['source'] = (3, 0, 0)
        self.fails(rows, 'source_connection')

    def test_log_roundtrip(self):
        rows = fixture()
        lines = ['CBM_HULL_BEGIN boat=Test mode=1']
        for row in rows:
            for source in row['sources']:
                fields = dict(source, t=row['t'])
                for key in ('source', 'anchor'):
                    fields[key] = '<'+','.join(map(str, fields[key]))+'>'
                lines.append('CBM_HULL_SOURCE '+' '.join(f'{k}={v}' for k, v in fields.items()))
            lines.append('CBM_HULL '+' '.join(f'{k}={v}' for k, v in row.items() if k != 'sources'))
        lines.append('CBM_HULL_END complete=1')
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)/'script.log'
            p.write_text('\n'.join(lines))
            parsed, completed = hull.read_log(p)
            self.assertEqual(hull.status(hull.analyze(parsed, completed)), 'pass')
            p.write_text('\n'.join(lines).replace('margin=0.4', 'margin=nan', 1))
            with self.assertRaises(ValueError):
                hull.read_log(p)

    def masks(self):
        effect = Image.new('L', (100, 100))
        hull_mask = Image.new('L', (100, 100))
        region = Image.new('L', (100, 100), 255)
        ImageDraw.Draw(hull_mask).rectangle((0, 0, 99, 19), fill=255)
        ImageDraw.Draw(effect).rectangle((20, 21, 25, 50), fill=255)
        ImageDraw.Draw(effect).rectangle((75, 21, 80, 50), fill=255)
        return effect, hull_mask, region

    def test_connected_light_masks(self):
        metrics = hull.mask_metrics(*self.masks(), [(22, 20), (78, 20)], 10)
        self.assertEqual(metrics['overlap_fraction'], 0)
        self.assertLess(metrics['coverage'], .35)
        self.assertLess(max(metrics['source_gaps_m']), .5)

    def test_blank_is_not_visual_success(self):
        e, h, r = self.masks()
        e.paste(0, (0, 0, 100, 100))
        metrics = hull.mask_metrics(e, h, r, [(22, 20)], 10)
        self.assertEqual(metrics['particles_pixels'], 0)
        self.assertEqual(metrics['source_gaps_m'], [None])

    def test_intrusion_and_detached_source(self):
        e, h, r = self.masks()
        ImageDraw.Draw(e).rectangle((20, 10, 25, 20), fill=255)
        metrics = hull.mask_metrics(e, h, r, [(50, 80)], 10)
        self.assertGreater(metrics['overlap_fraction'], .001)
        self.assertGreater(metrics['source_gaps_m'][0], .5)

    def test_unapproved_visuals_stay_unverified(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)/'visual.json'
            p.write_text(json.dumps(dict(schema=1, frames=[])))
            checks, _ = hull.analyze_visual(p, fixture())
            self.assertEqual(hull.status(checks), 'unverified')

    def test_detached_wake_stamps_are_not_continuity(self):
        e, _, _ = self.masks()
        self.assertEqual(hull.connected_wake_fraction(e, [(22, 20), (78, 20)], 10), 1)
        ImageDraw.Draw(e).rectangle((5, 70, 95, 95), fill=255)
        self.assertLess(hull.connected_wake_fraction(e, [(22, 20), (78, 20)], 10), .7)


if __name__ == '__main__':
    unittest.main()
