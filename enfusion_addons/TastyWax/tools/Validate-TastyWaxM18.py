"""Validate the M18/RDG-2 shared palettes in a disposable native addon.

A dedicated server exercises the smoke lifecycle. With Workbench, --apply
copies the validated M18 palette and metadata back into the source addon.
"""

import argparse
import hashlib
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from native_validation import native_args, run_offline


def fingerprint(directory):
    return {str(path.relative_to(directory)): (
        hashlib.sha256(path.read_bytes()).hexdigest(), path.stat().st_mtime_ns)
        for path in directory.rglob('*') if path.is_file()
        and path.suffix in ('.ptc', '.meta')}


def run_phase(args, run, clone, phase):
    logs = run / ('logs-' + phase)
    logs.mkdir()
    profile = run / ('profile-' + phase)
    profile.mkdir()
    module = 'WorldEditor' if phase == 'runtime' else 'ResourceManager'
    command = [str(args.workbench.resolve()), '-gproj', str(clone / 'TastyWax.gproj'),
               '-addonsDir', str(args.game_addons.resolve()) + ',' + str(run),
               '-wbModule=' + module, '-plugin=TW_M18SmokeValidationPlugin',
               '-m18Phase=' + phase, '-logsDir', str(logs), '-profile', str(profile),
               '-noPause', '-scriptAuthorizeAll']
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    with (run / ('stdout-' + phase + '.log')).open('w') as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT,
                                startupinfo=startup, timeout=60)
    console = (logs / 'console.log').read_text(errors='replace')
    lines = console.splitlines()
    print('\n'.join(line for line in lines if 'TW_M18_VALIDATION' in line
                    and ('generate ' in line or 'converged ' in line or 'FAIL' in line
                         or 'result=' in line) or 'SCRIPT    (E)' in line), flush=True)
    assert result.returncode == 0 and 'TW_M18_VALIDATION result=pass' in console, logs
    assert 'pass phase=' + phase in console, logs
    if phase == 'runtime':
        assert 'runtime_started' in console and 'pass world_available' in console, logs
        assert 'pass M18_runtime_complete' in console and 'pass RDG2_runtime_complete' in console, logs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true')
    parser.add_argument('--runtime-only', action='store_true', help='Skip generation when validating a runtime-only edit.')
    args = native_args(parser)
    tools = Path(__file__).resolve().parent
    fixtures = tools / "tests"
    source = tools.parent / "addon"
    run = Path(tempfile.mkdtemp(prefix="tw-m18-validation-"))
    clone = run / 'TastyWax'
    source_particles = fingerprint(source / 'Particles')
    shutil.copytree(source, clone, ignore=shutil.ignore_patterns("*.rdb"))
    fixture = 'TW_M18SmokeValidationPlugin.c'
    shutil.copy2(fixtures / fixture,
                 clone / 'Scripts/WorkbenchGame/TastyWax' / fixture)
    shutil.copy2(fixtures / 'TW_M18SmokeRuntimeAccess.c',
                 clone / 'Scripts/Game/TastyWax/TW_M18SmokeRuntimeAccess.c')
    if args.server:
        shutil.copy2(fixtures / 'TW_ServerValidationComponent.c',
                     clone / 'Scripts/Game/TastyWax/TW_ServerValidationComponent.c')
        shutil.copy2(fixtures / 'TW_M18ServerValidationComponent.c',
                     clone / 'Scripts/Game/TastyWax/TW_M18ServerValidationComponent.c')
        world = clone / 'Worlds/M18Validation.ent'
        world.write_text('SubScene {\n Parent "{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"\n}\n', encoding='utf-8')
        world.with_suffix('.ent.meta').write_text(
            'MetaFileClass {\n Name "{DE96000000000001}Worlds/M18Validation.ent"\n}\n', encoding='utf-8')
        layers = clone / 'Worlds/M18Validation_Layers'
        layers.mkdir()
        (layers / 'default.layer').write_text('GenericEntity M18Validator {\n components {\n'
            '  TW_M18ServerValidationComponent {}\n }\n coords 128 2 128\n}\n', encoding='utf-8')
    generated = Path('Particles/Smoke/Grenades/M18/Generated')
    original_guids = {path.name: re.search(r'Name "\{([^}]+)\}', path.read_text()).group(1)
                      for path in (source / generated).glob('TW_Smoke_M18_Near_C*.ptc.meta')}
    print('M18 validation copy:', run, flush=True)
    phases = ('runtime',) if args.runtime_only else ('generate', 'converge', 'runtime')
    if args.workbench:
        for phase in phases:
            run_phase(args, run, clone, phase)
    if args.server:
        # The burn check starts after the server indexes the disposable add-on.
        run_offline(args, clone, 'M18Validation', 'TW_M18_SERVER', 160)
    identities = []
    for label in ('Near', 'Main', 'Far'):
        files = list((clone / generated).glob(f'TW_Smoke_M18_{label}_C*.ptc'))
        assert len(files) == 713, (label, len(files))
        for path in files:
            meta = path.with_suffix('.ptc.meta')
            guid = re.search(r'Name "\{([^}]+)\}', meta.read_text()).group(1)
            identities.append(guid)
            if meta.name in original_guids:
                assert original_guids[meta.name] == guid, 'Existing swatch GUID changed'
            text = path.read_text()
            assert text.count('EmitterDef ') == 1
            assert 'BirthRate 0' in text
            assert 'BirthRateVel ' in text
            assert 'BRateMast {' in text and 'AlphaMast {' in text
    assert len(set(identities)) == len(identities), 'Swatch identity collision'
    assert fingerprint(source / 'Particles') == source_particles
    if args.apply:
        for path in (clone / generated).iterdir():
            if path.suffix in ('.ptc', '.meta'):
                shutil.copy2(path, source / generated / path.name)
        print('Applied 2,139 M18 swatches and their metadata to the source addon.')
    print('PASS: requested M18 checks and swatch identities.')


if __name__ == '__main__':
    main()
