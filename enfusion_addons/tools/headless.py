"""Run a fixture on a dedicated server until its own console verdict."""

from contextlib import ExitStack, contextmanager
import os
from pathlib import Path
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time

from enfusion_projects import WORKSPACE, addon_roots, project_graph


REFORGER_HOME = Path.home() / "reforger"


def installed_executable(product):
    command = f". ./Enfusion-Projects.ps1; (Get-ReforgerInstallation {product}).path"
    output = subprocess.check_output(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", command],
                                     cwd=Path(__file__).parent, text=True)
    return Path(output.splitlines()[-1])


def server_executable(server=None):
    path = server or os.environ.get("REFORGER_SERVER")
    if not path:
        path = installed_executable("server") if os.name == "nt" else REFORGER_HOME / "server/ArmaReforgerServerDiag"
    path = Path(path).expanduser()
    if not path.is_file():
        raise FileNotFoundError(f"Missing dedicated server: {path}")
    return path.resolve()


def extra_addon_roots():
    configured = os.environ.get("REFORGER_ADDONS")
    if configured is not None:
        return [Path(entry).expanduser() for entry in configured.split(os.pathsep) if entry]
    default = REFORGER_HOME / "burnin/addons"
    if os.name == "nt":
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                            r"Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders") as key:
            default = Path(os.path.expandvars(winreg.QueryValueEx(key, "Personal")[0])) / "My Games/ArmaReforger/addons"
    return [default]


@contextmanager
def server_lock(executable):
    if os.name != "posix":
        yield
        return
    import fcntl
    def stop(signum, _frame):
        raise SystemExit(128 + signum)

    with ExitStack() as cleanup:
        # Unwind the owning runner's child-process cleanup when a job is cancelled.
        old_handler = signal.signal(signal.SIGTERM, stop)
        cleanup.callback(signal.signal, signal.SIGTERM, old_handler)
        if executable.parent == (REFORGER_HOME / "server").resolve():
            lock = REFORGER_HOME / "burnin/lock"
            lock.parent.mkdir(parents=True, exist_ok=True)
            handle = cleanup.enter_context(lock.open("a"))
            try:
                fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                raise RuntimeError(f"Another run holds {lock}") from None
        yield


def world_arguments(project, world, profile, server, *, additional_guids=(), roots=None):
    project = Path(project).resolve(strict=True)
    retail = Path(server).parent / "addons"
    extra = extra_addon_roots()
    roots = [*addon_roots(), *extra] if roots is None else list(map(Path, roots))
    available, guids = project_graph(project, [*roots, retail], additional_guids)
    native = []
    if os.name == "posix":
        selected = profile / "selected-addons"
        selected.mkdir()
        mounts = {}
        for guid in guids:
            if guid not in available:
                raise ValueError(f"Missing dependency {guid} for {project}; check REFORGER_ADDONS")
            source = available[guid].resolve()
            dest = selected / guid
            if next(source.parent.glob("*.pak"), None):
                dest.symlink_to(source.parent, target_is_directory=True)
                continue
            # -createDB indexes loose files and writes resourceDatabase.rdb beside the .gproj.
            # Keep that database private even for a cached dependency shared with another run.
            dest.mkdir()
            for item in source.parent.iterdir():
                if item.suffix == ".gproj":
                    shutil.copyfile(item, dest / item.name)
                elif item.name != "resourceDatabase.rdb":
                    (dest / item.name).symlink_to(item, target_is_directory=item.is_dir())
            mounts[source] = dest
        from enfusion_resources import stage_resources
        snapshot_world = str(world)
        if snapshot_world.startswith("$profile:"):
            snapshot_world = profile / "profile" / snapshot_world.removeprefix("$profile:")
        stage_resources(project, snapshot_world, mounts, extra)
        if project in mounts:
            project = mounts[project] / project.name
        roots = [selected]
        native.append("-createDB")
    return ["-gproj", project, "-server", world, "-addons", ",".join(guids),
            "-addonsDir", ",".join(map(str, [retail, *roots])), *native]


