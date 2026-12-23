#!/usr/bin/env bash
# Typed names declared with several numbers of arguments
# (tools/atp_cli/tff_arity.c): proofs in the problem's names that check, and
# no proof that takes one arity for another.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

verdict() {
  THVM_PROOFCHECK_STRICT=1 timeout 13 "$checker" --check --szs "$1" 2>"$d/why" | grep -o 'Verified[A-Za-z]*\|Unknown' || true
}

# solve NAME STATUS: the problem in $d/input, by both programs. The proof of
# the last is checked and stays in $d/out.
solve() {
  local run
  for run in "$checker --szs --proof --wall=5" "$prover --proof --wall=5"; do
    $run "$d/input" >"$d/out" 2>/dev/null || true
    grep -q "^% SZS status $2 " "$d/out" || { echo "$1: $(grep -m1 SZS "$d/out"), not $2"; exit 1; }
    ! grep -q '_a[0-9]' "$d/out" || { echo "$1: a stand-in name in the proof"; exit 1; }
  done
  [[ $2 != Theorem || $(verdict "$d/out") == VerifiedGood ]] || { echo "$1: $(tail -1 "$d/why")"; exit 1; }
}

cat > "$d/types" <<'END'
tff(node,type,node: $tType).
tff(a,type,a: node).
tff(b,type,b: node).
tff(color_1,type,color: node > $o).
tff(color_2,type,color: ( node * node ) > $o).
tff(color_def,axiom,! [X: node] : ( color(X) <=> ? [Y: node] : color(X,Y) )).
END
{ cat "$d/types"; echo 'tff(edge,axiom,color(a,b)).'; echo 'tff(goal,conjecture,color(a)).'; } > "$d/input"
solve predicates Theorem
cp "$d/out" "$d/good"
sed 's/color(a,b)/color(a)/' "$d/good" > "$d/bad"
[[ $(verdict "$d/bad") != VerifiedGood ]] || { echo "one arity passed for another"; exit 1; }
{ cat "$d/types"; echo 'tff(edge,axiom,color(a,b)).'; echo 'tff(goal,conjecture,color(b)).'; } > "$d/input"
solve predicates_open CounterSatisfiable

# Functions with a constant of the same name, and arithmetic.
cat > "$d/input" <<'END'
tff(f0,type,f: $int).
tff(f1,type,f: $int > $int).
tff(f2,type,f: ( $int * $int ) > $int).
tff(one,axiom,! [X: $int] : ( f(X) = f(X,f) )).
tff(two,axiom,! [X: $int,Y: $int] : ( $greater(f(X,Y),$sum(X,1)) )).
tff(goal,conjecture,$greater(f(f),f)).
END
solve functions Theorem
echo "native_tff_arity: ok"
