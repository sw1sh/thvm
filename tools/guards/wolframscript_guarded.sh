#!/bin/bash
# Run wolframscript with a wall timeout and a per-kernel resident memory
# limit. Return its status, or 137 if a kernel exceeds the memory limit.
# Usage:
#   tools/guards/wolframscript_guarded.sh [-w WALL] [-m RSS_MB] script.wls [args...]
#
#   -w WALL    wall-clock seconds (default 60)
#   -m RSS_MB  RSS cap in megabytes for the spawned WolframKernel (default 2000)
#
# Defaults are conservative.  Override only if you know the case fits.
# Never raise the RSS cap above 4000 without explicit user confirmation.

set -u

WALL=60
RSS_MB=2000

while getopts "w:m:" opt; do
  case $opt in
    w) WALL=$OPTARG ;;
    m) RSS_MB=$OPTARG ;;
    *) echo "usage: $0 [-w WALL] [-m RSS_MB] script.wls [args...]" >&2; exit 2 ;;
  esac
done
shift $((OPTIND - 1))

if [ $# -lt 1 ]; then
  echo "usage: $0 [-w WALL] [-m RSS_MB] script.wls [args...]" >&2
  exit 2
fi

SCRIPT="$1"
shift

# Refuse to start alongside an oversized script kernel. Interactive
# notebooks lack the script-mode signature and may stay open.
STALE_KERNS=$(ps -axo pid,rss,command | awk '
    /WolframKernel/ && /-runfirst Unprotect/ && !/awk/ {print $1":"$2}
')
if [ -n "$STALE_KERNS" ]; then
  BIG_KERNS=$(echo "$STALE_KERNS" | awk -F: '$2 > 512000 {print $1}' | tr '\n' ' ')
  if [ -n "$BIG_KERNS" ]; then
    echo "[guard] REFUSING SPAWN: script-mode WolframKernel(s) over 500MB RSS already alive" >&2
    echo "        $STALE_KERNS" >&2
    echo "        big kernels (>500MB RSS): $BIG_KERNS" >&2
    exit 3
  fi
fi

# Job control gives the launcher its own process group. Check every
# kernel in that group, including those started before the first poll.
set -m
timeout -k 2 "$WALL" wolframscript -script "$SCRIPT" "$@" &
WS_PID=$!
set +m
stop_run() { kill -KILL -- "-$WS_PID" 2>/dev/null || :; }
trap stop_run EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP

RSS_CAP_KB=$((RSS_MB * 1024))
while kill -0 "$WS_PID" 2>/dev/null; do
  sleep 0.5
  over=$(ps -axo pgid=,pid=,rss=,comm= | awk -v group="$WS_PID" -v cap="$RSS_CAP_KB" '
    $1 == group && $3 > cap && /WolframKernel/ {print "pid=" $2 " RSS=" $3 "KB"}
  ')
  if [ -n "$over" ]; then
    echo "[guard] WolframKernel $over exceeds ${RSS_CAP_KB}KB" >&2
    exit 137
  fi
done
wait "$WS_PID" 2>/dev/null
