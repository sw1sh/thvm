#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1,uwa_sup=1,uwa_unit=1,smt_pred=1,bound_res=1

cat >"$stage/input" <<'P'
tff(div,type,div1:($int*$int)>$int).
tff(power,type,power1:($int*$int)>$int).
tff(power_0,axiom, ! [X:$int] : power1(X,0) = 1).
tff(power_s,axiom, ! [X:$int,N:$int] : ($lesseq(0,N) => power1(X,$sum(N,1)) = $product(X,power1(X,N)))).
tff(div_mod_2,axiom, ! [X:$int] : ($lesseq(0,X) => ($lesseq($product(2,div1(X,2)),X) & $lesseq($difference(X,1),$product(2,div1(X,2)))))).
tff(is_power_of_2,type,is_power_of_21:$int>$o).
tff(is_power_of_2_def,axiom, ! [X:$int] : (is_power_of_21(X) <=> ? [K:$int] : ($lesseq(0,K) & X = power1(2,K)))).
tff(is_power_of_2_1,conjecture, ! [X:$int] : (is_power_of_21(X) => ($less(1,X) => $product(2,div1(X,2)) = X))).
P

THVM_TPTP_LANE="$cfg" timeout 9 "$solver" --proof --wall=5 "$stage/input" >"$stage/solve" 2>"$stage/trace"
grep -q '^% SZS status Theorem ' "$stage/solve"
sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/solve" >"$stage/original.proof"

check() {
  local name=$1 status=$2 detail=$3
  timeout 14 "$checker" --check --szs "$stage/$name.proof" >"$stage/$name.check" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.check" ||
     ! grep -Fq "$detail" "$stage/$name.check"; then
    cat "$stage/$name.check" >&2
    return 1
  fi
}

reject() {
  sed "$2" "$stage/original.proof" >"$stage/$1.proof"
  if cmp -s "$stage/original.proof" "$stage/$1.proof"; then
    return 1
  fi
  check "$1" Unknown "$3"
}

check original VerifiedGood 'rule=avatar_sat_refutation verdict=VALID'
grep -Fq 'step=f3_nnf rule=nnf_transformation verdict=VALID' "$stage/original.check"
grep -Fq 'step=f3_sk rule=skolemisation verdict=VALID' "$stage/original.check"
grep -Fq 'step=f2 rule=theory_normalization verdict=VALID' "$stage/original.check"

reject captured_dependency '/^tff(f3_sk,/s/sk0(X)/sk0(X2)/g' \
  'step=f3_sk rule=skolemisation verdict=UNKNOWN'
reject misplaced_universal '/^tff(f3_sk,/s/is_power_of_21(X) | (\$less(X2,0) | X != power1(2,X2))/(\$less(X2,0) | X != power1(2,X2)) | is_power_of_21(X)/' \
  'step=f3_sk rule=skolemisation verdict=UNKNOWN'
reject displaced_quotient '/^tff(f2,/s/\(~ (\$less(X,\$product(2,div1(X,2))))\) & \(~ (\$less(\$sum(\$product(2,div1(X,2)),1),X))\)/\2 \& \1/' \
  'step=f2 rule=theory_normalization verdict=UNKNOWN'
reject wrong_unit_offset '/^tff(f2,/s/)),1),X/)),2),X/' \
  'step=f2 rule=theory_normalization verdict=UNKNOWN'

echo 'native typed power operand order: ok'
