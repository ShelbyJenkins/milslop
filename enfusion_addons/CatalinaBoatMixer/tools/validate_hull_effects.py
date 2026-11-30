"""Camera-free CBM hull telemetry validation; optional calibrated diagnostic masks.

Does not launch the engine. Exit 0 pass, 1 failure, 2 incomplete evidence.
Visual thresholds are provisional until an appearance reference is approved.
"""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import re
import statistics
from collections import deque

from validate_foam import check, status

PHASES = ('ahead', 'ahead_left', 'ahead_right', 'astern', 'astern_left', 'astern_right')
FIELDS = re.compile(r'(\w+)=(<[^>]*>|\S+)')


def read_log(path):
    text = Path(path).read_text(encoding='utf-8-sig', errors='replace')
    if text.count('CBM_HULL_BEGIN ') != 1:
        raise ValueError('Supply exactly one hull validation run per log')
    samples, sources = [], {}
    required = {'t', 'mode', 'speed', 'wet', 'enabled', 'reverse', 'birth', 'count',
                'retired', 'yaw', 'rudder', 'start_mps', 'beam', 'length'}
    source_fields = {'t', 'index', 'birth', 'requested', 'life', 'count', 'contact', 'blocked', 'margin'}
    for line in text.splitlines():
        tag = 'CBM_HULL_SOURCE ' if 'CBM_HULL_SOURCE ' in line else 'CBM_HULL '
        if tag not in line:
            continue
        row = dict(FIELDS.findall(line.split(tag, 1)[1]))
        for key in source_fields if tag == 'CBM_HULL_SOURCE ' else required:
            if key not in row:
                raise ValueError(f'Missing telemetry field: {key}')
            row[key] = float(row[key])
            if not math.isfinite(row[key]):
                raise ValueError(f'Non-finite telemetry field: {key}')
        if tag == 'CBM_HULL_SOURCE ':
            for key in ('source', 'anchor'):
                row[key] = tuple(float(v) for v in row[key].strip('<>').split(','))
                if len(row[key]) != 3 or not all(map(math.isfinite, row[key])):
                    raise ValueError('Invalid source vector')
            bucket = sources.setdefault(row['t'], [])
            if any(s['index'] == row['index'] for s in bucket):
                raise ValueError('Duplicate source sample')
            bucket.append(row)
        else:
            if row.get('phase') not in PHASES + ('coast', 'disabled') or row['mode'] not in (1, 2):
                raise ValueError('Invalid phase or mode')
            if samples and row['t'] <= samples[-1]['t']:
                raise ValueError('Sample times must increase')
            row['sources'] = sources.pop(row['t'], [])
            samples.append(row)
    if sources:
        raise ValueError('Source records without a matching hull sample')
    if len({r['mode'] for r in samples}) > 1:
        raise ValueError('Do not combine mist and wake runs')
    return samples, 'CBM_HULL_END complete=1' in text


