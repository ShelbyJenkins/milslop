#!/usr/bin/env bash
# Server-host side of Run-MS_BurnIn.ps1 and of Invoke-MooringRegression.ps1 -ServerHost. The PC copies
# this file to the host before every run and calls one verb per SSH command.
set -euo pipefail

BURNIN="$HOME/reforger/burnin"
SERVER="$HOME/reforger/server"
# A private playtest host keeps its only install for the runtime container.
PRIVATE_SERVER="$HOME/.cache/milslop/server"
if [[ ! -x "$SERVER/ArmaReforgerServerDiag" && -x "$PRIVATE_SERVER/ArmaReforgerServerDiag" ]]; then SERVER=$PRIVATE_SERVER; fi
CACHE="$BURNIN/addons"
SHARE="$BURNIN/share"
SHARE_PORT=2080
LOCK="$BURNIN/lock"
APP=1874900

fail() { echo "$*" >&2; exit 1; }

run_dir() {
  [[ "${1:-}" =~ ^[A-Za-z0-9-]+$ ]] || fail "invalid run id: ${1:-}"
  echo "$BURNIN/runs/$1"
}

addon_name() {
  [[ "${1:-}" =~ ^[A-Za-z0-9_][A-Za-z0-9_.-]*$ ]] || fail "invalid add-on directory: ${1:-}"
}

# A burn-in server holds the lock for its whole life; the add-on cache must not change under it.
require_idle() {
  exec 8>"$LOCK"
  flock -n 8 || fail "a burn-in server is running on $(hostname)"
}

# Servers started from this installation, whoever started them.
install_servers() {
  local pid
  for pid in $(pgrep -f ArmaReforgerServer || true); do
    if [[ "$(readlink "/proc/$pid/exe" 2>/dev/null || true)" == "$SERVER/"* ]]; then echo "$pid"; fi
  done
}

cmd_check() {
  local build busy=0 port
  build=$(sed -n 's/.*"buildid"[[:space:]]*"\([0-9]*\)".*/\1/p' "$SERVER/steamapps/appmanifest_$APP.acf" 2>/dev/null || true)
  exec 9>"$LOCK"
  flock -n 9 || busy=1
  exec 9>&-
  for port in $(seq 2001 2099); do
    if [[ -z "$(ss -Hlun "sport = :$port")" ]]; then break; fi
  done
  echo "build=$build"
  echo "busy=$busy"
  echo "servers=$(install_servers | wc -l)"
  echo "address=$(awk '{print $3}' <<< "${SSH_CONNECTION:-}")"
  echo "port=$port"
  echo "memory=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)"
}

cmd_update() {
  exec 9>"$LOCK"
  flock -n 9 || fail "the server installation is in use on $(hostname)"
  [[ -z "$(install_servers)" ]] || fail "a server from $SERVER is running; not updating it"
  "$HOME/reforger/steamcmd-wrap.sh" +force_install_dir "$SERVER" +login anonymous +app_update "$APP" +quit
}

cmd_fingerprints() {
  local dir name
  mkdir -p "$CACHE/.fingerprints"
  for dir in "$CACHE"/*/; do
    [[ -d "$dir" ]] || continue
    name=$(basename "$dir")
    echo "$name $(cat "$CACHE/.fingerprints/$name" 2>/dev/null || echo -)"
  done
}

cmd_receive() {
  addon_name "${1:-}"
  require_idle
  rm -rf "${CACHE:?}/.incoming/$1"
  mkdir -p "$CACHE/.incoming"
}

cmd_commit() {
  addon_name "${1:-}"
  [[ "${2:-}" =~ ^[0-9a-f]{40}$ ]] || fail "invalid fingerprint: ${2:-}"
  [[ -d "$CACHE/.incoming/$1" ]] || fail "nothing received for $1"
  require_idle
  rm -rf "${CACHE:?}/$1"
  mv "$CACHE/.incoming/$1" "$CACHE/$1"
  mkdir -p "$CACHE/.fingerprints"
  echo "$2" > "$CACHE/.fingerprints/$1"
}

# Only the gproj closure mounts, but a stale copy of a renamed add-on would duplicate its GUID.
cmd_prune() {
  local dir name wanted keep
  require_idle
  for dir in "$CACHE"/*/; do
    [[ -d "$dir" ]] || continue
    name=$(basename "$dir")
    keep=0
    for wanted in "$@"; do
      if [[ "$wanted" == "$name" ]]; then keep=1; fi
    done
    if (( keep == 0 )); then
      rm -rf "${CACHE:?}/$name" "$CACHE/.fingerprints/$name"
      echo "removed $name"
    fi
  done
}

