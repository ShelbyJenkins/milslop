"""Check Nobody's Sea material templates or measure a captured water-height series."""

import argparse
from bisect import bisect_left
import csv
import json
import math
from pathlib import Path
import re
import sys


CONTROLLER = Path(__file__).resolve().parents[1] / "addon/Prefabs/NS_SeaStateController.et"
BAND_UPPER = (0, 0.1, 0.5, 1.25, 2.5, 4, 6, 9, 14, math.inf)
BAND_NAMES = ("Calm (glassy)", "Calm (rippled)", "Smooth", "Slight", "Moderate", "Rough",
              "Very rough", "High", "Very high", "Phenomenal")


def templates(path):
    root = path.resolve().parent.parent
    source = path.read_text(encoding="utf-8-sig")
    rows = []
    for block in re.findall(r'(?ms)^    NS_SeaStateTemplate "\{[0-9A-Fa-f]+\}" \{\n.*?^    \}', source):
        code = re.search(r"(?m)^\s*m_iCode\s+(\d+)", block)
        row = {"Code": int(code[1]) if code else 0}
        for kind, fields in (("Simulation", {"Wind": "OceanWindSpeed", "Amplitude": "OceanAmplitude",
                                              "Choppiness": "OceanChoppyParam", "Foam": "OceanFoamTreshold"}),
                             ("Surface", {"Scattering": "ScatteringVisibility"})):
            ref = re.search(r'm_r' + kind + r'Preset\s+"\{[0-9A-Fa-f]+\}([^"\n]+)"', block)
            if not ref:
                raise ValueError(f"State {row['Code']} lacks its {kind} material selector")
            material = (root / ref[1]).resolve()
            if not material.is_relative_to(root):
                raise ValueError(f"Preset escapes the add-on: {material}")
            text = material.read_text(encoding="utf-8-sig")
            for name, key in fields.items():
                match = re.search(r"(?m)^\s*" + key + r"\s+([^\s{}]+)", text)
                row[name] = float(match[1]) if match else None  # omitted defaults resolve in the engine
        rows.append(row)
    if sorted(row["Code"] for row in rows) != list(range(10)):
        raise ValueError(f"Expected one template for each code 0-9 in {path}")
    return rows


def variance(samples):
    if len(samples) < 2:
        raise ValueError("At least two water-height samples are required")
    mean = m2 = 0.0
    for count, (_, height) in enumerate(samples, 1):
        delta = height - mean
        mean += delta / count
        m2 += delta * (height - mean)
    return mean, 4 * math.sqrt(max(0., m2 / len(samples)))


def measure(path, requested):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        samples = [(float(row["time_s"]), float(row["height_m"])) for row in csv.DictReader(stream)]
    if not all(math.isfinite(value) for sample in samples for value in sample):
        raise ValueError("Non-finite wave sample")
    mean, hs = variance(samples)
    duration = samples[-1][0] - samples[0][0]
    gaps = [b[0] - a[0] for a, b in zip(samples, samples[1:])]
    if min(gaps) <= 0:
        raise ValueError("Water-height timestamps must increase")
    middle = samples[0][0] + duration / 2
    _, first = variance([s for s in samples if s[0] < middle])
    _, second = variance([s for s in samples if s[0] >= middle])
    difference = abs(first - second) / max(0.000001, hs)
    state, first_state, second_state = (bisect_left(BAND_UPPER, value) for value in (hs, first, second))
    heights, periods = [], []
    start = None
    minimum = maximum = mean
    for (t0, h0), (t1, h1) in zip(samples, samples[1:]):
        if h0 <= mean < h1:
            crossing = t0 + (mean - h0) / (h1 - h0) * (t1 - t0)
            if start is not None:
                heights.append(maximum - minimum)
                periods.append(crossing - start)
            start = crossing
            minimum = maximum = mean
        if start is not None:
            minimum, maximum = min(minimum, h1), max(maximum, h1)
    if duration < 179.5:
        quality = "SCREENING ONLY"
    elif max(gaps) > 0.5 or len(gaps) / duration < 8:
        quality = "SPARSE SAMPLING"
    elif state and len(heights) < 20:
        quality = "TOO FEW WAVES"
    elif difference > 0.15:
        quality = "UNSTABLE HEIGHT"
    elif state != first_state or state != second_state:
        quality = "CATEGORY BOUNDARY"
    elif state != requested:
        quality = "WRONG HEIGHT BAND"
    else:
        quality = "SUPPORTED AT STATION"
    top = sorted(heights, reverse=True)[:math.ceil(len(heights) / 3)]
    return dict(HsMetres=hs, MeasuredState=state, HeightValidation=quality, Samples=len(samples),
                SampledSeconds=duration, MaxGapSeconds=max(gaps), FirstHalfHs=first, SecondHalfHs=second,
                HalfDifferencePercent=100 * difference, FirstHalfState=first_state, SecondHalfState=second_state,
                CompleteWaves=len(heights), H13Metres=sum(top) / len(top) if top else None,
                LargestWaveMetres=max(heights, default=None), MeanCrossingPeriodSeconds=sum(periods) / len(periods) if periods else None,
                MeanWaterLevel=mean, Series=str(path))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command")
    commands.add_parser("templates").add_argument("prefab", type=Path)
    commands.add_parser("bands")
    waves = commands.add_parser("waves")
    waves.add_argument("csv", type=Path)
    waves.add_argument("state", type=int, choices=range(10))
    args = parser.parse_args()
    try:
        if args.command == "waves":
            print(json.dumps(measure(args.csv, args.state), allow_nan=False))
        elif args.command == "bands":
            print(json.dumps([dict(Name=name, Lower=BAND_UPPER[code - 1] if code else 0,
                                   Upper=upper if math.isfinite(upper) else None)
                              for code, (name, upper) in enumerate(zip(BAND_NAMES, BAND_UPPER))]))
        elif args.command == "templates":
            print(json.dumps(templates(args.prefab), allow_nan=False))
        else:
            print(f"Validated {len(templates(CONTROLLER))} sea-state material pairs.")
    except (OSError, KeyError, TypeError, ValueError) as error:
        sys.exit(str(error))
