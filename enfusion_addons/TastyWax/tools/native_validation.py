"""Shared standalone server setup for TastyWax's disposable fixture projects."""

from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))


def native_args(parser):
    parser.add_argument("--workbench", type=Path)
    parser.add_argument("--server", type=Path)
    parser.add_argument("--game-addons", type=Path)
    args = parser.parse_args()
    if not args.workbench and not args.server:
        if sys.platform != "linux":
            parser.error("Choose --workbench or --server")
        from headless import server_executable

        args.server = server_executable()
    if getattr(args, "apply", False) and not args.workbench:
        parser.error("--apply requires Workbench palette generation")
    if args.game_addons is None:
        if not args.server:
            parser.error("--game-addons is required for a Workbench-only run")
        args.game_addons = args.server.resolve().parent / "addons"
    return args


def run_offline(args, clone, world, marker, timeout):
    from headless import server_executable, server_lock

    profile = clone.parent / "profile-server"
    profile.mkdir()
    server = server_executable(args.server)
    logs = clone.parent / "logs-server"
    logs.mkdir()
    command = [server, "-gproj", clone / "TastyWax.gproj", "-addonsDir",
               f"{args.game_addons.resolve()},{clone.parent}", "-world", f"Worlds/{world}.ent",
               "-createDB", "-noBackend", "-logsDir", logs, "-profile", profile,
               "-maxFPS", "120", "-noThrow", "-disableCrashReporter"]
    with server_lock(server), (clone.parent / "stdout-server.log").open("w") as output:
        result = subprocess.run(command, cwd=server.parent, stdout=output, stderr=subprocess.STDOUT,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), timeout=timeout)
    console = (logs / "console.log").read_text(encoding="utf-8", errors="replace")
    print("\n".join(line for line in console.splitlines() if marker in line or "SCRIPT    (E)" in line))
    if result.returncode or marker + " result=pass" not in console:
        raise SystemExit(f"{world} failed; see {logs}")