def analyze(rows, complete, dry=False):
    checks = [check('samples', bool(rows))]
    if not rows:
        return checks
    checks.append(check('sampling', all(0 < b['t']-a['t'] <= .75 for a, b in zip(rows, rows[1:]))))
    capacity = 240 if rows[0]['mode'] == 1 else 300
    checks.append(check('valid_measurements', all(r['beam'] > 0 and r['length'] > 0 and r['retired'] >= 0 and r['birth'] >= 0 for r in rows)))
    expected_sources = 2 if rows[0]['mode'] == 1 else 4
    peak = max(r['count']+r['retired'] for r in rows)
    checks.append(check('particle_budget', peak <= 1600, peak, 1600))
    checks.append(check('native_capacity', all(0 <= s['count'] < capacity for r in rows for s in r['sources'])))
    checks.append(check('counts_match', all(r['count'] == sum(s['count'] for s in r['sources']) for r in rows)))
    checks.append(check('births_match', all(abs(s['birth']-s['requested']) <= max(.1, s['requested']*.05)
                                           for r in rows for s in r['sources'])))
    checks.append(check('birth_totals', all(abs(r['birth']-sum(s['birth'] for s in r['sources'])) < .1 for r in rows)))
    checks.append(check('outward_margin', all(s['margin'] >= 0 for r in rows for s in r['sources'] if s['birth'] > 0)))
    checks.append(check('source_gating', all(s['birth'] == 0 for r in rows for s in r['sources']
                                            if not s['contact'] or s['blocked'])))
    # A sample can straddle a component update; require two consecutive gated samples.
    checks.append(check('water_and_switch_gating', all(b['birth'] == 0 for a, b in zip(rows, rows[1:])
                  if (not a['wet'] and not b['wet']) or (not a['enabled'] and not b['enabled']))))
    moving = [r for r in rows if r['enabled'] and abs(r['speed']) > r['start_mps'] + .1]
    checks.append(check('direction_from_velocity', all(bool(r['reverse']) == (r['speed'] < 0) for r in moving)))
    gaps = [math.hypot(s['source'][0]-s['anchor'][0], s['source'][2]-s['anchor'][2]) for r in rows for s in r['sources']]
    checks.append(check('source_connection', all(g <= .5 for g in gaps), max(gaps, default=None), .5))
    checks.append(check('short_lifetime', all(0 < s['life'] <= 1.61 for r in rows for s in r['sources'])))
    if dry:
        checks.append(check('dry_segment', rows[-1]['t']-rows[0]['t'] >= 5 and all(not r['wet'] and r['enabled'] for r in rows)))
        checks.append(check('dry_no_particles', all(r['birth'] == r['count'] == r['retired'] == 0 for r in rows[2:])))
        return checks
    checks.append(check('completed', complete))
    for phase in PHASES:
        leg = [r for r in rows if r['phase'] == phase]
        # Judge the last ten seconds; do not credit a turn command without actual yaw.
        tail = [r for r in leg if r['t'] >= leg[-1]['t'] - 10] if leg else []
        warmed = len(tail) >= 30 and tail[-1]['t']-tail[0]['t'] >= 9
        checks.append(check(phase+'_window', True if warmed else None))
        if not warmed:
            continue
        direction = -1 if phase.startswith('astern') else 1
        checks.append(check(phase+'_moving', all(r['wet'] and r['speed']*direction > r['start_mps'] for r in tail)))
        checks.append(check(phase+'_emitters', all(len(r['sources']) == expected_sources for r in tail)))
        for index in range(expected_sources):
            lane = [s for r in tail for s in r['sources'] if s['index'] == index]
            # Some intermittent wave exposure is allowed; a missing side cannot pass.
            checks.append(check(f'{phase}_source_{index}_production', bool(lane) and
                                sum(s['birth'] > 0 for s in lane)/len(tail) >= .7 and
                                sum(s['count'] for s in lane) > 0))
            if lane:
                demand = statistics.mean(s['birth']*s['life'] for s in lane)
                actual = statistics.mean(s['count'] for s in lane)
                checks.append(check(f'{phase}_source_{index}_population', abs(actual-demand) <= max(3, demand*.4), actual, demand))
        if '_' in phase:
            checks.append(check(phase+'_turn_exercised', statistics.mean(abs(r['yaw']) for r in tail) >= .002))
    for prefix in ('ahead', 'astern'):
        left = [r['yaw'] for r in rows if r['phase'] == prefix+'_left']
        right = [r['yaw'] for r in rows if r['phase'] == prefix+'_right']
        checks.append(check(prefix+'_opposite_turns', statistics.median(left)*statistics.median(right) < 0 if left and right else None))
    disabled = [r for r in rows if r['phase'] == 'disabled']
    drained = [r for r in disabled if r['t'] >= disabled[0]['t'] + 3] if disabled else []
    checks.append(check('disabled_drain', all(r['birth'] == r['count'] == r['retired'] == 0 for r in drained) if drained else None))
    checks.append(check('coast_observed', True if any(r['phase'] == 'coast' for r in rows) else None))
    return checks


