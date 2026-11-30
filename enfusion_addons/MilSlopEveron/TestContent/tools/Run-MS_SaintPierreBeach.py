"""Measure awake and held physics costs for every authored Saint-Pierre landing."""
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[5] / "tools"))
from headless import run_world


def samples(text, landing):
    report = fr"MS_BEACH landing={landing} state=(\w+) since_placed_s=([\d.]+) physics_ms_step=([\d.]+) [^\r\n]*drift_m=([\d.]+)"
    return [(state, float(since), float(cost), float(drift)) for state, since, cost, drift in re.findall(report, text)]


def summary(rows):
    seconds = {"awake": 0.0, "held": 0.0}
    total_cost = dict(seconds)
    previous = 0
    for state, since, cost, _ in rows:
        seconds[state] += since - previous
        total_cost[state] += cost * (since - previous)
        previous = since

    def average(state):
        return f"{total_cost[state] / seconds[state]:.1f}" if seconds[state] else "-"

    awake = [(since, cost) for state, since, cost, _ in rows if state == "awake"]
    worst = f"{max(cost for _, cost in awake):.1f}" if awake else "-"
    held_after = f"{max((since for since, _ in awake), default=0):.0f}s" if seconds["held"] else "not held"
    return [average("awake"), worst, average("held"), held_after, f"{rows[-1][3]:.1f}"]


def main():
    project = Path(__file__).resolve().parents[1] / "MilSlopTestContent.gproj"
    world = "Worlds/Testing/MS_SaintPierreBeach/MS_SaintPierreBeach.ent"
    layer = (project.parent / world).with_name("MS_SaintPierreBeach_Layers") / "default.layer"
    names = re.findall(r'MS_SaintPierreLanding "[^"]+" \{\s*m_sName "([^"]*)"', layer.read_text(encoding="utf-8-sig"))
    if not names:
        raise ValueError(f"No landings in {layer}")
    session = Path(tempfile.mkdtemp(prefix="ms-saint-pierre-beach-"))
    print(f"Logs: {session}", flush=True)
    table = []
    for number, name in enumerate(names, 1):
        def verdict(text):
            failure = re.search(r"MS_BEACH event=failed[^\r\n]*|Can't compile[^\r\n]*", text)
            if failure:
                raise ValueError(failure[0])
            rows = samples(text, number)
            return bool(rows) and (sum(state == "held" for state, *_ in rows) >= 5 or rows[-1][1] >= 75)
        profile = session / f"landing{number}"
        profile.mkdir()
        log = run_world(project, f"${project.stem}:{world}", profile=profile, timeout=240,
                        decide=verdict, args=["-msBeachLanding", str(number), "-noPause", "-maxFPS", "60"], logs_dir="beach")
        table.append([f"{number} {name}", *summary(samples(log.read_text(encoding="utf-8-sig", errors="replace"), number))])
    for row in [["Landing", "Awake ms/step", "Worst 2 s", "Held ms/step", "Held after", "Moved m"], *table]:
        print("\t".join(row))


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, ValueError) as exc:
        sys.exit(str(exc))
