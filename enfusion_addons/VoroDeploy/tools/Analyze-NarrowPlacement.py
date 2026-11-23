"""Measure the authored 6 x 48 m fixture; requires numpy (matplotlib for --plot).

The 5 cm scan and greedy additions are geometric lower bounds, not a maximum
packing proof. Native VDEP_NARROW_GAPS records independently validate reference
seats against settled bodies and the engine's physical checks.
"""
import argparse
import re, json
from pathlib import Path
import numpy as np

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('logs', nargs='+', type=Path)
parser.add_argument('--plot', type=Path)
parser.add_argument('--trial', type=int, default=2, help='Trial used in each plot panel')
args = parser.parse_args()
panels = []
for filename in args.logs:
    text = Path(filename).read_text(encoding='utf-8-sig', errors='replace')
    if 'VDEP_BATCH_BENCH event=complete schema=1 result=complete' not in text:
        raise ValueError(f'Incomplete/invalid measurement matrix: {filename}')
    trials = {}
    for line in text.splitlines():
        if 'event=placement_attempt' not in line or 'outcome=committed ' not in line:
            continue
        fields = dict(re.findall(r'(\w+)=([^\s]+)', line))
        if fields['team'] != 'narrow':
            continue
        xyz = [float(v) for v in fields['position'].strip('<>').split(',')]
        trials.setdefault(int(fields['session']), []).append([xyz[0], xyz[2]])
    for trial, selected in trials.items():
        settled = re.findall(rf'VDEP_BATCH_POSITION trial={trial} ordinal=\d+ selected=<[^>]+> settled=<([^>]+)>', text)
        points = np.array([[float(p.split(',')[0]), float(p.split(',')[2])] for p in settled] or selected)
        if len(points) < 2:
            raise ValueError('At least two committed actors are needed')
        xs, zs = np.meshgrid(np.linspace(125.75, 130.25, 91), np.linspace(168.75, 215.25, 931))
        grid = np.column_stack((xs.ravel(), zs.ravel()))
        distance = np.min(np.sum((grid[:, None, :] - points[None, :, :]) ** 2, axis=2), axis=1)
        empty_count = int(np.sum(distance >= 1.25**2))
        widest = float(np.sqrt(distance.max()))
        witness = grid[np.argmax(distance)].tolist()
        # Constructive lower bound, not a proof of maximum packing capacity.
        additions = []
        while distance.max() >= 1.25**2:
            p = grid[np.argmax(distance)]
            additions.append(p.tolist())
            distance = np.minimum(distance, np.sum((grid-p)**2,axis=1))
        ref = np.array([[125.75+1.5*x,168.75+1.5*z] for z in range(32) for x in range(4)])
        ref_free = np.min(np.sum((ref[:,None,:]-points[None,:,:])**2,axis=2),axis=1) >= 1.25**2
        pair_sq = np.sum((points[:,None,:]-points[None,:,:])**2,axis=2)
        np.fill_diagonal(pair_sq, np.inf)
        native = re.search(rf'VDEP_NARROW_GAPS trial={trial} checked=128 exactValid=(\d+)', text)
        print(json.dumps(dict(file=str(filename),trial=trial,placed=len(points),settled=bool(settled),
            geometricFreeGridPoints=empty_count,geometricFreePercent=round(100*empty_count/len(grid),2),
            widestGapCentre=witness,nearestActorDistance=round(widest,3),
            unblockedReferenceSeats=int(ref_free.sum()),additionalGreedySeats=len(additions),
            minimumPairDistance=round(float(np.sqrt(pair_sq.min())),4),
            nativeAdditionalReferenceSeats=int(native[1]) if native else None)))
        if trial == args.trial:
            mode = re.search(r'event=started[^\n]*placement=(\w+)', text)
            label = {'disc': 'Previous search', 'reference': 'Reference layout',
                     'generated': 'Improved search'}.get(mode[1] if mode else '', 'Previous search')
            panels.append((label, points, ref[ref_free]))

if args.plot:
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.patches import Rectangle
    if not panels:
        raise ValueError('Selected plot trial was not found')
    fig, axes = plt.subplots(1, len(panels), figsize=(3*len(panels), 10), squeeze=False)
    for ax, (name, points, free) in zip(axes[0], panels):
        ax.add_patch(Rectangle((-3,-24),6,48,facecolor='#f3f5f7',edgecolor='#52606d'))
        ax.add_patch(Rectangle((-2.25,-23.25),4.5,46.5,fill=False,edgecolor='#99a6b5',linestyle='--'))
        ax.scatter(points[:,0]-128,points[:,1]-192,s=13,color='#276eb4',label='Placed actor')
        if len(free):
            ax.scatter(free[:,0]-128,free[:,1]-192,s=28,marker='+',color='#cf5a24',label='Geometric gap witness')
        ax.set(xlim=(-3.5,3.5),ylim=(-25,25),xlabel='Width (m)',ylabel='Length (m)')
        ax.set_title(f'{name}\n{len(points)} placed',fontsize=10)
        ax.set_aspect('equal')
        ax.legend(loc='upper center',bbox_to_anchor=(.5,-.06),fontsize=8)
    fig.suptitle('Narrow strip: unchanged 0.75 m boundary clearance',fontsize=12)
    fig.tight_layout(rect=(0,.03,1,.96))
    args.plot.parent.mkdir(parents=True,exist_ok=True)
    fig.savefig(args.plot,dpi=160)
