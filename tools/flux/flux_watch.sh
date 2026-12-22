#!/usr/bin/env bash
# Run a FLUX script with a free-memory floor and a time limit.
# Pass the script's exit status through. A watchdog stop returns 99.
# Usage: flux_watch.sh <script.wls> [FLOOR_GB=8] [TIMEOUT_S=400]
set -u
SCRIPT="${1:?usage: flux_watch.sh <script.wls> [FLOOR_GB] [TIMEOUT_S]}"
FLOOR_GB="${2:-8}"
TIMEOUT_S="${3:-400}"
PAGE=$(vm_stat | awk '/page size/{print $8}')
PAGE="${PAGE:-16384}"
FLOOR_PAGES=$(( FLOOR_GB * 1073741824 / PAGE ))

avail_pages() {  # free + inactive + speculative + purgeable = reclaimable/available
  vm_stat | awk '
    /Pages free/{f=$3} /Pages inactive/{i=$3} /Pages speculative/{s=$3} /Pages purgeable/{p=$3}
    END{gsub(/\./,"",f);gsub(/\./,"",i);gsub(/\./,"",s);gsub(/\./,"",p); print f+i+s+p}'
}

# Give the launcher its own process group, separate from other jobs.
set -m
wl -f "$SCRIPT" &
WLPID=$!
set +m

stop_run() {
  local targets target
  # On macOS wl can put WolframKernel in a new process group. Stop the
  # launcher and snapshot parent links before killing it reparents the tree.
  kill -STOP -- "-$WLPID" 2>/dev/null || :
  targets=$(ps -axo pid=,ppid=,pgid= | awk -v root="$WLPID" '
    $1 > 1 {
      parent[$1] = $2
      group[$1] = $3
      if ($3 == root) owned[$1] = 1
    }
    END {
      owned[root] = 1
      do {
        added = 0
        for (pid in parent)
          if (!(pid in owned) && (parent[pid] in owned))
            owned[pid] = added = 1
      } while (added)
      for (pid in owned) {
        if (pid == root) continue
        # Never signal a group led by an unrelated process.
        if (group[pid] == pid) print "-" pid
        print pid
      }
    }
  ')
  for target in $targets "-$WLPID"; do
    kill -KILL -- "$target" 2>/dev/null || :
  done
}
trap stop_run EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'exit 129' HUP

start=$SECONDS
while kill -0 "$WLPID" 2>/dev/null; do
  a=$(avail_pages)
  if [ "${a:-0}" -lt "$FLOOR_PAGES" ]; then
    echo "WATCHDOG: available memory below ${FLOOR_GB} GB" >&2
    exit 99
  fi
  if [ $(( SECONDS - start )) -ge "$TIMEOUT_S" ]; then
    echo "WATCHDOG: timeout after ${TIMEOUT_S}s" >&2
    exit 99
  fi
  sleep 1
done
wait "$WLPID" 2>/dev/null
rc=$?
echo "WATCHDOG: done (rc=$rc)"
exit "$rc"
