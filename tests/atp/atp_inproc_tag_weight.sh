#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1800 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
run() {
  THVM_TPTP_LANE="$cfg,kws=$2" timeout 18 "$solver" --proof --wall=12 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep '^\[TG\] functions:' "$stage/$1.trace" > "$stage/$1.weights"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
cfg=cfg:sorts=1,select=0,sup=1,avatar=0,bs_off=1,fsr=0,bsr=0,bd_mode=0,fd_mode=0,der=0,tha=1,updr_off=1,discount=0,goal_tier=-1,awr=1:1,unfold_defs=0,tfa_simple=1
cat > "$stage/input" <<'INPUT'
tff(s_type,type,'S$':$tType).
tff(a_type,type,a:'S$').
tff(f_type,type,f:'S$'>'S$').
tff(g_type,type,g:'S$'>'S$').
tff(h_type,type,tag_user:'S$'>'S$').
tff(z_type,type,z:$int).
tff(r,axiom, ! [X:'S$'] : f(X) = X).
tff(i,axiom,z = 0).
tff(goal,conjecture,tag_user(g(f(a))) = tag_user(g(a))).
INPUT
run normal 6
run unit 9
grep -Fq 'tag_sort1/1:5' "$stage/normal.weights"
grep -Fq 'tag_user/1:4' "$stage/normal.weights"
sed 's,tag_sort1/1:5,tag_sort1/1:1,' "$stage/normal.weights" | cmp - "$stage/unit.weights"
grep -Fq 'active: 3. tag_user(g(tag_sort1(a))) != tag_user(g(a)) [paramod 0,2]' "$stage/unit.trace"
grep -Fq 'active: 3. z = int_0 [input]' "$stage/normal.trace"

# The tag_ prefix is reserved by the checker. Give the user function
# an ordinary name to check both refutations against the input.
sed 's/tag_user/user_tag/g' "$stage/input" > "$stage/ordinary"
cp "$stage/ordinary" "$stage/input"
run freq_proof 6
run unit_proof 9
for name in freq_proof unit_proof; do
  grep -Fq 'cnf(c5, plain, tag_sort1(a) = a,' "$stage/$name.proof"
  check "$name" VerifiedGood
  grep -Fq 'erased TFF verified: 15 records' "$stage/$name.check"
done
reject() {
  sed "$2" "$stage/unit_proof.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/unit_proof.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject tag '/^fof(f5,/s/tag_sort1(a) = a/tag_sort1(a) = f(a)/'
reject projection '/^cnf(p8,/s/tag_sort1(a)/g(a)/'
reject missing '/^cnf(p11,/s/c5, //'
reject positive '/^cnf(p12,/s/\[p11\]/[c5]/'
reject early '/^cnf(p12,/s/\[p11\]/[p8]/'
reject extra '/^cnf(p12,/s/\[p11\]/[p11, c5]/'
reject status '/^cnf(p12,/s/status(thm)/status(cth)/'
reject unknown '/^cnf(p12,/s/equality_resolution/unsupported/'
sed 's/f(X) = X/f(X) = a/' "$stage/ordinary" > "$stage/input"
check unit_proof Unknown

# The same search on the large fixture exercises replay of both
# applications of the definition in the frequency proof.
cfg=cfg:sorts=1,select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,age_depth=1,fd_mode=0,bd_mode=1,fgj=0,nwc10=0,input_eq_resolution=1,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,flr=1,vpp.tgt=2,awr=1:1,fsine=1/0/8/0,slsq=on,slsqc=1,vq=1,vavatar=1,acc=0
fixture=$root/tests/atp/data/tfa/native_replay/itp347
cp "$fixture/input" "$stage/input"
run freq 6
run tagged 9
grep -Eq 'tag_sort[0-9]+/1:([2-9]|[1-9][0-9]+)( |$)' "$stage/freq.weights"
sed -E 's,(tag_sort[0-9]+/1:)[0-9]+,\11,g' "$stage/freq.weights" | cmp - "$stage/tagged.weights"
cmp "$stage/freq.proof" "$stage/tagged.proof"
erased tagged.proof native_replay/itp347/frequency
check tagged VerifiedGood
grep -Fq 'erased TFF verified: 196 records' "$stage/tagged.check"
