#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=30
export THVM_TPTP_LANE=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,fsr=0,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,ev=1

check() {
  local name=$1 status=$2 detail=$3
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"
  grep -Fq "$detail" "$stage/$name.log"
}

cat >"$stage/input" <<'INPUT'
tff(f_type,type,f:$int>$int).
tff(c_type,type,c:$int).
tff(p_type,type,p:$int>$o).
tff(bound,axiom,![X:$int] : (p(X) => $less(f(X),f(c)))).
tff(goal,conjecture,~ p(c)).
INPUT
timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/live.out"
grep -q '^% SZS status Theorem ' "$stage/live.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/live.out" >"$stage/live.p"
check live VerifiedGood 'step=tv6 rule=theory_normalization verdict=VALID'
grep -q 'step=tv7 rule=resolution verdict=VALID' "$stage/live.log"
sed '/^tff(tv6,/s/~ p(c)/p(c)/' "$stage/live.p" >"$stage/polarity.p"
check polarity Unknown 'step=tv6 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(tv6,/s/\[tv5\]/[tv4]/' "$stage/live.p" >"$stage/citation.p"
check citation Unknown 'step=tv6 rule=theory_normalization verdict=UNKNOWN'

# Bind each changed comparison to the corresponding original. A false
# comparison is the only disjunct that normalization may delete here.
compare() {
  local name=$1 literal=$2 status=$3 verdict=$4
  cat >"$stage/input" <<INPUT
tff(f_type,type,f:\$int>\$int).
tff(g_type,type,g:\$int>\$int).
tff(c_type,type,c:\$int).
tff(d_type,type,d:\$int).
tff(p_type,type,p:\$int>\$o).
tff(a,axiom,![X:\$int] : (~p(X) | $literal)).
tff(b,axiom,p(c)).
INPUT
  cat >"$stage/$name.p" <<PROOF
tff(a,axiom,![X:\$int] : (~p(X) | $literal),file('input',a)).
tff(b,axiom,p(c),file('input',b)).
tff(i,plain,(~p(c) | $literal),inference(instantiation,[status(thm),bind(X,c)],[a])).
tff(n,plain,~p(c),inference(theory_normalization,[status(thm)],[i])).
tff(end,plain,\$false,inference(resolution,[status(thm)],[n,b])).
PROOF
  check "$name" "$status" "step=n rule=theory_normalization verdict=$verdict"
}
compare same '$less(f(c),f(c))' VerifiedGood VALID
compare other_argument '$less(f(c),f(d))' Unknown UNKNOWN
compare other_head '$less(f(c),g(c))' Unknown UNKNOWN
compare negated '~ $less(f(c),f(c))' Unknown UNKNOWN

unit() {
  local name=$1 literal=$2 status=$3 verdict=$4
  cat >"$stage/input" <<INPUT
tff(f_type,type,f:\$int>\$int).
tff(c_type,type,c:\$int).
tff(d_type,type,d:\$int).
tff(a,axiom,$literal).
INPUT
  cat >"$stage/$name.p" <<PROOF
tff(a,axiom,$literal,file('input',a)).
tff(end,plain,\$false,inference(evaluation,[status(thm)],[a,theory(arithmetic)])).
PROOF
  check "$name" "$status" "step=end rule=evaluation verdict=$verdict"
}
unit closed '$less(f(c),f(c))' VerifiedGood VALID
unit open '$less(f(c),f(d))' Unknown UNKNOWN
unit opposite '~ $less(f(c),f(c))' Unknown UNKNOWN
echo 'strict irreflexive integer comparison replay passed'
