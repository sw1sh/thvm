#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/smt-predicate.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$fixture" "$stage/input"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
export THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1

run() {
  local name=$1 options=$2
  THVM_TPTP_LANE="$cfg,smt_pred=1,$options" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    >"$stage/$name.out" 2>"$stage/$name.trace"
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  grep -Eq 'model arithmetic conflict: step=0 .*core .+\(passive\)' "$stage/$name.trace"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/$name.out" >"$stage/$name.proof"
  sed -n 's/^\[TG\] non-splittable: //p' "$stage/$name.trace" >"$stage/$name.units"
}

check() {
  local name=$1 status=$2 detail=$3
  if ! timeout 14 "$checker" --check --szs "$stage/$name.proof" >"$stage/$name.log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.proof" "$stage/$name.log" ||
     ! grep -Fq "$detail" "$stage/$name.log"; then
    printf '%s: expected %s and %s\n' "$name" "$status" "$detail" >&2
    cat "$stage/$name.log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/smt_units.proof" >"$stage/$name.proof"
  if cmp -s "$stage/smt_units.proof" "$stage/$name.proof"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}

run smt_units vavatar=1,acc=0
run acc_units vavatar=1,acc=1
run ordinary vavatar=0,acc=0

# The equality, both bounds, both predicate literals and three numeral disequalities.
printf '%s\n' '1' '~2' '~3' '4' '~5' '~6' '~7' '~8' >"$stage/expected.units"
for name in smt_units acc_units; do
  diff -u "$stage/expected.units" "$stage/$name.units"
  grep '^tff(ssp[0-9][0-9]*, plain,' "$stage/$name.proof" >"$stage/$name.splits"
  check "$name" VerifiedGood 'step=sat_ref rule=avatar_sat_refutation verdict=VALID'
  for step in ssp0 ssp6 ssp8; do
    grep -Fq "step=$step rule=avatar_split_clause verdict=VALID" "$stage/$name.log"
  done
done
diff -u "$stage/acc_units.splits" "$stage/smt_units.splits"
grep -Fxq 'tff(ssp6, plain, mark(c), inference(avatar_split_clause, [status(thm)], [c3])).' "$stage/smt_units.splits"
grep -Fxq 'tff(ssp8, plain, ~ (mark($product(2,d))), inference(avatar_split_clause, [status(thm)], [c4])).' "$stage/smt_units.splits"
test ! -s "$stage/ordinary.units"
check ordinary VerifiedGood 'rule=theory_tautology_sat_conflict verdict=VALID'

reject positive_sign ssp6 avatar_split_clause 's/plain, mark(c),/plain, ~ (mark(c)),/'
reject negative_sign ssp8 avatar_split_clause 's/~ (mark(\$product(2,d)))/mark($product(2,d))/'
reject missing_split_source ssp6 avatar_split_clause 's/\[c3\]/[]/'
reject wrong_split_source ssp8 avatar_split_clause 's/\[c4\]/[c3]/'
for step in ssp0 ssp6 ssp8 sct8; do
  reject "omit_$step" sat_ref avatar_sat_refutation "s/$step, //;s/, $step\]/]/"
done

sed '/^tff(marked,/s/mark(c)/mark(p)/' "$fixture" >"$stage/input"
if cmp -s "$fixture" "$stage/input"; then
  printf 'changed_original: mutation did not change the input\n' >&2
  exit 1
fi
cp "$stage/smt_units.proof" "$stage/changed_original.proof"
check changed_original Unknown 'step=f3 rule=file verdict=UNKNOWN'

echo 'inproc SMT ground-unit naming and strict replay: ok'
