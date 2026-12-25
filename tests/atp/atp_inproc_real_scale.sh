#!/usr/bin/env bash
# A positive tolerance for a scaled difference can seed the original limit.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/ANA136_1.p
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=160
cfg=cfg:select=15,avatar=1,sac=0,lrs=0,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,cnf=2,nm=10,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=1,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=1,ep=2,nwc10=5,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,awr=1:1024,tha=1,smt=1
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 13 "$solver" --proof --wall=8 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  grep ' steps ' "$stage/$1.trace"
  grep '^% SZS status' "$stage/$1.out"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -9 "$stage/$1.check"; exit 1; }
}
cp "$fixture" "$stage/input"
run default ''
run off ,bound_res=0
cmp "$stage/default.search" "$stage/off.search"
grep -q '^% SZS status Timeout ' "$stage/default.out"
run target ,bound_res=3
grep -q '^% SZS status Theorem ' "$stage/target.out"
erased target.proof erased/real-scale-target.proof
grep -Fq 'real_47_93' "$stage/target.proof"
check target VerifiedGood
reject() {
  sed "$2" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$stage/target.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject reversed_scale '/^cnf(p17,/s/real_47_93/real_93_47/'
reject bad_reciprocal '/^cnf(p57,/s/real_47_93/real_93_47/'
reject bad_scale '/^cnf(p64,/s/real_93_47/real_47_93/'
reject changed_term '/^cnf(p60,/s/f(sk2/sk0(sk2/'
reject wrong_sign '/^cnf(p67,/s/plain, real_less/plain, ~real_less/'
reject invented '/^cnf(p57,/s/real_47_93/real_47_92/'
reject missing_theory '/^cnf(p57,/s/theory(arithmetic)//'
reject false_guard '/^cnf(p48,/s/~spl10/~spl8/'
reject missing_split '/^cnf(sat_ref,/s/ssp4, //'
reject bad_parent '/^cnf(p19,/s/\[c0, p18\]/[c0, c9]/'
reject wrong_file '/^fof(f0,/s/formula_1/formula_2/'
reject unknown '/^cnf(p67,/s/arithmetic_tautology/mystery/'
sed 's/93\.0/92.0/g' "$fixture" > "$stage/input"
cp "$stage/target.proof" "$stage/changed.proof"
check changed Unknown

# Exercise reduction, a positive decimal ratio and the unscaled unit case.
for name in reduced decimal unit; do
  case $name in
    reduced) sed 's/93\.0/10.0/g;s/47\.0/6.0/g' "$fixture" > "$stage/input" ;;
    decimal) sed 's/\$uminus(\$quotient(93\.0,47\.0))/\$quotient(0.4,1.3)/g' "$fixture" > "$stage/input" ;;
    unit) sed 's/93\.0/47.0/g' "$fixture" > "$stage/input" ;;
  esac
  run "$name" ,bound_res=3
  grep -q '^% SZS status Theorem ' "$stage/$name.out"
  if [ "$name" != unit ]; then
    erased "$name.proof" "erased/real-scale-$name.proof"
  fi
  check "$name" VerifiedGood
done
grep -Fq 'real_3_5' "$stage/reduced.proof"
grep -Fq 'real_13_4' "$stage/decimal.proof"
if grep -q 'real_product' "$stage/unit.proof"; then exit 1; fi

# The zero scale collapses the product. The proof still binds the
# universally quantified radius as the sole argument of the witness.
sed 's/93\.0/0.0/g' "$fixture" > "$stage/input"
run zero ,bound_res=3
check zero VerifiedGood
grep -q 'bind(X,sk2(Delta))' "$stage/zero.proof"
reject_lift() {
  sed "$3" "$stage/$1.proof" > "$stage/$2.proof"
  if cmp -s "$stage/$1.proof" "$stage/$2.proof"; then exit 1; fi
  check "$2" Unknown
}
reject_lift zero quoted "s/bind(X,sk2(Delta))/bind(X,sk2('Delta'))/"
reject_lift zero quoted_witness "s/bind(X,sk2(Delta))/bind(X,'sk2'(Delta))/"
reject_lift zero bad_domain 's/sk2:\$real>\$real/sk2:\$int>\$real/'
reject_lift zero bad_sort 's/sk1:\$real/sk1:\$int/'
reject_lift zero bad_scope 's/bind(X,sk2(Delta))/bind(X,sk2(Epsilon))/'
reject_lift zero capture 's/bind(X,sk2(Delta))/bind(X,sk2(X))/'
reject_lift zero occurrence 's/sk2(Delta) != a/sk2(sk1) != a/'
reject_lift zero alias 's/sk2/f/g'
sed 's/93\.0/47.0/g' "$fixture" > "$stage/input"
grep -q 'inference(factoring,' "$stage/unit.proof"
# Clause numbers vary with the search.
factor=$(awk -F'[(,]' '/^tff\(p[0-9]+, .*inference\(factoring,/ && /sk2\(sk0\(sk1\)\),a/ { print $2; exit }' "$stage/unit.proof")
other=$(awk -F'[(,]' '/^tff\(p[0-9]+, .*inference\(resolution,/ { print $2; exit }' "$stage/unit.proof")
reject_lift unit factor_parent "/^tff($factor,/s/proof_resolvent_[0-9]*/$other/"
reject_lift unit dropped_guard "/^tff($factor,/s/sk2(sk0(sk1)),a/a,sk2(sk0(sk1))/"
reject_lift unit wrong_group '/^tff(f0_sk,/s/\[sk0\]/[sk2]/'
reject_lift unit wrong_radius '/^tff(f0_sk,/s/bind(Delta,sk0(Epsilon))/bind(Delta,sk0(Delta))/'
