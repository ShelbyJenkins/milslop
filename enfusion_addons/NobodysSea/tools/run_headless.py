"""Run the unattended Nobody's Sea dedicated-server fixtures."""

import argparse
import json
from pathlib import Path
import re
import sys
import tempfile

ADDON = Path(__file__).resolve().parents[1] / "addon"
TEST_CONTENT = ADDON.parent / "TestContent"
CONFIG = ADDON / "Configs/Testing/NS_TestSettings.conf"
SUITES = {
    "CurrentPerformance": ["NS_SCENE_PERF event=complete"],
    "CurrentIntegration": ["NS_INTEGRATION event=complete"],
    "CurrentWetRoster": ["NS_WET event=complete"],
    "Transition": ["NS_TRANSITION event=done result=PASS ", "NS_TRANSITION event=initial code=3 ",
                   "NS_TRANSITION event=auto_cycle from=3 to=4 ", "NS_TRANSITION event=rise_complete code=4 "],
}
FAIL = re.compile(r"NS_\w+ event=(?:error|play_failed)|NS_SEA .*?(?:rejected|material write failure|leaving sea as authored|could not write a flash step|could not apply replicated materials)")


def write_settings(profile, suite, settings_file, overrides):
    text = settings_file.read_text(encoding="utf-8-sig")
    if not re.match(r"\s*NS_TestSettings\s*\{", text):
        raise ValueError(f"Expected NS_TestSettings in {settings_file}")
    script = (TEST_CONTENT / "Scripts/Game/Testing/NS_TestSuites.c").read_text(encoding="utf-8-sig")
    body = re.search(r"enum NS_ETestSuite\s*\{([^}]*)\}", script).group(1)
    number = 0
    for entry in body.split(","):
        name, _, assigned = entry.strip().partition("=")
        if assigned:
            number = int(assigned)
        if name.strip() == suite:
            break
        number += 1
    else:
        raise ValueError(f"Suite {suite} missing from NS_ETestSuite")
    for key, value in {"m_iMode": 1, "m_eSuite": number, **overrides}.items():
        line = f" {key} {value}"
        text, count = re.subn(r"(?m)^[ \t]*" + key + r"\s+(?:\{[^}]*\}|[^\r\n}]+)", line, text)
        if not count:
            offset = text.rindex("}")
            text = text[:offset] + line + "\n" + text[offset:]
    directory = profile / "profile"
    directory.mkdir(parents=True)
    (directory / CONFIG.name).write_text(text, encoding="utf-8")
    meta = CONFIG.with_suffix(".conf.meta").read_text(encoding="utf-8-sig")
    (directory / (CONFIG.name + ".meta")).write_text(
        re.sub(r"\{[A-Fa-f0-9]{16}\}Configs/Testing/", "{E5BC06F2158E49B3}", meta), encoding="utf-8")
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("suites", metavar="SUITE", nargs="*", help=", ".join(SUITES))
    parser.add_argument("--settings", type=Path, default=CONFIG)
    parser.add_argument("--probe", action="store_true", help="Short two-phase CurrentPerformance measurement.")
    parser.add_argument("--baseline", type=Path, help="Stable Linux baseline for a CurrentPerformance tune run.")
    options = parser.parse_args()
    shared_tools = ADDON.parents[3] / "tools"
    if not (shared_tools / "headless.py").is_file():
        parser.error("Run this suite through the private repository with Mil Slop initialized.")
    sys.path.insert(0, str(shared_tools))
    from headless import run_world
    import current_performance

    selected = options.suites or (["CurrentPerformance"] if options.probe or options.baseline else SUITES)
    if (options.probe or options.baseline) and list(selected) != ["CurrentPerformance"]:
        parser.error("--probe and --baseline select CurrentPerformance")
    for suite in selected:
        if suite not in SUITES:
            parser.error(f"Unknown dedicated-server suite {suite}")
        profile = Path(tempfile.mkdtemp(prefix="NS-" + suite + "-"))
        overrides = {}
        baseline = None
        if suite == "CurrentPerformance":
            source = options.settings.read_text(encoding="utf-8-sig")
            mode, plan = current_performance.benchmark_plan(source, options.probe, options.baseline)
            overrides.update(m_bPerfServerOnly=1, m_bPerfTune=int(mode != "baseline"))
            if mode != "cadence":
                overrides["m_aPerfCadence"] = "{ }"
            fingerprint = current_performance.identity(ADDON.parent, source)
            if options.baseline:
                baseline = json.loads(options.baseline.read_text(encoding="utf-8"))
                if baseline.get("mode") != "baseline" or not baseline.get("stable") or baseline.get("identity") != fingerprint:
                    raise ValueError(f"Incompatible or unstable baseline: {options.baseline}")
        settings = write_settings(profile, suite, options.settings, overrides)
        name = "NS_RiverTest" if suite == "CurrentWetRoster" else "NS_OceanTest"

        def verdict(log):
            if "Unknown class 'NS_TestConfiguratorEntity'" in log:
                raise ValueError("The server did not load the Nobody's Sea test configurator")
            failed = FAIL.search(log)
            if failed:
                raise ValueError(failed.group())
            return all(marker in log for marker in SUITES[suite])

        args = ["-maxFPS", "60"]
        if suite == "CurrentPerformance":
            args += ["-nds", "2", "-nwkResolution", "400"]
        log = run_world(TEST_CONTENT / "NobodysSeaTestContent.gproj", f"$NobodysSea:Worlds/Testing/{name}/{name}.ent",
                        profile=profile, args=args, timeout=360 if suite == "CurrentPerformance" else 300, decide=verdict)
        if suite == "CurrentPerformance" and not current_performance.setting(settings, "m_bPerfQuick"):
            current_performance.report(log.read_text(encoding="utf-8", errors="replace"), profile, mode,
                                       plan, settings, fingerprint, baseline)
        print(f"{suite} passed. Logs in {profile}")


if __name__ == "__main__":
    main()
