#!/usr/bin/env bash
# Exercise both watchdogs without running a kernel or probing other users' jobs.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
export tmp
cleanup() {
  for file in "$tmp/child" "$tmp/grandchild"; do
    if [ -s "$file" ]; then
      kill "$(cat "$file")" 2>/dev/null || :
    fi
  done
  if [ -n "${foreign:-}" ]; then
    kill "$foreign" 2>/dev/null || :
    wait "$foreign" 2>/dev/null || :
  fi
  rm -rf "$tmp"
}
trap cleanup EXIT

cat > "$tmp/wl" <<'STUB'
#!/usr/bin/env bash
# On macOS wl can launch a kernel in its own process group. Use job
# control twice so the watchdog has to follow both parent links.
if [ "$1" = kernel ]; then
  set -m
  sleep 30 &
  kid=$!
  echo "$kid" > "$tmp/grandchild"
  /bin/ps -p "$PPID,$$,$kid" -o pid=,pgid= > "$tmp/groups"
  echo "$$" > "$tmp/child"
  wait
  exit
fi
if [ "$2" = split ]; then
  set -m
  "$0" kernel &
  wait
  exit
fi
sleep 30 &
echo "$!" > "$tmp/child"
case "$2" in
  fail) exit 7 ;;
  brief) sleep 1 ;;
  hold) wait ;;
  *) exit 0 ;;
esac
STUB
cp "$tmp/wl" "$tmp/wolframscript"
cat > "$tmp/vm_stat" <<'STUB'
#!/usr/bin/env bash
echo 'Mach Virtual Memory Statistics: (page size of 16384 bytes)'
if [ "${low:-}" = yes ] && [ -s "$tmp/child" ]; then
  echo 'Pages free: 1.'
else
  echo 'Pages free: 2097152.'
fi
STUB
# A legacy kernel search must never see real processes during this test.
cat > "$tmp/pgrep" <<'STUB'
#!/usr/bin/env bash
[ -s "$tmp/child" ] && echo "$foreign"
STUB
cat > "$tmp/ps" <<'STUB'
#!/usr/bin/env bash
# Only a kernel in the launcher's own group may trip the memory cap.
if [ "$*" = "-axo pid=,ppid=,pgid=" ]; then
  exec /bin/ps "$@"
elif [ "$*" = "-axo pgid=,pid=,rss=,comm=" ]; then
  echo "0 $foreign 800000 WolframKernel"
  if [ -s "$tmp/child" ]; then
    child=$(cat "$tmp/child")
    group=$(/bin/ps -p "$child" -o pgid=)
    [ -z "$group" ] || echo "$group $child 4096 WolframKernel"
  fi
elif [ "${busy:-}" = yes ]; then
  echo "$foreign 800000 WolframKernel -runfirst Unprotect"
fi
STUB
chmod +x "$tmp"/{pgrep,ps,vm_stat,wl,wolframscript}
export PATH="$tmp:$PATH"
sleep 60 &
foreign=$!
export foreign

check() {
  local expected=$1 rc=0 child file
  shift
  rm -f "$tmp/child" "$tmp/grandchild" "$tmp/groups"
  bash "$@" || rc=$?
  if [ "$rc" != "$expected" ]; then
    echo "$* returned $rc, expected $expected" >&2
    exit 1
  fi
  kill -0 "$foreign"
  if [ "$expected" = 3 ]; then
    test ! -f "$tmp/child"
  else
    test -s "$tmp/child"
    if [ "$2" = split ]; then
      test -s "$tmp/grandchild"
      awk 'NF != 2 || $1 != $2 || seen[$1]++ {bad=1} END {exit bad || NR != 3}' "$tmp/groups"
    fi
    # Give the system a moment to reap killed descendants.
    sleep 0.1
    for file in "$tmp/child" "$tmp/grandchild"; do
      [ -s "$file" ] || continue
      child=$(cat "$file")
      if kill -0 "$child" 2>/dev/null; then
        echo "$* left its ${file##*/} running" >&2
        exit 1
      fi
      rm -f "$file"
    done
  fi
}

flux=tools/flux/flux_watch.sh
guard=tools/guards/wolframscript_guarded.sh
check 0 "$flux" pass
check 7 "$flux" fail
check 99 "$flux" hold 8 1
low=yes check 99 "$flux" hold
low=yes check 99 "$flux" split
check 99 "$flux" split 8 2
check 0 "$guard" -m 8 brief
check 7 "$guard" fail
check 137 "$guard" -m 1 hold
check 124 "$guard" -w 2 hold
busy=yes check 3 "$guard" hold
echo "Watchdog checks passed"
