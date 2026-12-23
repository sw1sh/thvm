#!/usr/bin/env bash
# THVM_TPTP_LANE=NAME,FIELD=VALUE,... runs the named clausal lane with those
# fields changed (tptp_lane_by_name). An unknown name or field is an Error.
# The goal is open, so that nothing answers before the lane.
#
# Usage: tests/atp/atp_inproc_lane_fields.sh [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/input" <<'END'
tff(f_type,type,f: $int > $int).
tff(r_type,type,r: ( $int * $int ) > $o).
tff(step,axiom,! [X: $int] : r(X,f(X))).
tff(join,axiom,! [X: $int,Y: $int,Z: $int] : ( ( r(X,Y) & r(Y,Z) ) => r(X,Z) )).
tff(goal,conjecture,! [X: $int] : r(f(X),X)).
END
run() {
  THVM_TPTP_TRACE=1 THVM_TPTP_LANE=$1 timeout 6 "$solver" --wall=1 "$d/input" > "$d/out" 2>&1 || true
}
run vamp-n10
grep -q '^tptp lane vamp-n10 ' "$d/out"
if grep -q 'tfa_axioms=2' "$d/out"; then echo 'vamp-n10 loads no theory axioms'; exit 1; fi
run vamp-n10,tha=1,awr=1:4
grep -q '^tptp lane vamp-n10 ' "$d/out"
grep -q '^tptp load tfa_axioms=2,' "$d/out"
for lane in vamp-n10,nosuch=1 nosuch,tha=1 vamp-n10,tha=7; do
  run "$lane"
  grep -q '^% SZS status Error ' "$d/out" || { echo "$lane: $(grep -m1 SZS "$d/out")"; exit 1; }
done
echo 'atp_inproc_lane_fields: ok'
