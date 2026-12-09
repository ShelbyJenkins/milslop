"""Exercise native palette generation in a disposable copy, never the source addons.

Requires a desktop session where Workbench can initialize Steam. The runner
prints the location of the disposable project and its logs.
"""

import argparse
import hashlib
import re
import shutil
import subprocess
import tempfile
from pathlib import Path


def fingerprint(directory, *, exclude=()):
    return {
        path.relative_to(directory): (
            hashlib.sha256(path.read_bytes()).hexdigest(), path.stat().st_mtime_ns
        )
        for path in directory.rglob("*")
        if path.is_file() and path.suffix in (".ptc", ".meta")
        and not any(path.is_relative_to(ignored) for ignored in exclude)
    }


def write_palette(path, hues, saturations, values, neutrals):
    text = f"TW_StaticSmokePaletteDefinition {{\n m_iHueCount {hues}\n m_aSaturationSteps {{\n"
    for saturation in saturations:
        text += ("  TW_StaticSmokePaletteSaturationStep {\n"
                 f"   m_iSaturationPercent {saturation}\n   m_aValueValues {{\n")
        for value in values:
            text += f"    TW_StaticSmokePaletteValue {{ m_iValuePercent {value} }}\n"
        text += "   }\n  }\n"
    text += " }\n m_aNeutralValueValues {\n"
    for value in neutrals:
        text += f"  TW_StaticSmokePaletteValue {{ m_iValuePercent {value} }}\n"
    path.write_text(text + " }\n}\n", encoding="utf-8")


def run_workbench(args, run, project, plugin, phase, *, dependency_roots=()):
    logs = run / ("logs-" + phase)
    logs.mkdir()
    profile = run / ("profile-" + phase)
    profile.mkdir()
    addon_roots = [args.game_addons.resolve(), run, *dependency_roots]
    command = [str(args.workbench.resolve()), "-gproj", str(project),
               "-addonsDir", ",".join(map(str, addon_roots)),
               "-wbModule=ResourceManager", f"-plugin={plugin}",
               f"-validationPhase={phase}", "-logsDir", str(logs), "-profile", str(profile),
               "-noPause", "-scriptAuthorizeAll"]
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    with (run / ("stdout-" + phase + ".log")).open("w") as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT,
                                startupinfo=startup, timeout=60)
    console = (logs / "console.log").read_text(errors="replace")
    print("\n".join(line for line in console.splitlines()
                    if "TW_PALETTE_VALIDATION" in line or "SCRIPT    (E)" in line), flush=True)
    assert result.returncode == 0 and "TW_PALETTE_VALIDATION result=pass" in console, logs


