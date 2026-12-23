#!/usr/bin/env bash
# FindProof --check answers for a check that hangs or dies.
#
# The check runs in a child process. Its original is a FIFO that nobody
# writes, so the child waits when it opens it:
#   stopped (SIGSTOP), its own alarm cannot end it: the parent prints
#     Unknown and exits 0 a second after THVM_PROOFCHECK_WALL;
#   ended by SIGSEGV, as a crash would: the parent prints Unknown at once,
#     names the signal and exits 1, so that no caller takes a crash for a
#     refusal.
#
# Usage: tests/atp/check_proof_worker.sh [bin/FindProof]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=3
cd "$stage"
mkfifo input
printf '%s\n' \
  "fof(a,axiom,p,file('input',a))." \
  "fof(b,negated_conjecture,~p,file('input',b))." \
  "fof(c,plain,\$false,inference(resolution,[status(thm)],[a,b]))." >proof.p

# signal_child NAME SIGNAL EXIT SECONDS
signal_child() {
  local name=$1 signal=$2 want=$3 limit=$4 child= start=$SECONDS rc=0
  timeout 20 "$checker" --check --szs proof.p >"$name.out" 2>"$name.err" &
  local run=$!
  for _ in $(seq 1 100); do
    local parent
    parent=$(pgrep -P "$run" || true)
    if [ -n "$parent" ]; then
      child=$(pgrep -P "$parent" || true)
    fi
    if [ -n "$child" ]; then
      break
    fi
    sleep 0.02
  done
  if [ -z "$child" ]; then
    echo "FAIL: $name: the check has no child process"
    return 1
  fi
  sleep 0.5
  kill "-$signal" "$child"
  wait "$run" || rc=$?
  if [ "$rc" -ne "$want" ] || [ $((SECONDS - start)) -gt "$limit" ] ||
     ! grep -Fxq '% SZS status Unknown for proof.p' "$name.out"; then
    echo "FAIL: $name: exit $rc after $((SECONDS - start)) s"
    cat "$name.out" "$name.err"
    return 1
  fi
}

signal_child stopped STOP 0 6
signal_child crashed SEGV 1 3
grep -Fq "the check of proof.p died (signal 11)" crashed.err
echo "check_proof_worker: ok"
