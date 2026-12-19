"""Validate TastyWax native runtime and replication in one server/client session.

Runs in a disposable copy in the system temporary directory.
Native M18, mortar, drop and flare cases run first on the same server. Then the
first client equips, colors and uses handheld items through the production
RPC; the second joins after the late-join window opens. Both clients open full
screen. Requires a Steam-capable desktop session.
"""

import argparse
import re
import shutil
import subprocess
import time
import tempfile
import winreg
from pathlib import Path

PORT = 2001
WORLD = "Worlds/MultiplayerValidation.ent"
LAYER = """GenericEntity TW_MPValidator {
 components {
  TW_MultiplayerValidationComponent {}
  TW_M18ServerValidationComponent {}
  TW_MortarServerValidationComponent {}
  TW_MortarDropServerValidationComponent {}
  TW_FlareServerValidationComponent {}
  RplComponent {}
 }
 coords 128 2 128
}
SplineShapeEntity TW_MPLine : "{993A73A423FB43BF}Prefabs/Mortars/TW_MortarLine.et" {
 components {
  TW_MortarLineComponent "{C6D217B184A44087}" {
   m_bStartOnPlay 0
   m_fStartDelay 0
   m_fDamageScale 0
   m_bShellGlow 1
   m_iShellCount 5
   m_fShellInterval 0.5
  }
 }
 coords 100 1 60
}
"""
RUNTIME_LABELS = ("TW_M18_SERVER", "TW_MORTAR_SERVER", "TW_MORTAR_DROP", "TW_FLARE")


def steam_executable(app, exe):
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
        steam = Path(winreg.QueryValueEx(key, "SteamPath")[0])
    folders = (steam / "steamapps/libraryfolders.vdf").read_text(errors="replace")
    for library in [steam] + [Path(p.replace("\\\\", "\\")) for p in re.findall(r'"path"\s+"([^"]+)"', folders)]:
        candidate = library / "steamapps/common" / app / exe
        if candidate.exists():
            return candidate
    raise SystemExit(f"{app} is not installed in any Steam library")


