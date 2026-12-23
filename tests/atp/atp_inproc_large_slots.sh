#!/usr/bin/env bash
# On first-order input of more than 2000 clauses the fitted slots run before
# the model search, and on smaller input after its opening rounds. A lane that
# works only with the goal's clauses is left out when the input has no goal.
#
# Usage: tests/atp/atp_inproc_large_slots.sh [bin/tptp_inproc]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1
# input N: N clauses, and a goal that does not follow. No model is finite.
input() {
  awk -v n="$1" 'BEGIN {
    print "fof(step,axiom,! [X] : ( p(X) => p(f(X)) ))."
    print "fof(back,axiom,! [X,Y] : ( f(X) = f(Y) => X = Y ))."
    print "fof(start,axiom,! [X] : f(X) != d)."
    print "fof(turn,axiom,! [X,Y] : g(X,Y) = g(Y,X))."
    print "fof(join,axiom,! [X,Y,Z] : g(g(X,Y),Z) = g(X,g(Y,Z)))."
    for (i = 1; i < n; i++) printf "fof(a%d,axiom,( q(g(f(c%d),c%d)) | p(c%d) )).\n", i, i, i + 1, i + 1
    print "fof(on,axiom,! [X] : ( q(X) => q(f(g(X,X))) ))."
    print "fof(off,axiom,! [X] : ( ~ q(X) | ~ p(g(X,f(X))) ))."
    print "fof(goal,conjecture,p(d))."
  }' > "$d/input"
}
# line LANE: the first trace line of a lane whose name matches.
line() {
  awk -v re="^tptp lane $1" '$0 ~ re { print NR; exit }' "$d/log"
}
input 2400
timeout 12 "$solver" --wall=4 "$d/input" > /dev/null 2> "$d/log" || true
slot=$(line 'vs-') model=$(line 'fmb')
[[ -n $slot && ( -z $model || $slot -lt $model ) ]] || { echo "2400 clauses: slot at ${slot:-none}, model search at ${model:-none}"; exit 1; }
input 300
timeout 12 "$solver" --wall=4 "$d/input" > /dev/null 2> "$d/log" || true
slot=$(line 'vs-') model=$(line 'fmb')
[[ -n $slot && -n $model && $model -lt $slot ]] || { echo "300 clauses: slot at ${slot:-none}, model search at ${model:-none}"; exit 1; }

cat > "$d/input" <<'END'
tff(f_type,type,f: $int > $int).
tff(r_type,type,r: ( $int * $int ) > $o).
tff(step,axiom,! [X: $int] : r(X,f(X))).
tff(join,axiom,! [X: $int,Y: $int,Z: $int] : ( ( r(X,Y) & r(Y,Z) ) => r(X,Z) )).
END
timeout 12 "$solver" --wall=4 "$d/input" > /dev/null 2> "$d/log" || true
grep -q '^tptp lane vamp-n10 ' "$d/log"
if grep '^tptp lane vamp-sos ' "$d/log"; then echo 'a goal-directed lane ran without a goal'; exit 1; fi
echo 'atp_inproc_large_slots: ok'
