#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_LANE=cfg:select=1,avatar=0,sup=1,sos=3,smt=1,tha=1,norm_ineq=1,discount=1,fsr=0,bs_off=1,unfold_defs=0,awr=1:1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.log"
  grep -Fq "$3" "$stage/$1.log"
}

# One guarded implication goes through the typed arithmetic prepass.
# A longer chain needs saturation and emits explicit evaluation records.
chain() {
  local n=$1 name=$2
  {
    for ((i=0;i<=n;i++)); do echo "tff(p${i}_type,type,p$i:\$int>\$o)."; done
    for ((i=0;i<n;i++)); do
      echo "tff(r$i,axiom,! [X:\$int] : (~p$i(X) | p$((i+1))(X) | \$less(X,0)))."
    done
    echo "tff(base,axiom,p0(1))."
    echo "tff(goal,conjecture,p$n(1))."
  } > "$stage/input"
  timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$name.out"
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$name.out" > "$stage/$name.p"
}

chain 1 short
check short VerifiedGood 'rule=theory_normalization verdict=VALID'
sed '/inference(theory_normalization,/s/p0(1)/p0(2)/' "$stage/short.p" > "$stage/changed.p"
check changed Unknown 'rule=theory_normalization verdict=UNKNOWN'
chain 5 long
check long VerifiedGood 'rule=evaluation verdict=VALID'
test "$(grep -c 'rule=evaluation verdict=VALID' "$stage/long.log")" = 5
sed '/inference(evaluation,/s/~ (p4(1))/p4(1)/' "$stage/long.p" > "$stage/polarity.p"
check polarity Unknown 'rule=evaluation verdict=UNKNOWN'
sed '/inference(evaluation,/s/theory(arithmetic)/theory(equality)/' "$stage/long.p" > "$stage/citation.p"
check citation Unknown 'rule=evaluation verdict=UNKNOWN'
sed 's/\$less(X,0)/$less(X,2)/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check long Unknown 'rule=file verdict=UNKNOWN'

# Bind each guard directly to the original so a true comparison reaches evaluation.
guard() {
  local name=$1 guard=$2 status=$3 verdict=$4
  cat > "$stage/input" <<INPUT
tff(p_type,type,p:\$int>\$o).
tff(k_type,type,k:\$int).
tff(a,axiom,($guard | ~p(1))).
tff(b,axiom,p(1)).
INPUT
  cat > "$stage/$name.p" <<PROOF
tff(a,axiom,($guard | ~p(1)),file('input',a)).
tff(b,axiom,p(1),file('input',b)).
tff(n,plain,~p(1),inference(evaluation,[status(thm)],[a,theory(arithmetic)])).
tff(end,plain,\$false,inference(resolution,[status(thm)],[n,b])).
PROOF
  check "$name" "$status" "step=n rule=evaluation verdict=$verdict"
}
guard negative '~ $less(1,2)' VerifiedGood VALID
guard multiple '$less(2,1) | ~ $less(1,2)' VerifiedGood VALID
guard positive_true '$less(1,2)' Unknown UNKNOWN
guard negative_true '~ $less(2,1)' Unknown UNKNOWN
guard symbolic '$less(1,k)' Unknown UNKNOWN
guard partial '$less(2,1) | $less(1,2)' Unknown UNKNOWN
guard predicate 'p(1)' Unknown UNKNOWN
echo 'Ground comparison deletion and strict replay passed'
