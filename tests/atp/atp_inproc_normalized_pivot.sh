#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_LANE=cfg:select=0,sup=1,avatar=0,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1
fixture=$root/tests/atp/data/tfa/gve.p
cp "$fixture" "$stage/input"
timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/live.out"
grep -q '^% SZS status Theorem ' "$stage/live.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/live.out" > "$stage/live.p"
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fxq "% SZS status $2 for $1.p" "$stage/$1.log"
  grep -Fq "typed step=$3" "$stage/$1.log"
}
check live VerifiedGood 'tv6 rule=theory_normalization verdict=VALID'
sed '/^tff(tv7,/s/ = c/ != c/' "$stage/live.p" > "$stage/flip.p"
check flip Unknown 'tv7 rule=clausify verdict=UNKNOWN'
sed '/^tff(tv7,/s/power(2/power(1/' "$stage/live.p" > "$stage/argument.p"
check argument Unknown 'tv7 rule=clausify verdict=UNKNOWN'
sed '/^tff(tv7,/s/less(f(c), 1)/less(f(c), 2)/' "$stage/live.p" > "$stage/guard.p"
check guard Unknown 'tv7 rule=clausify verdict=UNKNOWN'
sed '/^tff(tv6,/s/less(f(c), 1)/less(f(c), 2)/' "$stage/live.p" > "$stage/bound.p"
check bound Unknown 'tv6 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(tv6,/s/power(2/power(1/' "$stage/live.p" > "$stage/power.p"
check power Unknown 'tv6 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(tv6,/s/\[tv5\]/[tv4]/' "$stage/live.p" > "$stage/parent.p"
check parent Unknown 'tv6 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(tv5,/s/bind(X, \$sum(f(c), -1))/bind(X, $sum(f(c), -2))/' "$stage/live.p" > "$stage/bind.p"
check bind Unknown 'tv5 rule=instantiation verdict=UNKNOWN'
# Change the pivot in both the schema and the cited instance. The
# instantiation stays valid, but dropping the pivot no longer follows.
for name in sign offset head; do
  case "$name" in
    sign) edit='s/f(c) !=/f(c) =/' ;;
    offset) edit='s/, *1))/, 2))/' ;;
    head) edit='s/f(c) !=/f(f(c)) !=/' ;;
  esac
  sed -e "/f(c) !=/!b" -e "$edit" "$fixture" > "$stage/input"
  sed -e "/f(c) !=/!b" -e "$edit" "$stage/live.p" > "$stage/$name.p"
  check "$name" Unknown 'tv6 rule=theory_normalization verdict=UNKNOWN'
done
sed 's/\$sum(X,1)/$sum(X,2)/' "$fixture" > "$stage/input"
cp "$stage/live.p" "$stage/axiom.p"
check axiom Unknown 'tv3 rule=file verdict=UNKNOWN'
cp "$fixture" "$stage/input"
echo 'Ground disequality deletion and strict replay passed'