cmd_start() {
  local run max line root server=$SERVER args=()
  run=$(run_dir "${1:-}")
  root=$run
  max=${2:-}
  [[ "$max" =~ ^[0-9]+$ ]] || fail "invalid time limit: $max"
  [[ -f "$run/server-args.txt" ]] || fail "missing $run/server-args.txt"
  if [[ "$SERVER" == "$PRIVATE_SERVER" ]]; then
    root=/opt/reforger/run
    server=/opt/reforger/server
  fi
  while IFS= read -r line || [[ -n "$line" ]]; do
    line=${line%$'\r'}
    line=${line//@CACHE@/$CACHE}
    line=${line//@RUN@/$root}
    line=${line//@SERVER@/$server}
    args+=("$line")
  done < "$run/server-args.txt"
  exec 9>"$LOCK"
  flock -n 9 || fail "another burn-in server is running on $(hostname)"
  rm -f "$run/server.pid" "$run/exit-code" "$run/container.id"
  # The server inherits the locks. timeout caps a run whose PC side never returns.
  if [[ "$SERVER" == "$PRIVATE_SERVER" ]]; then
    [[ "${args[*]}" != *"$CACHE"* ]] || fail "the runtime container does not mount the add-on cache"
    exec 8>/run/lock/milslop-private.lock
    flock -n 8 || fail "the private server install is in use on $(hostname)"
    # The container runs as uid 1000, and Windows SCP creates root-only directories.
    mkdir -p "$run/server"
    chgrp -R 1000 "$run"
    chmod -R g+rX "$run"
    chown 1000 "$run/server"
    setsid bash -c 'docker run --rm --init --pull never --cidfile "$1/container.id" --network host --user 1000:1000 \
        --workdir /opt/reforger/server -v "$3:/opt/reforger/server:ro" -v "$1:/opt/reforger/run" milslop-private-runtime \
        timeout --kill-after=60 "$2" ./ArmaReforgerServerDiag "${@:4}" & echo $! > "$1/server.pid"; wait $!; echo $? > "$1/exit-code"' \
      _ "$run" "$max" "$SERVER" "${args[@]}" > "$run/server-stdout.log" 2>&1 < /dev/null &
  else
    cd "$SERVER"
    setsid bash -c 'timeout --kill-after=60 "$2" "${@:3}" & echo $! > "$1/server.pid"; wait $!; echo $? > "$1/exit-code"' \
      _ "$run" "$max" ./ArmaReforgerServerDiag "${args[@]}" > "$run/server-stdout.log" 2>&1 < /dev/null &
  fi
  for _ in $(seq 50); do
    if [[ -s "$run/server.pid" ]]; then cat "$run/server.pid"; return 0; fi
    sleep 0.1
  done
  fail "the server did not start; see $run/server-stdout.log"
}

# Serves the add-ons, the run's world and Join-MS_BurnIn to other PCs on the LAN while the server runs.
cmd_share() {
  local run max version line previous="" address="" gproj="" addons="" dir name fingerprint tarball
  run=$(run_dir "${1:-}")
  max=${2:-}
  version=${3:-}
  [[ "$max" =~ ^[0-9]+$ ]] || fail "invalid time limit: $max"
  while IFS= read -r line || [[ -n "$line" ]]; do
    line=${line%$'\r'}
    case "$previous" in
      -addr) address=$line ;;
      -gproj) gproj=${line#@CACHE@/} ;;
      -addons) addons=$line ;;
    esac
    previous=$line
  done < "$run/server-args.txt"
  [[ -n "$address" && -n "$gproj" && -n "$addons" ]] || fail "server-args.txt lacks -addr, -gproj or -addons"
  [[ -z "$(ss -Hltn "sport = :$SHARE_PORT")" ]] || fail "TCP port $SHARE_PORT is in use on $(hostname)"
  mkdir -p "$SHARE/addons"
  rm -f "$SHARE/index.txt"
  {
    echo "run=$1"
    echo "version=$version"
    echo "address=$address"
    echo "gproj=$gproj"
    echo "addons=$addons"
    for dir in "$CACHE"/*/; do
      [[ -d "$dir" ]] || continue
      name=$(basename "$dir")
      fingerprint=$(cat "$CACHE/.fingerprints/$name")
      tarball="$SHARE/addons/$name.$fingerprint.tar"
      if [[ ! -f "$tarball" ]]; then
        tar -cf "$tarball.partial" -C "$CACHE" "$name"
        mv "$tarball.partial" "$tarball"
      fi
      echo "addon=$name $fingerprint"
    done
  } > "$SHARE/index.partial"
  # Keep only the current archive of each add-on.
  for tarball in "$SHARE"/addons/*.tar; do
    [[ -f "$tarball" ]] || continue
    name=$(basename "$tarball" .tar)
    grep -qxF "addon=${name%.*} ${name##*.}" "$SHARE/index.partial" || rm -f "$tarball"
  done
  tar -cf "$SHARE/world.tar" -C "$run/server/profile" MSBurnIn
  cp "$BURNIN/bin/Join-MS_BurnIn.cmd" "$SHARE/"
  # A PC that cannot resolve this host still reaches it from the downloaded script.
  sed "s/^\(\s*\[string\]\$ServerHost = \)'[^']*'/\1'${address%:*}'/" "$BURNIN/bin/Join-MS_BurnIn.ps1" > "$SHARE/Join-MS_BurnIn.ps1"
  mv "$SHARE/index.partial" "$SHARE/index.txt"
  setsid timeout "$max" python3 -m http.server "$SHARE_PORT" --bind "${address%:*}" --directory "$SHARE" \
    > "$run/share.log" 2>&1 < /dev/null &
  echo $! > "$run/share.pid"
  echo "url=http://${address%:*}:$SHARE_PORT/"
}

# Reports liveness, then the console.log lines after the first $2 lines that the PC parses.
cmd_status() {
  local run from pid server log total ssh_peer=${SSH_CONNECTION:-}
  run=$(run_dir "${1:-}")
  from=${2:-0}
  [[ "$from" =~ ^[0-9]+$ ]] || fail "invalid line offset: $from"
  pid=$(cat "$run/server.pid" 2>/dev/null || true)
  if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then echo "alive=1"; else echo "alive=0"; fi
  if [[ -f "$run/exit-code" ]]; then echo "exit=$(cat "$run/exit-code")"; fi
  # The PC stamps this line into server-feed.log; the server's CPU time does not depend on the PC's load.
  server=$(pgrep -P "$pid" 2>/dev/null | head -n 1 || true)
  if [[ -n "$server" && -r "/proc/$server/stat" ]]; then
    echo "cpu seconds=$(awk -v hz="$(getconf CLK_TCK)" '{printf "%.1f", ($14 + $15) / hz}' "/proc/$server/stat") load=$(cut -d' ' -f1 /proc/loadavg)"
  fi
  echo "memory=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)"
  log=$(find "$run/server" -name console.log -print -quit 2>/dev/null || true)
  if [[ -z "$log" ]]; then echo "lines=0"; return 0; fi
  total=$(wc -l < "$log")
  echo "lines=$total"
  (( total > from )) || return 0
  sed -n "$((from + 1)),${total}p;${total}q" "$log" | awk -v pc="${ssh_peer%% *}" '
    /Creating game instance\(/ { if (match($0, /version [0-9][0-9.]*/)) print "version=" substr($0, RSTART + 8, RLENGTH - 8) }
    /Starting RPL server, listening/ { print "listening=1" }
    /MS_HOST event=configuration_accepted/ { print "ready=1" }
    /MS_HOST event=phase / { print "phase " $0 }
    /MS_HOST event=configuration_failed/ { print "failure " $0 }
    /Server L2 authenticating connection/ && pc != "" && (index($0, "endpoint=" pc ":") || index($0, "endpoint=[" pc "]:")) { print "pc " $0 }
    /NETWORK +: Player (connected|disconnected): connectionID=|RPL +: Server (event Disconnected|L2 recv Disconnect) \(/ { print "peer " $0 }
    /FPS: [0-9.]+, frame time/ { print "stats " $0 }
    /MS_BURNIN_PERF |VDEP_SPAWN event=slow_candidate_build |RV_CURTAIN_SMOKE event=wall_layout_resolved / { print "perf " $0 }
    /RV_VEHICLE_CORRECTIONS / { print "test " $0 }
    /SCRIPT +\(E\)/ { count["script_error"]++ }
    /SCRIPT +\(F\)|ENGINE +\(F\)/ { count["fatal"]++ }
    /Virtual Machine Exception/ { count["vm_exception"]++ }
    /RPL +\(E\)/ { count["replication_error"]++ }
    /Out of memory/ { count["out_of_memory"]++ }
    /MS_HOST event=configuration_failed/ { count["start_failed"]++ }
    END { for (key in count) print "count." key "=" count[key] }'
}

