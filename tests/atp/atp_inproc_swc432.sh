#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
problem=${3:-${TPTP:?supply SWC432_1.p as argument 3 or set TPTP}/Problems/SWC/SWC432_1.p}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$problem" "$stage/input"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=14,avatar=1,sp=1,sup=1,discount=1,lpo=1,fsr=1,der=1,age_depth=1,bd_mode=0,nwc10=50,unfold_defs=1,drc=1,bs_off=1,gtg=4,gtgl=2,awr=1:16,thi=2,smt=1,ev=1,tha=1,vorder=1,smt_fixed=1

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
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/attempt.proof" >"$stage/$name.proof"
  if cmp -s "$stage/attempt.proof" "$stage/$name.proof"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}

THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_LANE="$cfg" \
  timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/attempt.out" 2>"$stage/attempt.trace"
grep -q '^% SZS status Theorem ' "$stage/attempt.out"
grep -Eq 'model arithmetic conflict: .*lemma=167 core 86 89(\(passive\))? 25$' "$stage/attempt.trace"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/attempt.out" >"$stage/attempt.proof"
awk '
  /^tff\(f20_sk,/ { skolem = NR }
  /^tff\(sdef4,/ { definition = NR }
  END { exit !(skolem && definition && skolem < definition) }
' "$stage/attempt.proof"
check attempt VerifiedGood 'problem_formulas=21 problem_declarations=20 problem_unread=0'
grep -Fq 'step=f20 rule=file verdict=VALID' "$stage/attempt.log"
grep -Fq 'step=p167 rule=arithmetic_tautology verdict=VALID' "$stage/attempt.log"
grep -Fq 'step=p170 rule=resolution verdict=VALID' "$stage/attempt.log"
grep -Fq 'step=sct2 rule=avatar_contradiction_clause verdict=VALID' "$stage/attempt.log"
grep -Fq 'step=sat_ref rule=avatar_sat_refutation verdict=VALID' "$stage/attempt.log"

# Clause numbers vary with the search, so the steps are found by what they say.
superposed() {
  awk -F'[(,]' -v re="$1" '$0 ~ /inference\(superposition,/ && $0 ~ re { print $2; exit }' "$stage/attempt.proof"
}
head=$(superposed '= v1[(]X1,X2,X0[)]')
site=$(superposed 'u1[(]X1,X2,X0[)] = ')
guard=$(superposed 'u0[(]sk0,1[)] != [$]sum[(]1,')
reject changed_superposition_variable "$head" superposition 's/\$product(3,X0)/$product(3,X2)/'
reject repeated_head "$head" superposition 's/v1(X1,X2,X0)/v1(X1,X2,X2)/'
reject changed_repeated_site "$site" superposition 's/\$product(3,X0)/$product(3,X2)/'
reject changed_fold p157 polynomial_evaluation 's/\$product(9,/$product(8,/'
# Require the unique guarded rewrite and its evaluation before mutating
# either one.
demod=$(awk -F'[(,]' '/^tff\(p[0-9]+,.*spl6.*inference\(demodulation,/ { print $2 }' "$stage/attempt.proof")
eval_step=$(awk -F'[(,]' '/^tff\(p[0-9]+,.*spl6.*inference\(evaluation,/ { print $2 }' "$stage/attempt.proof")
[[ $demod =~ ^p[0-9]+$ && $eval_step =~ ^p[0-9]+$ ]]
grep -F "tff($eval_step," "$stage/attempt.proof" | grep -Fq "[$demod, theory(arithmetic)]"
reject changed_demod_guard "$demod" demodulation 's/spl6/spl3/'
reject changed_demod_coefficient "$demod" demodulation 's/\$product(9,/$product(8,/'
reject changed_eval_guard "$eval_step" evaluation 's/spl6/spl3/'
reject changed_input_guard f19 theory_normalization 's/\$less(0,X)/$less(1,X)/'
reject changed_input_product f19 theory_normalization 's/\$product(2,v2(X))/$product(3,v2(X))/'
reject changed_other_branch f19 theory_normalization 's/\$sum(\$product(2,v2(X)),2)/$sum($product(2,v2(X)),1)/'
reject changed_ground_guard "$guard" superposition 's/\$less(0,sk0)/$less(1,sk0)/'
reject changed_demod_sign p47 demodulation 's/\$less(0,X0)/~ ($less(0,X0))/'
reject lost_guard p104 superposition 's/ | ~ (spl5)//'
reject changed_superposition_guard "$site" superposition 's/~ (\$less(0,\$sum(X1,-1)))/$less(0,$sum(X1,-1))/'
reject false_nonlinear_lemma p167 arithmetic_tautology 's/\$sum(1,\$sum(\$product(19,/$sum(2,$sum($product(19,/'
reject missing_bound_citation p170 resolution 's/, c25\]/]/'
reject missing_branch_guard sct2 avatar_contradiction_clause 's/~ (spl4) | //;s/ | ~ (spl4)//'
reject missing_sat_citation sat_ref avatar_sat_refutation 's/, sct2\]/]/'
reject missing_sat_split_left sat_ref avatar_sat_refutation 's/, ssp1//'
reject missing_sat_split_right sat_ref avatar_sat_refutation 's/, ssp4//'

sed '/^tff(formula_11,axiom,/,/)\./s/h0 = 1/h0 = 2/' "$problem" >"$stage/changed.input"
if cmp -s "$stage/changed.input" "$stage/input"; then
  printf 'changed_original: mutation did not change the input\n' >&2
  exit 1
fi
mv "$stage/changed.input" "$stage/input"
cp "$stage/attempt.proof" "$stage/changed_original.proof"
check changed_original Unknown 'step=f10 rule=file verdict=UNKNOWN'

echo 'SWC432_1 fixed integer arithmetic and AVATAR closure passed'
