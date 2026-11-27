#!/usr/bin/env bash
set -euo pipefail
verb=${1:?verb required}
ROOT=${2:?workspace required}
SERVER=${3:?server directory required}
run_id=${4:?run required}
[[ "$ROOT" == /* && "$SERVER" == /* && "$run_id" =~ ^[A-Za-z0-9-]+$ ]] || exit 2
SERVER=$(realpath -e "$SERVER")
mkdir -p "$ROOT"
ROOT=$(realpath -e "$ROOT")
run="$ROOT/runs/$run_id"

require_idle() {
  local pid
  for pid in $(pgrep -f ArmaReforgerServer || true); do
    if [[ "$(readlink "/proc/$pid/exe" 2>/dev/null || true)" == "$SERVER/"* ]]; then
      echo "Another server from this installation is running (PID $pid)" >&2
      exit 1
    fi
  done
}

case "$verb" in
  check)
    require_idle
    [[ -x "$SERVER/ArmaReforgerServer" ]] || { echo 'Retail server missing' >&2; exit 1; }
    manifest="$SERVER/steamapps/appmanifest_1874900.acf"
    if [[ ! -f "$manifest" ]]; then manifest="$SERVER/../../appmanifest_1874900.acf"; fi
    sed -n 's/.*"buildid"[[:space:]]*"\([0-9]*\)".*/build=\1/p' "$manifest"
    python3 - "${5:?port required}" <<'PY'
import socket
import sys
port = int(sys.argv[1])
if not 1 <= port <= 65535:
    raise SystemExit('Invalid UDP port')
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
    sock.bind(('', port))
print('port=' + str(port))
PY
    sha256sum "$SERVER/ArmaReforgerServer"
    ;;
  import)
    mkdir -p "$ROOT/cache" "$run/addons"
    while read -r guid digest; do
      [[ "$guid" =~ ^[A-F0-9]{16}$ && "$digest" =~ ^[a-f0-9]{64}$ ]] || exit 2
      package="$ROOT/cache/$digest"
      if [[ ! -f "$package/ready" ]]; then
        mkdir -p "$package"
        tar -xf "$run/$guid.tar" -C "$package"
        (cd "$package/$guid" && sha256sum -c "$run/$guid.sha256" >/dev/null)
        printf '%s\n' "$digest" > "$package/ready"
      fi
      [[ "$(cat "$package/ready")" == "$digest" ]] || exit 1
      (cd "$package/$guid" && sha256sum -c "$run/$guid.sha256" >/dev/null)
      ln -s "$package/$guid" "$run/addons/$guid"
    done < "$run/packages.txt"
    ;;
  start)
    [[ -f "$run/server-args.txt" ]] || exit 1
    exec 9>"$ROOT/lock"
    flock -n 9 || { echo 'Another ocean trial is running in this workspace' >&2; exit 1; }
    require_idle
    args=()
    while IFS= read -r arg || [[ -n "$arg" ]]; do
      arg=${arg%$'\r'}
      arg=${arg//@RUN@/$run}
      arg=${arg//@SERVER@/$SERVER}
      args+=("$arg")
    done < "$run/server-args.txt"
    cd "$SERVER"
    setsid bash -c 'timeout --foreground --kill-after=15 "$2" ./ArmaReforgerServer "${@:3}"; result=$?; echo "$result" > "$1/exit-code"' \
      _ "$run" "${5:?timeout required}" "${args[@]}" > "$run/server-stdout.log" 2>&1 < /dev/null &
    pid=$!
    printf '%s %s\n' "$pid" "$(awk '{print $22}' "/proc/$pid/stat")" > "$run/process"
    echo "$pid"
    ;;
  status)
    if [[ -f "$run/exit-code" ]]; then echo "exit=$(cat "$run/exit-code")"; fi
    tail -n 120 "$run/server-stdout.log" 2>/dev/null || true
    ;;
  stop)
    [[ -f "$run/process" ]] || exit 0
    read -r pid start < "$run/process"
    [[ -r "/proc/$pid/stat" ]] || exit 0
    [[ "$(awk '{print $22}' "/proc/$pid/stat")" == "$start" ]] || exit 0
    command=$(tr '\0' ' ' < "/proc/$pid/cmdline")
    [[ "$command" == *"$run"* && "$command" == *ArmaReforgerServer* ]] || { echo 'PID no longer belongs to this run' >&2; exit 1; }
    [[ "$(ps -o pgid= -p "$pid" | tr -d ' ')" == "$pid" ]] || exit 1
    kill -TERM -- "-$pid"
    for _ in $(seq 30); do
      [[ -r "/proc/$pid/stat" ]] || exit 0
      [[ "$(awk '{print $22}' "/proc/$pid/stat")" == "$start" ]] || exit 0
      sleep 0.2
    done
    kill -KILL -- "-$pid"
    ;;
  *) echo 'usage: ns-ocean-server.sh check|import|start|status|stop workspace server-directory run-id [port|timeout]' >&2; exit 2 ;;
esac
