#!/usr/bin/env bash
# Usage: tests/atp/atp_inproc_naming_ages.sh [bin/tptp_inproc [bin/FindProof]]
set -euo pipefail
inproc=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
problem=$(cd "$(dirname "$0")" && pwd)/data/inproc_lanes/naming_ages.p
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_ATP_RSS_ABORT_MB=2048
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:vq=1,s2a_formula=1,s2at=5,avatar=0,sup=1,awr=1:0,sims_off=1

check_ages() {
  local mode option name
  for mode in 1 2 3; do
    for option in 0 1; do
      name=$mode-$option
      THVM_TPTP_LANE="$cfg,cnf=$mode,nm=2,s2a_naming=$option" \
        "$inproc" --wall=5 --proof "$tmp/input" > "$tmp/$name.out" 2> "$tmp/$name.trace"
      grep -q '^% SZS status Theorem ' "$tmp/$name.out"
      sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
      "$checker" --szs --check "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
      grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
      awk -v mode="$mode" -v option="$option" '
        /^\[TP\] final:/ {
          definition = mode == 1 ? /~def[0-9]+\(/ : /def[0-9]+\(/ && !/[ ~]r\(/
          age = /goal:1/ ? 0 : /[ ~]t\(/ || (option && definition) ? 255 : 1
          if ($0 !~ (",age:" age "}")) {
            print "wrong input age: " $0 " (expected " age ")" > "/dev/stderr"
            bad++
          }
          seen[age]++
          definitions += definition
        }
        END {
          expected = mode == 1 ? 16 : mode == 2 ? 12 : 8
          if (bad || definitions != expected || !seen[0] || !seen[1] || !seen[255]) exit 1
        }
      ' "$tmp/$name.trace"
    done
  done
}
cp "$problem" "$tmp/input"
check_ages
# On the age-only PG lane, the third pick moves from a definition to an axiom.
grep -Eq '^\[TG\] active: 3\. ~def.*a:1,' "$tmp/1-0.trace"
grep -Eq '^\[TG\] active: 3\. .*q\(X0\).*a:1,' "$tmp/1-1.trace"

# Restore the queue experiment's original order without a second copy.
awk 'NR == 1 { named = $0; next } /^fof\(goal,/ { print named } { print }' "$problem" > "$tmp/input"
check_ages
echo 'inproc naming ages: ok'
