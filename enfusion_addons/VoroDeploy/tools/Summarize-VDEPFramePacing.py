"""Correlate opt-in worker/job timings by actual engine frame, preserving order."""
import argparse
import collections
import json
import re
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('run', type=Path)
parser.add_argument('--expect-yield', action='store_true')
args = parser.parse_args()
lines = (args.run / 'server/logs/console.log').read_text(encoding='utf-8-sig', errors='replace').splitlines()
fields = re.compile(r'(\w+)=([^\s\']*)')
operations = []
request_sessions = {}
fills = []
for index, line in enumerate(lines):
    if 'VDEP_SPAWN event=placement_attempt ' in line:
        row = dict(fields.findall(line))
        request_sessions[row['requestId']] = int(row['session'])
    if 'AL_POPULATION event=starting_population_ready ' in line:
        fills.append(dict(fields.findall(line)))
    if 'VDEP_SPAWN_PERF event=worker ' not in line and 'VDEP_SPAWN_PERF event=materialization_job ' not in line:
        continue
    row = dict(fields.findall(line))
    row.update(index=index, frame=int(row['frame']), durationMs=float(row['durationMs']))
    operations.append(row)

by_frame = collections.defaultdict(list)
for row in operations:
    by_frame[row['frame']].append(row)
jobs = [row for row in operations if row['event'] == 'materialization_job']
for job in jobs:
    job['session'] = request_sessions.get(job['requestId'])
    later = [row for row in by_frame[job['frame']] if row['event'] == 'worker' and row['index'] > job['index']]
    job['followingWorkers'] = len(later)
    job['followingWorkerMs'] = sum(row['durationMs'] for row in later)

def frame_summary(frames):
    costs = sorted(row['serviceMs'] for row in frames)
    return {
        'maximumServiceWorkInOneFrameMs': max(costs, default=0),
        'p95ActiveFrameServiceMs': costs[int((len(costs)-1)*.95)] if costs else 0,
        'maximumJobsInOneFrame': max((row['jobs'] for row in frames), default=0),
        'activeFrames': len(frames),
    }

def summarize(rows):
    expensive = [row for row in rows if row['durationMs'] >= 8]
    return {
        'jobs': len(rows), 'expensiveJobs': len(expensive),
        'maximumJobMs': max((row['durationMs'] for row in rows), default=0),
        'expensiveJobsWithLaterWorkerInSameFrame': sum(row['followingWorkers'] > 0 for row in expensive),
        'maximumWorkerMsAddedAfterExpensiveJob': max((row['followingWorkerMs'] for row in expensive), default=0),
        'cheapJobsWithLaterWorkerInSameFrame': sum(row['durationMs'] < 8 and row['followingWorkers'] > 0 for row in rows),
        'deferredJobs': sum(row.get('deferred') == '1' for row in rows),
    }

frames = [dict(frame=frame, serviceMs=sum(row['durationMs'] for row in rows),
               sessions=sorted(set(request_sessions.get(row['requestId'], -1) for row in rows)),
               jobs=sum(row['event'] == 'materialization_job' for row in rows), operations=rows)
          for frame, rows in by_frame.items()]
summary = summarize(jobs)
summary.update(frame_summary(frames))
issues = []
if not jobs:
    issues.append('No per-job telemetry found')
if args.expect_yield:
    if not summary['expensiveJobs']:
        issues.append('No expensive jobs exercised the cutoff')
    if summary['expensiveJobsWithLaterWorkerInSameFrame']:
        issues.append('Selection continued in a frame after an expensive job')
    if summary['deferredJobs'] != summary['expensiveJobs']:
        issues.append('Yield decisions disagree with the fixed 8 ms cutoff')
if summary['maximumJobsInOneFrame'] > 1:
    issues.append('More than one staged materialization job in a frame')
report = {
    'run': str(args.run), 'issues': issues, 'summary': summary,
    'rounds': [dict(session=int(fill['sequence']), fillMs=int(fill['waveElapsedMs']),
                    **summarize([row for row in jobs if row['session'] == int(fill['sequence'])]),
                    **frame_summary([row for row in frames if int(fill['sequence']) in row['sessions']])) for fill in fills],
    'expensiveJobs': [row for row in jobs if row['durationMs'] >= 8],
    'slowestServiceFrames': sorted(frames, key=lambda row: row['serviceMs'], reverse=True)[:12],
    'limits': ['Timings have millisecond resolution.', 'Service timings exclude other engine work and opt-in print overhead.',
               'One process-cold round plus repeated warm rounds; OS/file cache is not cleared.'],
}
output = args.run / 'frame-pacing-validation.json'
output.write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
print(json.dumps({key: report[key] for key in ['issues', 'summary', 'rounds']}, indent=2))
print(f'Full report: {output}')
raise SystemExit(bool(issues))
