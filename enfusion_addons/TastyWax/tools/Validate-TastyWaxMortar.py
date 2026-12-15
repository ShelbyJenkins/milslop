"""Validate mortar smoke in a disposable add-on using the dedicated server or Workbench.

With Workbench, use --apply to copy the validated mortar swatches into the source addon.
Existing grenade resources must keep their bytes and timestamps.
"""

import argparse
import hashlib
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from native_validation import native_args, run_offline


def emitter_blocks(text):
    blocks = {}
    for match in re.finditer(r'EmitterDef (\w+) \{', text):
        brace = text.index('{', match.start())
        end, depth = brace + 1, 1
        while depth:
            depth += (text[end] == '{') - (text[end] == '}')
            end += 1
        blocks[match.group(1)] = text[brace + 1:end - 1]
    return blocks


def properties(block):
    result = {}
    lines = iter(block.splitlines())
    for line in lines:
        line = line.strip()
        if not line:
            continue
        key, value = line.split(maxsplit=1)
        depth = value.count('{') - value.count('}')
        while depth:
            extra = next(lines)
            value += ' ' + extra
            depth += extra.count('{') - extra.count('}')
        # GUID identity is unchanged if the native serializer supplies a path.
        value = re.sub(r'"(\{[A-Fa-f0-9]+\})[^\"]*"', r'"\1"', value)
        tokens = []
        for token in value.split():
            try:
                tokens.append(float(token))
            except ValueError:
                tokens.append(token)
        result[key] = tuple(tokens)
    return result


