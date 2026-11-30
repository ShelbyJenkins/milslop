"""Compare the four matching physics-on/off server and client PM_BENCH logs."""

import argparse
import codecs
import math
from pathlib import Path
import re
from statistics import mean


def periods(path, role, physics_on, start, stop, interval):
    samples = {}
    with path.open("rb") as source:
        bom = source.read(4)
    encoding = "utf-8-sig"
    if bom.startswith((codecs.BOM_UTF32_LE, codecs.BOM_UTF32_BE)):
        encoding = "utf-32"
    elif bom.startswith((codecs.BOM_UTF16_LE, codecs.BOM_UTF16_BE)):
        encoding = "utf-16"
    with path.open(encoding=encoding, errors="replace") as log:
        for line in log:
            match = re.search(r"PM_BENCH (t=.*)", line)
            if not match:
                continue
            fields = dict(pair.split("=", 1) for pair in match[1].split() if "=" in pair)
            t = float(fields["t"])
            if not math.isfinite(t):
                raise ValueError(f"{path}: invalid PM_BENCH time")
            if t - interval < start or t > stop:
                continue
            mode = fields.get("scriptedPhysics", "").lower()
            expected = {"1", "true"} if physics_on else {"0", "false"}
            if fields.get("role") != role or mode not in expected or t in samples:
                raise ValueError(f"{path} at t={t}: unexpected mode, role or duplicate period")
            row = {field: float(fields[field]) for field in (
                "frames", "fps", "meanMs", "p95Ms", "maxMs", "simMs", "renderMs", "gpuMs", "profileSamples")}
            if not all(math.isfinite(v) and v >= 0 for v in row.values()) or min(
                    row["frames"], row["meanMs"], row["profileSamples"]) <= 0:
                raise ValueError(f"{path} at t={t}: invalid frame/profile samples")
            samples[t] = row
    return samples


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    keys = ["server-on", "server-off", "client-on", "client-off"]
    for key in keys:
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--from-seconds", type=float, default=60)
    parser.add_argument("--to-seconds", type=float, default=210)
    parser.add_argument("--period-seconds", type=float, default=30)
    parser.add_argument("--server-budget-ms", type=float, default=2)
    parser.add_argument("--client-budget-ms", type=float, default=4)
    opts = parser.parse_args()
    start, stop, period = opts.from_seconds, opts.to_seconds, opts.period_seconds
    if not (0 <= start < stop <= 3600 and 1 <= period <= 300):
        parser.error("Invalid time range or reporting period")
    if not (0.1 <= opts.server_budget_ms <= 100 and 0.1 <= opts.client_budget_ms <= 100):
        parser.error("Budgets must be between 0.1 and 100 milliseconds")
    samples = {}
    for key in keys:
        role, mode = key.split("-")
        samples[key] = periods(getattr(opts, role + "_" + mode), role, mode == "on", start, stop, period)
    shared = set.intersection(*(set(rows) for rows in samples.values()))
    if not shared:
        raise ValueError("No shared complete PM_BENCH periods")
    t = math.ceil(start / period + 1) * period
    while t <= stop:
        if t not in shared:
            raise ValueError(f"Missing shared complete PM_BENCH period at t={t}")
        t += period
    means = {}
    for key, rows in samples.items():
        means[key] = {f: mean(rows[t][f] for t in shared) for f in ("fps", "meanMs", "simMs", "renderMs")}
        values = " ".join(f"{k}={v:.2f}" for k, v in means[key].items())
        print(f"PM_BENCH_CHECK {key} periods={len(shared)} {values}")
    passed = True
    for role, field, budget in [("server", "simMs", opts.server_budget_ms), ("client", "meanMs", opts.client_budget_ms)]:
        cost = means[role + "-on"][field] - means[role + "-off"][field]
        result = "PASS" if cost <= budget else "FAIL"
        print(f"PM_BENCH_CHECK {role} costMs={cost:.2f} budgetMs={budget:.2f} result={result}")
        passed &= cost <= budget
    if not passed:
        raise SystemExit("Physics benchmark exceeded its regression budget")


if __name__ == "__main__":
    main()
