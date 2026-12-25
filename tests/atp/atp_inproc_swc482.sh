#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
problem=${3:-${TPTP:?supply SWC482_1.p as argument 3 or set TPTP}/Problems/SWC/SWC482_1.p}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$problem" "$stage/input"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=100 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=14,avatar=1,sp=1,sup=1,discount=1,lpo=1,fsr=1,der=1,age_depth=1,bd_mode=0,nwc10=50,unfold_defs=1,drc=1,bs_off=1,gtg=4,gtgl=2,awr=1:16,thi=2,smt=1,ev=1,tha=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.log" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.log"
  grep -Fq "$3" "$stage/$1.log"
}

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed "/^tff($step,/$edit" "$stage/attempt1.proof" >"$stage/$name.proof"
  if cmp -s "$stage/attempt1.proof" "$stage/$name.proof"; then
    echo "ineffective mutation $name" >&2
    exit 1
  fi
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}

for order in 0 1; do
  name=attempt$order
  THVM_TPTP_LANE="$cfg,vorder=$order" timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/$name.out"
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/$name.out" >"$stage/$name.proof"
  check "$name" VerifiedGood 'problem_formulas=13 problem_declarations=12 problem_unread=0'
  grep -Fq 'rule=theory_instantiation verdict=VALID' "$stage/$name.log"
  grep -Fq 'rule=polynomial_evaluation verdict=VALID' "$stage/$name.log"
  grep -Fq 'v0 = 16, inference(evaluation' "$stage/$name.proof"
  grep -Fq '$false, inference(evaluation' "$stage/$name.proof"
done
bash "$root/tests/atp/native_tff_guard_superpose.sh" "$checker" "$stage"

reject changed_argument f11 theory_normalization 's/v1(X)/v1(2)/'
reject changed_application f11 theory_normalization 's/v1(X)/h1(X)/'
reject collapsed_atom f11 theory_normalization 's/v1(X)/X/'
sed '/^tff(f11,/s/v1(X)/$sum(v1(X),$product(0,$quotient_e(X,1)))/' "$stage/attempt1.proof" >"$stage/unsupported_op.proof"
check unsupported_op Unknown 'step=f11 verdict=UNKNOWN reason=clause or type'
reject changed_atom f5 theory_normalization 's/,v0)/,g0)/'
reject cubic_sign f11 theory_normalization 's/\$uminus(\$product(X,\$product(X,X)))/$product(X,$product(X,X))/'
# Clause numbers vary with the search.
instance=$(awk -F'[(,]' '/inference\(theory_instantiation,/ && /u0\(2,/ { print $2; exit }' "$stage/attempt1.proof")
reject wrong_witness "$instance" theory_instantiation 's/u0(2,/u0(3,/'
reject wrong_orientation p52 demodulation 's/product(X0,X0)/product(X0,1)/'
reject unchanged p37 demodulation 's/u0(2,h0)/u0(g0,h0)/'
reject flip_only p37 demodulation 's/v0 = u0(2,h0)/u0(g0,h0) = v0/'
reject wrong_sign p32 demodulation 's/ != / = /'
reject wrong_replacement p65 demodulation 's/,16)/,15)/'
reject wrong_rule p65 demodulation 's/\[p59, p64\]/[c1, p64]/'
reject stale_parent p66 evaluation 's/p65,/p64,/'
reject missing_theory p66 evaluation 's/, theory(arithmetic)//'
sed 's/\$difference(v0,1)/$difference(v0,2)/' "$problem" >"$stage/input"
cp "$stage/attempt1.proof" "$stage/altered.proof"
check altered Unknown 'step=f5 rule=theory_normalization verdict=UNKNOWN'
echo 'SWC482_1 forward demodulation and polynomial closure passed'
