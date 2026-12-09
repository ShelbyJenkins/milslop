"""Validate native flare deployment in an isolated copy of TastyWax."""

import argparse
import hashlib
import shutil
import subprocess
import tempfile
from pathlib import Path

from native_validation import native_args, run_offline


def fingerprint(directory):
    return {str(path.relative_to(directory)): (
        hashlib.sha256(path.read_bytes()).hexdigest(), path.stat().st_mtime_ns)
        for path in directory.rglob('*') if path.is_file()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    args = native_args(parser)
    tools = Path(__file__).resolve().parent
    fixtures = tools / "tests"
    source = tools.parent / "addon"
    protected = [source / 'Particles', source / 'Materials']
    before = [fingerprint(directory) for directory in protected]
    run = Path(tempfile.mkdtemp(prefix="tw-flare-validation-"))
    clone = run / 'TastyWax'
    shutil.copytree(source, clone, ignore=shutil.ignore_patterns("*.rdb"))
    for name in ('TW_ServerValidationComponent', 'TW_FlareRuntimeAccess', 'TW_FlareServerValidationComponent'):
        shutil.copy2(fixtures / (name + '.c'), clone / ('Scripts/Game/TastyWax/' + name + '.c'))
    if args.workbench:
        shutil.copy2(fixtures / 'TW_FlareValidationPlugin.c', clone / 'Scripts/WorkbenchGame/TastyWax/TW_FlareValidationPlugin.c')
    world = clone / 'Worlds/FlareValidation.ent'
    world.write_text('SubScene {\n Parent "{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"\n}\n')
    world.with_suffix('.ent.meta').write_text('MetaFileClass {\n Name "{DEF1000000000001}Worlds/FlareValidation.ent"\n}\n')
    layers = clone / 'Worlds/FlareValidation_Layers'
    layers.mkdir()
    (layers / 'default.layer').write_text('GenericEntity FlareValidator {\n components {\n  TW_FlareServerValidationComponent {}\n }\n coords 128 2 128\n}\n')
    print('Flare validation copy:', run, flush=True)
    if args.workbench:
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
        wb_logs, wb_profile = run / 'logs-workbench', run / 'profile-workbench'
        wb_logs.mkdir()
        wb_profile.mkdir()
        wb_command = [str(args.workbench.resolve()), '-gproj', str(clone / 'TastyWax.gproj'),
                      '-addonsDir', str(args.game_addons.resolve()) + ',' + str(run),
                      '-wbModule=WorldEditor', '-plugin=TW_FlareValidationPlugin',
                      '-logsDir', str(wb_logs), '-profile', str(wb_profile), '-noPause', '-scriptAuthorizeAll']
        with (run / 'stdout-workbench.log').open('w') as output:
            wb_result = subprocess.run(wb_command, stdout=output, stderr=subprocess.STDOUT,
                                       startupinfo=startup, timeout=90)
        wb_console = (wb_logs / 'console.log').read_text(errors='replace')
        print('Workbench checks passed:', wb_console.count('TW_FLARE_WB pass '), flush=True)
        print('\n'.join(line for line in wb_console.splitlines()
                        if 'TW_FLARE_WB result=' in line or 'SCRIPT    (E)' in line), flush=True)
        assert wb_result.returncode == 0 and 'TW_FLARE_WB result=pass' in wb_console, wb_logs
    if args.server:
        run_offline(args, clone, 'FlareValidation', 'TW_FLARE', 130)
    assert [fingerprint(directory) for directory in protected] == before
    print('PASS: requested flare checks; existing particles and materials untouched.')


if __name__ == '__main__':
    main()
