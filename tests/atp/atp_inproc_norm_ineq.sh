#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/norm-ineq.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_ATP_RSS_ABORT_MB=2048
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1
cp "$fixture" "$stage/input"
cfg='cfg:select=6,bd_mode=0,avatar=1,sup=1,smt=1,tha=1,awr=1:1'
THVM_TPTP_LANE="$cfg,norm_ineq=1" timeout 11 "$solver" --proof --wall=8 "$stage/input" \
  >"$stage/enabled.out" 2>"$stage/enabled.log"
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/enabled.out" >"$stage/proof.p"
positive='$less(0,$sum(a,$uminus(b)))'
negative='$less(0,$sum($sum(a,1),$uminus($sum(c,1))))'
grep -F 'inference(inequality_normalization,' "$stage/proof.p" |
  tr -d '[:blank:]' | grep -F "$positive" | grep -Fq "$negative"
timeout 14 "$checker" --check --szs "$stage/proof.p" >"$stage/check.log" 2>&1
grep -q '^% SZS status VerifiedGood ' "$stage/check.log"
grep -Fq 'rule=inequality_normalization verdict=VALID' "$stage/check.log"

sed '/inference(inequality_normalization,/s/\$sum(a,1),[[:space:]]*\$uminus(\$sum(c,1))/a,$uminus($sum(c,1))/' \
  "$stage/proof.p" >"$stage/wrong.p"
! cmp -s "$stage/proof.p" "$stage/wrong.p"
timeout 14 "$checker" --check --szs "$stage/wrong.p" >"$stage/wrong.log" 2>&1
grep -q '^% SZS status Unknown ' "$stage/wrong.log"
grep -Fq 'rule=inequality_normalization verdict=UNKNOWN' "$stage/wrong.log"

# Unfolding runs a second pure-predicate pass after normalization.
# All comparisons in the three premises now have positive polarity.
THVM_TPTP_LANE="$cfg,unfold_defs=1,norm_ineq=1" timeout 11 "$solver" --proof --wall=8 "$stage/input" \
  >"$stage/unfolded.out" 2>"$stage/unfolded.log"
grep -q '^% SZS status Theorem ' "$stage/unfolded.out"
sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/unfolded.out" >"$stage/unfolded.p"
test "$(grep -c 'inference(inequality_normalization,' "$stage/unfolded.p")" = 3
timeout 14 "$checker" --check --szs "$stage/unfolded.p" >"$stage/unfolded.check" 2>&1
grep -q '^% SZS status VerifiedGood ' "$stage/unfolded.check"
test "$(grep -c 'rule=inequality_normalization verdict=VALID' "$stage/unfolded.check")" = 3

THVM_TPTP_LANE="$cfg,norm_ineq=0" timeout 11 "$solver" --proof --wall=8 "$stage/input" \
  >"$stage/default.out" 2>"$stage/default.log"
! grep -Fq 'inference(inequality_normalization,' "$stage/default.out"
echo 'inproc integer inequality normalization: ok'
