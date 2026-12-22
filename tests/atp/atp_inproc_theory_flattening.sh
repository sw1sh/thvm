#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tfa/theory-flattening.p" "$stage/input"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=1,avatar=0,sup=1,smt=1,tha=1,discount=1,fsr=0,bs_off=1,unfold_defs=0,awr=1:1,der=1,updr_off=1,gve=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  grep -Fq "$3" "$stage/$1.check"
}

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=5 "$stage/input" \
    > "$stage/$1.out" 2>"$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' \
    "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood 'rule=resolution verdict=VALID'
}

run ordinary ''
run disabled ,theory_flattening=0
cmp "$stage/ordinary.search" "$stage/disabled.search"
cmp "$stage/ordinary.proof" "$stage/disabled.proof"
if grep -Fq 'theory_flattening' "$stage/ordinary.proof" "$stage/ordinary.search"; then
  exit 1
fi

run enabled ,theory_flattening=1
grep -Fq 'int_less(X0,X1) | a != X0 | b != X1 [theory_flattening ' "$stage/enabled.search"
grep -Fq 'int_less(a,X0) | b != X0 [gve ' "$stage/enabled.search"
grep -Fq 'int_less(a,b) [gve ' "$stage/enabled.search"
test "$(grep -c 'rule=theory_flattening verdict=VALID' "$stage/enabled.check")" = 2
test "$(grep -c 'rule=gaussian_variable_elimination verdict=VALID' "$stage/enabled.check")" = 4
sed '/inference(theory_flattening,/s/a != X0/b != X0/' "$stage/enabled.proof" > "$stage/value.proof"
check value Unknown 'rule=theory_flattening verdict=UNKNOWN'
sed '/inference(gaussian_variable_elimination,/s/\$less(a,X0)/$less(b,X0)/' \
  "$stage/enabled.proof" > "$stage/pivot.proof"
check pivot Unknown 'rule=gaussian_variable_elimination verdict=UNKNOWN'
# Positive normalization reverses the order of the two comparison
# arguments. Both guards must follow the same variable renaming.
run normalized ,theory_flattening=1,norm_ineq=1
test "$(grep -c 'rule=inequality_normalization verdict=VALID' "$stage/normalized.check")" = 7
test "$(grep -c 'rule=gaussian_variable_elimination verdict=VALID' "$stage/normalized.check")" = 4
sed -e '/inference(inequality_normalization,/!b' -e '/a != X1/s/X0/U/g' -e '/a != X1/s/X1/V/g' \
  "$stage/normalized.proof" > "$stage/renamed.proof"
grep -Fq 'a != V | b != U' "$stage/renamed.proof"
check renamed VerifiedGood 'rule=inequality_normalization verdict=VALID'

reject_norm() {
  sed -e '/inference(inequality_normalization,/!b' -e '/a != X/!b' -e "$2" \
    "$stage/normalized.proof" > "$stage/$1.proof"
  check "$1" Unknown 'rule=inequality_normalization verdict=UNKNOWN'
}
reject_norm offset 's/\$sum(X0,1)/$sum(X0,2)/'
reject_norm endpoint 's/\$less(0,/$less(1,/'
reject_norm reversed 's/\$sum(X0,\$uminus(X1))/$sum(X1,$uminus(X0))/'
reject_norm alias 's/a != X1/a != X0/'
reject_norm scope 's/a != X1 | b != X0/a != X0 | b != X1/'
reject_norm side 's/p0(1)/p0(2)/'
reject_norm citation 's/theory(arithmetic)/theory(equality)/'
reject_norm status 's/status(thm)/status(esa)/'
sed '/^tff(bound,/s/\$less(a,b)/$less(b,a)/' "$stage/input" > "$stage/changed"
mv "$stage/changed" "$stage/input"
cp "$stage/enabled.proof" "$stage/original.proof"
check original Unknown 'rule=file verdict=UNKNOWN'
echo 'theory flattening, guard elimination and original input binding passed'