def validate_tasty_wax(args, run, tools):
    source = tools.parent / "addon"
    clone = run / "TastyWax"
    source_particles = source / "Particles"
    source_before = fingerprint(source_particles)
    shutil.copytree(source, clone, ignore=shutil.ignore_patterns("*.rdb"))
    fixture_script = "TW_SmokePaletteGenerationValidationPlugin.c"
    plugin = Path(fixture_script).stem
    project = clone / "TastyWax.gproj"
    shutil.copy2(tools / "tests" / fixture_script,
                 clone / "Scripts/WorkbenchGame/TastyWax" / fixture_script)

    fixtures = clone / "Prefabs/PaletteValidation"
    fixtures.mkdir()
    master = '{C640000000000205}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Near.ptc'
    for name, guid, members in [
        ("Composition", "DE95000000000001", f'"{master}" "" "{master}"'),
        ("EmptyComposition", "DE95000000000002", '""'),
    ]:
        # Inherit M18's legacy reference, then override its composition list.
        prefab = fixtures / (name + ".et")
        prefab.write_text('GenericEntity : "{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et" {\n'
                          ' components {\n'
                          '  TW_ChromaticSmokeEmitterComponent "{C64D000000000201}" {\n'
                          f'   m_aReferenceParticleEffects {{ {members} }}\n'
                          '  }\n }\n}\n', encoding="utf-8")
        prefab.with_suffix(".et.meta").write_text(
            f'MetaFileClass {{\n Name "{{{guid}}}Prefabs/PaletteValidation/{name}.et"\n}}\n',
            encoding="utf-8")

    configs = clone / "Configs/PaletteValidation"
    configs.mkdir()
    template = (source / "Configs/TW_StaticSmokePalette.conf.meta").read_text()
    for name, guid, hues, saturations, values, neutrals in [
        ("Small", "DE95000000000011", 6, [100], [100], [100]),
        ("Large", "DE95000000000012", 12, [100, 50], [100, 50], [100, 50, 0]),
        ("Draft", "DE95000000000013", 6, [80], [100], [100]),
    ]:
        config = configs / (name + ".conf")
        write_palette(config, hues, saturations, values, neutrals)
        config.with_suffix(".conf.meta").write_text(
            re.sub(r'Name "[^"]+"', f'Name "{{{guid}}}Configs/PaletteValidation/{name}.conf"', template),
            encoding="utf-8")
    for name, guid, definition in [
        ("Small", "DE95000000000003", "{DE95000000000011}Configs/PaletteValidation/Small.conf"),
        ("Large", "DE95000000000004", "{DE95000000000012}Configs/PaletteValidation/Large.conf"),
        ("SmallShared", "DE95000000000005", "{DE95000000000011}Configs/PaletteValidation/Small.conf"),
    ]:
        prefab = fixtures / (name + ".et")
        prefab.write_text('GenericEntity : "{DE95000000000001}Prefabs/PaletteValidation/Composition.et" {\n'
                          ' components {\n  TW_ChromaticSmokeEmitterComponent "{C64D000000000201}" {\n'
                          f'   m_rPaletteDefinition "{definition}"\n  }}\n }}\n}}\n', encoding="utf-8")
        prefab.with_suffix(".et.meta").write_text(
            f'MetaFileClass {{\n Name "{{{guid}}}Prefabs/PaletteValidation/{name}.et"\n}}\n', encoding="utf-8")

    particles = clone / "Particles"
    generated = particles / "Smoke/Grenades/M18/Generated"
    small = generated / "Palette_DE95000000000011"
    large = generated / "Palette_DE95000000000012"
    damaged = generated / "TW_Smoke_M18_Near_C0000.ptc"
    damaged_meta = damaged.with_suffix(".ptc.meta")
    original = damaged.read_bytes()
    original_identity = re.search(r'Name "(\{[^}]+\}[^"]+)"', damaged_meta.read_text())[1]
    max_num = re.search(rb"MaxNum (\d+)", original)
    assert max_num, damaged
    damaged.write_bytes(original.replace(max_num.group(0), b"MaxNum %d" % (int(max_num.group(1)) + 1), 1))
    unchanged = fingerprint(particles, exclude=(damaged, damaged_meta, small, large))
    run_workbench(args, run, project, plugin, "initial")
    assert fingerprint(particles, exclude=(damaged, damaged_meta, small, large)) == unchanged, \
        "Unrelated particle files were touched"
    # Native serialization uses LF; a Windows git checkout may use CRLF.
    assert damaged.read_bytes().splitlines() == original.splitlines(), "Damaged swatch was not restored"
    assert re.search(r'Name "(\{[^}]+\}[^"]+)"', damaged_meta.read_text())[1] == original_identity
    print("PASS: one M18 Near swatch repaired and unrelated particle files retained their bytes and timestamps.")
    assert len(list(small.glob("*.ptc"))) == 7
    assert len(list(large.glob("*.ptc"))) == 51
    identities = [re.search(r'Name "\{([^}]+)\}', file.read_text()).group(1)
                  for file in generated.rglob("*.ptc.meta")]
    assert len(identities) == len(set(identities)), "Generated GUID collision"
    protected_before = fingerprint(particles, exclude=(small,))
    for phase, hues in [("shrink", 3), ("grow", 9), ("publish", None)]:
        if hues:
            write_palette(configs / "Small.conf", hues, [100], [100], [100])
        run_workbench(args, run, project, plugin, phase)
        protected_after = fingerprint(particles, exclude=(small,))
        assert protected_after == protected_before, f"{phase}: unrelated definition files touched"
    assert fingerprint(source_particles) == source_before, "Source particle files were touched"
    print("PASS: independent catalogs, unique identities, scoped edits, shrink/grow, and draft publish/reset.")


def validate_rainbow_veil(args, run, tools):
    rainbow_veil = args.rainbow_veil.resolve(strict=True)
    addon_root = rainbow_veil.parent
    ignore = shutil.ignore_patterns("*.rdb")
    clone = run / "RainbowVeil"
    shutil.copytree(rainbow_veil / "addon", clone, ignore=ignore)
    shutil.copytree(rainbow_veil / "TestContent/Scripts/Game/Tests", clone / "Scripts/Game/Tests")
    shutil.copytree(tools.parent / "addon", run / "TastyWax", ignore=ignore)
    shutil.copytree(addon_root / "LocalizedLowGravity/addon", run / "LocalizedLowGravity", ignore=ignore)
    plugin = "TW_RainbowPaletteValidationPlugin"
    fixture = "TW_RainbowPaletteValidation.c"
    scripts = clone / "Scripts/WorkbenchGame/RainbowVeil"
    scripts.mkdir(parents=True, exist_ok=True)
    shutil.copy2(tools / "tests" / fixture, scripts / fixture)
    run_workbench(args, run, clone / "RainbowVeil.gproj", plugin, "rainbow-veil",
                  dependency_roots=(args.workshop_addons.resolve(strict=True),))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--workbench", type=Path, required=True)
    parser.add_argument("--game-addons", type=Path, required=True)
    parser.add_argument("--rainbow-veil", type=Path, metavar="ADDON_DIR",
                        help="Run the Rainbow Veil consumer integration against this RainbowVeil project.")
    parser.add_argument("--workshop-addons", type=Path,
                        help="Workshop directory containing TornadoAndEarthquake for the integration.")
    args = parser.parse_args()
    if (args.rainbow_veil is None) != (args.workshop_addons is None):
        parser.error("--rainbow-veil and --workshop-addons are required together for integration")

    tools = Path(__file__).resolve().parent
    run = Path(tempfile.mkdtemp(prefix="tw-smoke-validation-"))
    print(f"Validation copy: {run}", flush=True)
    if args.rainbow_veil:
        validate_rainbow_veil(args, run, tools)
    else:
        validate_tasty_wax(args, run, tools)


if __name__ == "__main__":
    main()