def console_log(directory):
    logs = sorted(directory.rglob("console.log"))
    return logs[0].read_text(errors="replace") if logs else ""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, help="ArmaReforgerSteamDiag.exe; found through Steam by default.")
    parser.add_argument("--server", type=Path, help="ArmaReforgerServerDiag.exe; found through Steam by default.")
    parser.add_argument("--timeout", type=int, default=900)
    args = parser.parse_args()
    game = args.game or steam_executable("Arma Reforger", "ArmaReforgerSteamDiag.exe")
    server_exe = args.server or steam_executable("Arma Reforger Server", "ArmaReforgerServerDiag.exe")
    # Clients must never join another session's server.
    udp = subprocess.run(["netstat", "-ano", "-p", "UDP"], capture_output=True, text=True).stdout
    if re.search(rf":{PORT}\s", udp):
        raise SystemExit(f"UDP port {PORT} is already in use. Close that session first.")

    tools = Path(__file__).resolve().parent
    fixtures = tools / "tests"
    source = tools.parent / "addon"
    run = Path(tempfile.mkdtemp(prefix="tw-mp-validation-"))
    clone = run / "TastyWax"
    shutil.copytree(source, clone)
    for name in ("TW_MultiplayerValidationComponent", "TW_ServerValidationComponent",
                 "TW_M18ServerValidationComponent", "TW_MortarServerValidationComponent",
                 "TW_MortarDropServerValidationComponent", "TW_FlareServerValidationComponent",
                 "TW_M18SmokeRuntimeAccess", "TW_MortarDropRuntimeAccess", "TW_FlareRuntimeAccess"):
        shutil.copy2(fixtures / (name + ".c"), clone / "Scripts/Game/TastyWax" / (name + ".c"))
    world = clone / WORLD
    world.write_text('SubScene {\n Parent "{C66C000000000003}Worlds/Testing/TW_StaticRainbowRingTest/TW_StaticRainbowRingTest.ent"\n}\n', encoding="utf-8")
    world.with_suffix(".ent.meta").write_text('MetaFileClass {\n Name "{DE98000000000001}' + WORLD + '"\n}\n', encoding="utf-8")
    layers = clone / "Worlds/MultiplayerValidation_Layers"
    layers.mkdir()
    (layers / "default.layer").write_text(LAYER, encoding="utf-8")

    addons = str(game.parent / "addons") + "," + str(run)
    common = ["-gproj", str(clone / "TastyWax.gproj"), "-addonsDir", addons, "-noBackend",
              "-noThrow", "-disableCrashReporter"]
    peers = {}

    def launch(name, executable, extra):
        directory = run / name
        directory.mkdir()
        command = [str(executable)] + common + ["-profile", str(directory / "profile"), "-logsDir", str(directory / "logs")] + extra
        peers[name] = (subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL), directory)
        print(f"Started {name}: PID {peers[name][0].pid}", flush=True)

    print("Multiplayer validation copy:", run, flush=True)
    client = ["-maxFPS", "60", "-client", f"127.0.0.1:{PORT}", "-noFocus", "-forceUpdate", "-nosound"]
    complete = False
    try:
        # Only the server rebuilds the copy's resource database; clients start
        # once its world runs and then read the same database.
        launch("server", server_exe, ["-maxFPS", "120", "-server", "$TastyWax:" + WORLD, "-addr", f"127.0.0.1:{PORT}", "-createDB"])
        deadline = time.time() + args.timeout
        printed = 0
        while time.time() < deadline and not complete:
            time.sleep(1)
            for name, (process, directory) in peers.items():
                if process.poll() is not None:
                    raise SystemExit(f"{name} exited before the run completed.")
            lines = [line for line in console_log(peers["server"][1]).splitlines()
                     if "TW_MP" in line or any(label in line for label in RUNTIME_LABELS)]
            for line in lines[printed:]:
                print(line, flush=True)
                # Without distinct names the server drops the second local client as a duplicate identity.
                if "event=ready" in line and "client" not in peers:
                    launch("client", game, client + ["-userName", "TWClient"])
                if "event=late_join_window" in line and "late-client" not in peers:
                    launch("late-client", game, client + ["-userName", "TWLateClient"])
            printed = len(lines)
            complete = all(name in peers and re.search(r"TW_MP peer=\w+ (?:player=\d+ )?event=done checks=\d+ failed=\d+",
                           console_log(peers[name][1])) for name in ("server", "client", "late-client"))
    finally:
        for process, _ in peers.values():
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(15)
                except subprocess.TimeoutExpired:
                    process.kill()
        print("Server and clients closed.", flush=True)

    failures = [] if complete else ["not all three peers reached completion before the timeout"]
    for name, (_, directory) in peers.items():
        console = console_log(directory)
        for line in console.splitlines():
            if name != "server" and "TW_MP" in line:
                print(f"[{name}] {line}")
            if "TW_MP" in line and "result=FAIL" in line:
                failures.append(f"{name}: {line.strip()}")
        done = re.search(r"TW_MP peer=\w+ (?:player=\d+ )?event=done checks=(\d+) failed=(\d+)", console)
        if not done:
            failures.append(f"{name}: no completion report")
        elif int(done[1]) == 0 or int(done[2]) != 0:
            failures.append(f"{name}: completion reported checks={done[1]} failed={done[2]}")
        if name == "server":
            for label in RUNTIME_LABELS:
                if label + " result=pass" not in console or label + " result=fail" in console:
                    failures.append(f"server: {label} did not pass")
    if "late-client" not in peers:
        failures.append("late client was never launched")
    if failures:
        print("\n".join(["FAIL:"] + failures))
        raise SystemExit(1)
    print("PASS: native M18/mortar/drop/flare runtime cases and replication to present and late-joining clients.")


if __name__ == "__main__":
    main()
