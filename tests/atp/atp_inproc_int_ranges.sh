#!/usr/bin/env bash
# A quantifier over a short range of integers becomes its values where the
# problem has no other integer term (tools/atp_cli/tff_ranges.c), and the
# proof that uses them replays.
#
# Usage: tests/atp/atp_inproc_int_ranges.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
fail() {
  cut -c1-200 "$tmp/trace" | head -40 >&2
  echo "integer ranges: $1" >&2
  exit 1
}
run() {   # STATUS
  THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 timeout 12 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/trace" || true
  grep -q "^% SZS status $1 " "$tmp/out" || fail "not $1: $(grep -m1 'SZS status' "$tmp/out")"
}

cat > "$tmp/input" <<'P'
tff(state_type, type, state: $tType).
tff(a_type, type, a: state).
tff(p_type, type, p: (state * $int) > $o).
tff(q_type, type, q: (state * $int) > $o).
tff(r_type, type, r: state > $o).
tff(step, axiom, ! [S: state, B: $int] : ((~ $less(B,0) & $less(B,3)) => (p(S,B) => q(S,B)))).
tff(all, axiom, ! [S: state] : ((q(S,0) & q(S,1) & q(S,2)) => r(S))).
tff(start, axiom, ! [B: $int] : (($lesseq(0,B) & $greatereq(2,B)) => p(a,B))).
tff(goal, conjecture, r(a)).
P
run Theorem
! grep -q 'int_less' "$tmp/trace" || fail 'a comparison is left'
sed -n '/^% SZS output start Proof/,/^% SZS output end Proof/p' "$tmp/out" > "$tmp/proof"
timeout 14 "$checker" --check --szs "$tmp/proof" > "$tmp/check" 2>&1 || true
grep -q '^% SZS status VerifiedGood ' "$tmp/check" || { cut -c1-300 "$tmp/proof" "$tmp/check" >&2; fail 'the proof is not verified'; }

# One value too many is no theorem, and the proof of the other problem is none
# of this one.
sed 's/\$greatereq(2,B)/$greatereq(1,B)/' "$tmp/input" > "$tmp/fewer"
mv "$tmp/fewer" "$tmp/input"
timeout 14 "$checker" --check --szs "$tmp/proof" > "$tmp/check" 2>&1 || true
! grep -q '^% SZS status VerifiedGood ' "$tmp/check" || fail 'a proof from other axioms is verified'
THVM_TPTP_TRACE=1 timeout 12 "$solver" --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/trace" || true
! grep -q '^% SZS status Theorem ' "$tmp/out" || fail 'a value outside the range was used'
echo 'inproc integer ranges: ok'