# Prints the run's console.log lines after the first $2, then their total.
cmd_log() {
  local run from log total=0
  run=$(run_dir "${1:-}")
  from=${2:-0}
  [[ "$from" =~ ^[0-9]+$ ]] || fail "invalid line offset: $from"
  log=$(find "$run/server" -name console.log -print -quit 2>/dev/null || true)
  if [[ -n "$log" ]]; then
    total=$(wc -l < "$log")
    if (( total > from )); then sed -n "$((from + 1)),${total}p;${total}q" "$log"; fi
  fi
  echo "lines=$total"
}

cmd_stop() {
  local run pid command log
  run=$(run_dir "${1:-}")
  pid=$(cat "$run/share.pid" 2>/dev/null || true)
  if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
    command=$(tr '\0' ' ' < "/proc/$pid/cmdline")
    if [[ "$command" == *"http.server $SHARE_PORT"* ]]; then kill -TERM "$pid"; fi
  fi
  if [[ -s "$run/share.pid" ]]; then rm -f "$SHARE/index.txt" "$SHARE/world.tar"; fi
  pid=$(cat "$run/server.pid" 2>/dev/null || true)
  [[ -n "$pid" ]] || return 0
  kill -0 "$pid" 2>/dev/null || return 0
  command=$(tr '\0' ' ' < "/proc/$pid/cmdline")
  [[ "$command" == *"$run/"* ]] || fail "process $pid is not this run's server"
  log=$(find "$run/server" -name console.log -print -quit 2>/dev/null || true)
  if [[ -n "$log" ]]; then wc -l < "$log" > "$run/stop-log-line"; fi
  if [[ -s "$run/container.id" ]]; then
    docker stop -t 75 "$(cat "$run/container.id")" > /dev/null
    return 0
  fi
  kill -TERM "$pid"
  for _ in $(seq 75); do
    kill -0 "$pid" 2>/dev/null || return 0
    sleep 1
  done
  kill -KILL -- "-$pid"
}

cmd_clean() {
  local run pid
  run=$(run_dir "${1:-}")
  pid=$(cat "$run/server.pid" 2>/dev/null || true)
  if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then fail "the run's server is still running"; fi
  rm -rf "$run"
}

mkdir -p "$CACHE" "$BURNIN/runs"
verb=${1:-}
shift || true
case "$verb" in
  check) cmd_check ;;
  update) cmd_update ;;
  fingerprints) cmd_fingerprints ;;
  receive) cmd_receive "$@" ;;
  commit) cmd_commit "$@" ;;
  prune) cmd_prune "$@" ;;
  start) cmd_start "$@" ;;
  share) cmd_share "$@" ;;
  status) cmd_status "$@" ;;
  log) cmd_log "$@" ;;
  stop) cmd_stop "$@" ;;
  clean) cmd_clean "$@" ;;
  *) fail "usage: burnin-server.sh check|update|fingerprints|receive|commit|prune|start|share|status|log|stop|clean" ;;
esac
