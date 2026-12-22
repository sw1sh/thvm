#!/usr/bin/env bash
# Full DAT043_1, including the two different axioms both named ax5.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/collection
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp -R "$fixture/." "$stage/"
export TPTP=$stage THVM_FOL_PRC=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=100 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=1,sp=7,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=1,fsr=1,bsr=0,urr=3,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=50,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=2,doe=1,bs_off=1,tha=1,canc=1,awr=1:1,thsq=on,thsqc=64,thsqd=64,thsqr=8/1,tfa_simple=1,smt=1

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 14 "$solver" --proof --wall=8 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -q "^% SZS status $3 " "$stage/$1.out"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" >"$stage/$1.search"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" >"$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.log" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.log" || { tail -12 "$stage/$1.log"; exit 1; }
}
reject() {
  sed -e "$2" "$stage/full.proof" >"$stage/$1.proof"
  ! cmp -s "$stage/full.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
invalid() {
  THVM_TPTP_LANE="$cfg$1" timeout 14 "$solver" --wall=8 "$stage/input" >"$stage/error" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error"
}

run ordinary '' Timeout
run off ,tfa_descent=0 Timeout
cmp "$stage/ordinary.search" "$stage/off.search"
grep -q 'tag_collection(' "$stage/ordinary.search"
invalid ,tfa_descent=2
invalid ,tfa_descent=1,tfa_fsine=1/2/0/0
run full ,tfa_descent=1 Theorem
grep -q 'in(X0,remove' "$stage/full.search"
if grep -Eq 'tag_collection\(|add\(' "$stage/full.search"; then
  exit 1
fi
test "$(grep -c 'inference(cancellation,' "$stage/full.proof")" -eq 3
test "$(grep -c 'inference(superposition,' "$stage/full.proof")" -eq 3
test "$(grep -c 'inference(arithmetic_tautology,' "$stage/full.proof")" -eq 4
grep -Fq 'inference(avatar_sat_refutation,' "$stage/full.proof"
check full VerifiedGood
grep -q 'proof_formulas=54 proof_declarations=8 proof_unread=0 problem_formulas=13 problem_declarations=6 problem_unread=0' "$stage/full.log"

reject variable_citation "s/^tff(sct5,/tff('S',/;s/sct4, sct5/sct4, S/"
reject integer_citation "s/^tff(sct5,/tff('42',/;s/sct4, sct5/sct4, 42/"
reject split_alias "s/^tff(sdef4,/tff('D',/;s/, sdef4,/, D,/;s/\[sdef4\]/[D]/"
# A malformed escape in the source spelling cannot identify a declared name.
reject escaped_count "/^tff(f3,/s/count/'co\\\\unt'/"
reject escaped_witness "/^tff(proof_witness_0,/s/sk0:/'s\\\\k0':/"

reject binding 's/bind(V,sk1)/bind(V,sk2)/'
reject sort 's/sk0:collection/sk0:$int/'
reject coefficient '/inference(cancellation,/s/,3))/,4))/'
reject provenance '/inference(cancellation,/s/, theory(arithmetic)//'
reject order '/inference(arithmetic_tautology,/s/sk3 != sk1/sk3 = sk1/'
reject gap '/inference(arithmetic_tautology,/s/count(sk0),3/count(sk0),4/'
reject pivot '/inference(superposition,/s/count(X1),-1/count(X1),-2/'
reject rule 's/inference(resolution,/inference(unknown_rule,/'
reject split 's/inference(avatar_split_clause,/inference(avatar_contradiction_clause,/'
reject duplicateclose '/^tff(sat_ref,/s/sct5/sct4/'
reject conflict '/avatar_sat_refutation/s/, sct[0-9]*//g'
reject original "s/file('input', ax5)/file('input', ax4)/"
reject witness '/^tff(proof_witness_0,/d'

reject residual '/^tff(p291,/s/sk3 = sk1/sk2 = sk1/'
reject collapse '/^tff(p252,/s/X0 = X1/X0 = X0/'
reject variable '/^tff(p83,/s/X1:collection/X1:$int/'
reject side '/^tff(p56,/s/~ (in(X0,X1))/in(X0,X1)/'
reject rewrite '/^tff(p212,/s/count(sk0)/count(remove(sk1,sk0))/'
reject definition '/^tff(sdef8,/s/X0 = sk2/X0 = sk1/'
reject polarity '/^tff(p214,/s/~ (spl4)/spl4/'
reject nocite '/^tff(ssp6,/s/, sdef9//'
reject inherit '/^tff(ssp6,/s/~ (spl4) | //'
reject first '/avatar_sat_refutation/s/ssp3, //'
for dependency in ssp6 sct3 sct4 sct5; do
  reject "without_$dependency" "/avatar_sat_refutation/s/, $dependency//"
done
sed 's/collection/bag/g; s/count/measure/g; s/remove/delete/g' "$fixture/input" >"$stage/input"
for file in DAT002_0.ax DAT002=1.ax; do
  sed 's/collection/bag/g; s/count/measure/g; s/remove/delete/g' "$fixture/Axioms/$file" >"$stage/Axioms/$file"
done
run renamed ,tfa_descent=1 Theorem
check renamed VerifiedGood
cp -R "$fixture/." "$stage/"

sed "s/count(remove(X12,X13))/'co\\\\unt'(remove(X12,X13))/" "$fixture/Axioms/DAT002=1.ax" >"$stage/Axioms/DAT002=1.ax"
if cmp -s "$fixture/Axioms/DAT002=1.ax" "$stage/Axioms/DAT002=1.ax"; then exit 1; fi
check full Unknown
cp "$fixture/Axioms/DAT002=1.ax" "$stage/Axioms/"
sed 's/$greater(V,W)/$greater(W,V)/' "$fixture/input" >"$stage/input"
check full Unknown
cp "$fixture/input" "$stage/input"
for change in 's/$difference(count(X13),1)/$difference(count(X13),2)/' 's/$greatereq(/$greater(/'; do
  sed "$change" "$fixture/Axioms/DAT002=1.ax" >"$stage/Axioms/DAT002=1.ax"
  check full Unknown
done
cp "$fixture/Axioms/DAT002=1.ax" "$stage/Axioms/"
sed 's/X3 != X5/X3 = X5/' "$fixture/Axioms/DAT002_0.ax" >"$stage/Axioms/DAT002_0.ax"
check full Unknown
cp "$fixture/Axioms/DAT002_0.ax" "$stage/Axioms/"
printf '\000' >>"$stage/Axioms/DAT002_0.ax"
check full Unknown
cp "$fixture/Axioms/DAT002_0.ax" "$stage/Axioms/"
sed -n '/^tff(ax5,/,/)\./p' "$fixture/Axioms/DAT002_0.ax" >>"$stage/Axioms/DAT002_0.ax"
check full Unknown
cp "$fixture/Axioms/DAT002_0.ax" "$stage/Axioms/"
printf 'tff(bad,axiom, ! [X:$int] : in(X,X)).\n' >>"$stage/Axioms/DAT002_0.ax"
check full Unknown
cp "$fixture/Axioms/DAT002_0.ax" "$stage/Axioms/"
sed "s/0.ax')./0.ax',[ax3])./" "$fixture/input" >"$stage/input"
check full Unknown
echo 'PASS DAT043_1 mixed integer descent and strict replay'