def validate_baked_fields(addon, native_ptc=None):
    registry = (addon / 'Scripts/Game/TastyWax/TW_SmokeParameterRegistry.c').read_text()
    stripped = re.findall(r'AddReplayed\w+\("([^\"]+)"', registry)
    native = emitter_blocks(native_ptc.read_text()) if native_ptc else None
    directory = addon / 'Particles/Smoke/Mortar'
    for label, name in [('Instant', 'Smoke_instant'), ('Dense', 'Smoke_Dense'), ('After', 'Smoke_After')]:
        master = directory / f'TW_Smoke_Mortar_{label}.ptc'
        blocks = emitter_blocks(master.read_text())
        assert list(blocks) == [name], master
        expected = properties(blocks[name])
        if native:
            assert expected == properties(native[name]), ('Vanilla master mismatch', label)
        for key in stripped + ['Color']:
            expected.pop(key, None)
        # Every color's copy is baked with no births and already finished.
        expected.update(BirthRate=(0.0,), EmittingTime=(0.0,), Repeat=(0.0,))
        for path in (directory / 'Generated').glob(f'TW_Smoke_Mortar_{label}_C*.ptc'):
            generated = emitter_blocks(path.read_text())
            colors = min(8, 713 - int(path.stem[-4:]))
            assert list(generated) == [f'{name}_c{color}' for color in range(colors)], path
            for block in generated.values():
                actual = properties(block)
                actual.pop('Color')
                assert actual == expected, ('Baked property mismatch', path, actual.keys() ^ expected.keys())
    print('PASS: every baked emitter property retained in all mortar swatches; vanilla masters matched.'
          if native else 'PASS: every baked emitter property retained in all mortar swatches.')
    if native:
        impact = emitter_blocks((directory / 'TW_MortarSmoke_Impact.ptc').read_text())
        expected = {name: body for name, body in native.items()
                    if name not in ('Smoke_instant', 'Smoke_Dense', 'Smoke_After')}
        assert impact.keys() == expected.keys() and len(impact) == 5
        for name in impact:
            assert properties(impact[name]) == properties(expected[name]), name
        print('PASS: all five native impact emitters retained with no white smoke emitters.')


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
               '-wbModule=' + module, '-plugin=TW_MortarSmokeValidationPlugin',
               '-mortarPhase=' + phase, '-logsDir', str(logs), '-profile', str(profile),
               '-noPause', '-scriptAuthorizeAll']
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    with (run / ('stdout-' + phase + '.log')).open('w') as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT,
                                startupinfo=startup, timeout=90)
    console = (logs / 'console.log').read_text(errors='replace')
    print('\n'.join(line for line in console.splitlines() if 'TW_MORTAR_VALIDATION' in line
                    and any(marker in line for marker in ('generate ', 'converged ', 'profile ', 'FAIL', 'result='))
                    or 'SCRIPT    (E)' in line), flush=True)
    assert result.returncode == 0 and 'TW_MORTAR_VALIDATION result=pass' in console, logs
    assert 'pass phase=' + phase in console, logs
    if phase == 'runtime':
        assert 'pass runtime_complete' in console, logs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply', action='store_true')
    parser.add_argument('--runtime-only', action='store_true')
    parser.add_argument('--native-ptc', type=Path, help='Smoke_Mortar_Shell.ptc for exact source comparison.')
    parser.add_argument('--drop', action='store_true', help='Use the scripted drop flight/impact/cleanup server fixture.')
    args = native_args(parser)
    tools = Path(__file__).resolve().parent
    fixtures = tools / "tests"
    source = tools.parent / "addon"
    run = Path(tempfile.mkdtemp(prefix="tw-mortar-validation-"))
    clone = run / 'TastyWax'
    source_particles = fingerprint(source / 'Particles')
    shutil.copytree(source, clone)
    for fixture in ('TW_M18SmokeValidationPlugin.c', 'TW_MortarSmokeValidationPlugin.c'):
        shutil.copy2(fixtures / fixture, clone / 'Scripts/WorkbenchGame/TastyWax' / fixture)
    shutil.copy2(fixtures / 'TW_M18SmokeRuntimeAccess.c',
                 clone / 'Scripts/Game/TastyWax/TW_M18SmokeRuntimeAccess.c')
    shutil.copy2(fixtures / 'TW_MortarDropRuntimeAccess.c',
                 clone / 'Scripts/Game/TastyWax/TW_MortarDropRuntimeAccess.c')
    if args.server:
        shutil.copy2(fixtures / 'TW_ServerValidationComponent.c',
                     clone / 'Scripts/Game/TastyWax/TW_ServerValidationComponent.c')
        fixture = 'TW_MortarDropServerValidationComponent' if args.drop else 'TW_MortarServerValidationComponent'
        shutil.copy2(fixtures / (fixture + '.c'),
                     clone / ('Scripts/Game/TastyWax/' + fixture + '.c'))
        world = clone / 'Worlds/MortarValidation.ent'
        world.write_text('SubScene {\n Parent "{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"\n}\n', encoding='utf-8')
        world.with_suffix('.ent.meta').write_text(
            'MetaFileClass {\n Name "{DE97000000000001}Worlds/MortarValidation.ent"\n}\n', encoding='utf-8')
        layers = clone / 'Worlds/MortarValidation_Layers'
        layers.mkdir()
        (layers / 'default.layer').write_text('GenericEntity MortarValidator {\n components {\n'
            '  ' + fixture + ' {}\n }\n coords 128 2 128\n}\n', encoding='utf-8')
    grenades_before = fingerprint(clone / 'Particles/Smoke/Grenades')
    print('Mortar validation copy:', run, flush=True)
    phases = ('runtime',) if args.runtime_only else ('generate', 'converge', 'runtime')
    if args.workbench:
        for phase in phases:
            run_phase(args, run, clone, phase)
    if args.server:
        marker = 'TW_MORTAR_DROP' if args.drop else 'TW_MORTAR_SERVER'
        run_offline(args, clone, 'MortarValidation', marker, 150)
    generated = Path('Particles/Smoke/Mortar/Generated')
    identities = []
    for label in ('Instant', 'Dense', 'After'):
        files = list((clone / generated).glob(f'TW_Smoke_Mortar_{label}_C*.ptc'))
        assert len(files) == 90, (label, len(files))
        for path in files:
            meta = path.with_suffix('.ptc.meta')
            identities.append(re.search(r'Name "\{([^}]+)\}', meta.read_text()).group(1))
            text = path.read_text()
            assert text.count('EmitterDef ') == text.count('BirthRate 0\n') == min(8, 713 - int(path.stem[-4:])), path
            assert 'MinFPS 30' in text and 'CollisionPreset "{5DC8DBF6E2ACBAF5}"' in text, path
    assert len(set(identities)) == len(identities), 'Mortar swatch identity collision'
    other_ids = {re.search(r'Name "\{([^}]+)\}', path.read_text()).group(1)
                 for path in (clone / 'Particles').rglob('*.ptc.meta')
                 if path.parent != clone / generated}
    assert not other_ids.intersection(identities), 'Mortar GUID collides with an existing particle'
    validate_baked_fields(clone, args.native_ptc)
    assert fingerprint(clone / 'Particles/Smoke/Grenades') == grenades_before
    assert fingerprint(source / 'Particles') == source_particles
    if args.apply:
        (source / generated).mkdir(exist_ok=True)
        for path in (clone / generated).iterdir():
            if path.suffix in ('.ptc', '.meta'):
                shutil.copy2(path, source / generated / path.name)
        print('Applied the mortar effects and their metadata.')
    print('PASS: native smoke profiles, lifecycle controls, unique GUIDs; existing particle assets untouched.')
    if args.workbench and not args.runtime_only:
        print('PASS: palette generation converges without rebuilding unchanged swatches.')


if __name__ == '__main__':
    main()