@contextmanager
def private_server_runtime(server, profile):
    """Use the installed stock data, but keep CrashReporter.exe out of Windows test runs."""
    if os.name != "nt":
        yield server
        return
    if server.name.lower() not in ("armareforgerserver.exe", "armareforgerserverdiag.exe"):
        raise ValueError(f"Unexpected Reforger server image: {server}")
    runtime = Path(tempfile.mkdtemp(prefix="engine-", dir=profile))
    files = (server.name, "steam_api64.dll", "steam_appid.txt")
    try:
        for name in files:
            shutil.copyfile(server.parent / name, runtime / name)
        yield runtime / server.name
    finally:
        # Keep any crash artifacts written in the engine working directory. An enclosing
        # private checkout also archives them; a standalone run leaves them in the profile.
        try:
            save = WORKSPACE / "tools/Save-ReforgerCrash.ps1"
            if save.is_file() and (any(profile.rglob("*.mdmp")) or any(profile.rglob("*.dmp"))
                                   or any(profile.rglob("crash.log"))):
                subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                                "-File", save, "-Image", runtime / server.name],
                               check=True, creationflags=subprocess.CREATE_NO_WINDOW)
        except (OSError, subprocess.CalledProcessError) as error:
            print(f"Crash archive failed for {profile}: {error}", file=sys.stderr)
        for name in files:
            (runtime / name).unlink(missing_ok=True)
        if not any(runtime.iterdir()):
            runtime.rmdir()


def run_world(project, world, *, profile, timeout, decide, args=(), additional_guids=(),
              server=None, require_exit=False, check_exit_code=True, logs_dir="test"):
    """decide receives console text and returns True on completion or raises on fixture failure."""
    executable = server_executable(server)
    project = Path(project).resolve(strict=True)
    profile = Path(profile).resolve()
    profile.mkdir(parents=True, exist_ok=True)
    logs = profile / "logs" / logs_dir
    logs.mkdir(parents=True, exist_ok=True)
    if any(logs.iterdir()):
        raise ValueError(f"Expected an empty log directory: {logs}")
    with server_lock(executable), private_server_runtime(executable, profile) as runtime:
        launch = world_arguments(project, world, profile, executable, additional_guids=additional_guids)
        with socket.socket(type=socket.SOCK_DGRAM) as udp:
            udp.bind(("127.0.0.1", 0))
            port = udp.getsockname()[1]
        if "-maxFPS" not in args:
            args = ["-maxFPS", "120", *args]
        command = [runtime, *launch, "-addr", f"127.0.0.1:{port}",
                   "-profile", profile, "-logsDir", logs_dir, "-noBackend", "-noSound",
                   "-noThrow", "-disableCrashReporter", *args]
        print(f"Running {world} with profile {profile}", flush=True)
        with (profile / "server-stdout.log").open("xb") as output:
            process = subprocess.Popen(command, cwd=runtime.parent, stdout=output, stderr=subprocess.STDOUT,
                                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            try:
                deadline = time.monotonic() + timeout
                console = logs / "console.log"
                last_size = -1
                complete = False
                while True:
                    status = process.poll()
                    if console.is_file():
                        size = console.stat().st_size
                        if size != last_size or status is not None:
                            complete = decide(console.read_text(encoding="utf-8", errors="replace"))
                            last_size = size
                    if complete and (not require_exit or status is not None):
                        if status not in (None, 0) and check_exit_code:
                            raise RuntimeError(f"Server exited with code {status}; see {profile}")
                        return console
                    if status is not None:
                        raise RuntimeError(f"Server exited with code {status} before the verdict; see {profile}")
                    if time.monotonic() >= deadline:
                        raise TimeoutError(f"No final verdict after {timeout}s; see {profile}")
                    time.sleep(0.5)
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()