def mask_metrics(effect, hull, region, sources, ppm):
    """Diagnostic masks include particles hidden by the hull, unlike ordinary captures."""
    if effect.size != hull.size or effect.size != region.size or ppm < 2 or not math.isfinite(ppm):
        raise ValueError('Masks must match and calibration must be >=2 pixels/metre')
    masks = [list(m.convert('L').getdata()) for m in (effect, hull, region)]
    if any(v not in (0, 255) for data in masks for v in data):
        raise ValueError('Masks must be binary')
    e, h, r = masks
    width, height = effect.size
    pixels = [(i % width, i // width) for i, v in enumerate(e) if v]
    area = sum(v > 0 for v in r)
    if not area or not sources or any(len(p) != 2 or not all(math.isfinite(v) for v in p) or
                                      not (0 <= p[0] < width and 0 <= p[1] < height) for p in sources):
        raise ValueError('Need a nonempty review region and calibrated source points inside the image')
    gaps = [min((math.hypot(x-sx, y-sy)/ppm for x, y in pixels), default=None) for sx, sy in sources]
    return dict(particles_pixels=len(pixels), overlap_fraction=sum(bool(a and b) for a, b in zip(e, h))/max(1, len(pixels)),
                coverage=sum(bool(a and b) for a, b in zip(e, r))/area, source_gaps_m=gaps)


def connected_wake_fraction(effect, sources, ppm):
    """Fraction connected to a hull source with at most ~0.5m gaps (pixel-quantized).

    Dilation bridges small gaps before flood fill; distant detached stamps aren't credited.
    Mist intentionally doesn't use this criterion: separated droplets are expected.
    """
    from PIL import ImageFilter
    width, height = effect.size
    radius = max(1, round(ppm*.25))
    dilated = list(effect.convert('L').filter(ImageFilter.MaxFilter(radius*2+1)).getdata())
    original = list(effect.convert('L').getdata())
    visited = bytearray(width*height)
    queue = deque()
    for sx, sy in sources:
        reach = math.ceil(ppm*.5)
        for y in range(max(0, int(sy)-reach), min(height, int(sy)+reach+1)):
            for x in range(max(0, int(sx)-reach), min(width, int(sx)+reach+1)):
                i = y*width+x
                if dilated[i] and not visited[i] and math.hypot(x-sx, y-sy) <= reach:
                    visited[i] = 1
                    queue.append(i)
    while queue:
        i = queue.popleft()
        x, y = i % width, i // width
        for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            nx, ny = x+dx, y+dy
            if 0 <= nx < width and 0 <= ny < height:
                n = ny*width+nx
                if dilated[n] and not visited[n]:
                    visited[n] = 1
                    queue.append(n)
    return sum(bool(v and visited[i]) for i, v in enumerate(original))/max(1, sum(bool(v) for v in original))


def analyze_visual(path, rows):
    from PIL import Image
    path = Path(path)
    manifest = json.loads(path.read_text())
    if manifest.get('schema') != 1:
        raise ValueError('Unsupported visual manifest')
    checks, metrics, seen = [], [], set()
    for frame in manifest.get('frames', []):
        time = float(frame['time_s'])
        phase = frame['phase']
        if not math.isfinite(time) or phase not in PHASES:
            raise ValueError('Invalid frame time or phase')
        files = [path.parent/frame[key] for key in ('effect_mask', 'hull_mask', 'region_mask')]
        if files[0].resolve() in seen:
            raise ValueError('Do not reuse one frame as temporal evidence')
        seen.add(files[0].resolve())
        if frame.get('calibration') != 'top_down_water_plane' or frame.get('unoccluded_effect_mask') is not True:
            raise ValueError('Supply calibrated, unoccluded effect-only diagnostic masks')
        nearest = min(rows, key=lambda r: abs(r['t']-time)) if rows else None
        checks.append(check(f'{time}_telemetry_match', nearest is not None and abs(nearest['t']-time) <= .75 and nearest['phase'] == phase))
        if nearest and len(frame['sources_px']) != (2 if nearest['mode'] == 1 else 4):
            raise ValueError('Supply every active hull source')
        with Image.open(files[0]) as e, Image.open(files[1]) as h, Image.open(files[2]) as region:
            measured = mask_metrics(e, h, region, frame['sources_px'], float(frame['pixels_per_metre']))
            if nearest and nearest['mode'] == 2:
                measured['connected_fraction'] = connected_wake_fraction(e, frame['sources_px'], float(frame['pixels_per_metre']))
                checks.append(check(f'{time}_wake_continuity', measured['connected_fraction'] >= .7))
        checks.extend([check(f'{time}_visible', measured['particles_pixels'] > 0),
                       check(f'{time}_hull_overlap', measured['overlap_fraction'] <= .001),
                       check(f'{time}_light_coverage', 0 < measured['coverage'] <= .35),
                       check(f'{time}_source_gaps', all(g is not None and g <= .5 for g in measured['source_gaps_m']))])
        metrics.append(dict(time_s=time, phase=phase, **measured))
    for phase in PHASES:
        times = {f['time_s'] for f in metrics if f['phase'] == phase}
        checks.append(check(phase+'_visual_frames', True if len(times) >= 3 and max(times)-min(times) >= 2 else None))
    # A binary silhouette cannot distinguish wet spray from smoke or a flat texture.
    checks.append(check('reviewed_oblique_appearance', True if manifest.get('oblique_reference_approved') is True else None))
    checks.append(check('appearance_thresholds_approved', True if manifest.get('appearance_limits_approved') is True else None))
    return checks, metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--log', required=True)
    parser.add_argument('--dry-log')
    parser.add_argument('--visual')
    parser.add_argument('--out', required=True)
    args = parser.parse_args()
    try:
        rows, complete = read_log(args.log)
        checks = analyze(rows, complete)
        if args.dry_log:
            dry_rows, dry_complete = read_log(args.dry_log)
            checks += [dict(c, check='dry_'+c['check']) for c in analyze(dry_rows, dry_complete, dry=True)]
            checks.append(check('dry_mode_matches', bool(rows and dry_rows) and rows[0]['mode'] == dry_rows[0]['mode']))
            checks.append(check('dry_hull_matches', bool(rows and dry_rows) and all(abs(rows[0][k]-dry_rows[0][k]) <= rows[0][k]*.02 for k in ('beam', 'length'))))
        else:
            checks.append(check('dry_evidence', None))
        metrics = []
        if args.visual:
            visual, metrics = analyze_visual(args.visual, rows)
            checks += visual
        else:
            checks.append(check('visual_evidence', None))
        phases = {}
        for phase in PHASES + ('coast', 'disabled'):
            leg = [r for r in rows if r['phase'] == phase]
            if leg:
                phases[phase] = dict(samples=len(leg), start_s=leg[0]['t'], end_s=leg[-1]['t'],
                                     speed_min_mps=min(r['speed'] for r in leg), speed_max_mps=max(r['speed'] for r in leg),
                                     peak_particles=max(r['count']+r['retired'] for r in leg))
        result = dict(status=status(checks), checks=checks, phases=phases, frames=metrics)
    except (ValueError, KeyError, TypeError, OSError) as error:
        result = dict(status='unverified', error=str(error))
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out/'report.json').write_text(json.dumps(result, indent=2, allow_nan=False)+'\n')
    lines = [result['status']] + [f"{c['status']}: {c['check']}" for c in result.get('checks', [])]
    if 'error' in result:
        lines.append(result['error'])
    (out/'report.txt').write_text('\n'.join(lines)+'\n')
    print('\n'.join(lines))
    return {'pass': 0, 'fail': 1, 'unverified': 2}[result['status']]


if __name__ == '__main__':
    raise SystemExit(main())
