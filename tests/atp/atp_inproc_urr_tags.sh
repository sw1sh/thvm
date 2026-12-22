#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
cfg=cfg:sorts=1,select=9,sup=1,avatar=0,bs_off=1,fsr=0,bsr=0,bd_mode=0,fd_mode=0,der=0,tha=1,updr_off=1,discount=0,goal_tier=0,awr=0:1,unfold_defs=0,tfa_simple=1,urr=3,no_br=1,kws=9,vq=1
cat > "$stage/input" <<'INPUT'
tff(s_type,type,'S$':$tType).
tff(a_type,type,a:'S$').
tff(b_type,type,b:'S$').
tff(f_type,type,f:'S$'>'S$').
tff(g_type,type,g:'S$'>'S$').
tff(p_type,type,p:('S$' * 'S$') > $o).
tff(z_type,type,z:$int).
tff(r,axiom, ! [X:'S$',Y:'S$'] : (X = Y | p(g(X),g(Y)))).
tff(i,axiom,z = 0).
% Give URR more negative predicate partners than disequalities.
tff(n1,axiom, ~p(a,a)).
tff(n2,axiom, ~p(b,b)).
tff(n3,axiom, ~p(b,a)).
tff(n,axiom, ~p(g(a),g(f(b)))).
tff(goal,conjecture,a = f(b)).
INPUT
run normal ''
check normal VerifiedGood
grep -Fq 'erased TFF verified: 25 records' "$stage/normal.check"
sed 's/\[p13, c11\]/[p13, c9]/' "$stage/normal.proof" > "$stage/wrong_universal.proof"
! cmp -s "$stage/normal.proof" "$stage/wrong_universal.proof" || exit 1
check wrong_universal Unknown
run disabled ,urr_tags=0
cmp "$stage/normal.proof" "$stage/disabled.proof"
run lifted ,urr_tags=1
grep -Eq 'steps 14 r=1' "$stage/normal.trace"
grep -Eq 'steps 12 r=1' "$stage/lifted.trace"
check lifted VerifiedGood
grep -Fq 'erased TFF verified: 24 records' "$stage/lifted.check"
grep -Fq 'tag_sort1(a) != f(b), inference(superposition, [status(thm)], [c9, c6])' "$stage/lifted.proof"
grep -Fq 'tag_sort1(a) != tag_sort1(f(b)), inference(superposition, [status(thm)], [c11, p16])' "$stage/lifted.proof"
grep -Fq 'p(g(a),g(f(b))), inference(resolution, [status(thm)], [c0, p17])' "$stage/lifted.proof"
reject() {
  sed "$2" "$stage/lifted.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/lifted.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject missing 's/\[c9, c6\]/[c6]/'
reject wrong 's/\[c11, p16\]/[c9, p16]/'
reject tag '/^fof(f11,/s/= f(X1)/= a/'
reject pivot '/^cnf(p17,/s/tag_sort1(f(b))/tag_sort1(f(a))/'
reject bypass 's/\[c0, p17\]/[c0, c6]/'
reject end 's/\[p18, c5\]/[p18, c6]/'
sed 's/conjecture,a = f(b)/conjecture,a = f(a)/' "$stage/input" > "$stage/other"
mv "$stage/other" "$stage/input"
check lifted Unknown
for bad in -1 4; do
  THVM_TPTP_LANE="$cfg,urr_tags=$bad" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/error" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error"
done

# Each split component supplies a distinct ground disequality.
cfg=cfg:sorts=1,select=9,sup=1,avatar=1,vavatar=1,acc=0,sac=0,sos=2,bs_off=1,fsr=0,bsr=0,bd_mode=2,fd_mode=2,der=0,tha=1,updr_off=1,discount=0,goal_tier=0,awr=1:0,unfold_defs=0,tfa_simple=1,urr=3,no_br=1,kws=9
cat > "$stage/input" <<'INPUT'
tff(s_type,type,'S$':$tType).
tff(a_type,type,a:'S$').
tff(b_type,type,b:'S$').
tff(f_type,type,f:'S$'>'S$').
tff(p_type,type,p:('S$' * 'S$') > $o).
tff(q_type,type,q:'S$' > $o).
tff(z_type,type,z:$int).
tff(r,axiom, ! [X:'S$',Y:'S$'] : (X = Y | p(X,Y))).
tff(d,axiom, ! [X:'S$'] : (q(X) => X != f(X))).
tff(i,axiom,z = 0).
tff(goal,conjecture,((q(a)|q(b)) => (p(a,f(a)) | p(b,f(b))))).
INPUT
run guarded ,urr_tags=2
check guarded VerifiedGood
grep -Fq 'a != f(a) [resolve 1,7] {step:0}' "$stage/guarded.trace"
grep -Eq 'p\(a,f\(a\)\) \[resolve 0,[0-9]+\] \{step:0\}' "$stage/guarded.trace"
grep -Fq 'erased TFF verified: 43 records' "$stage/guarded.check"

# Both the Skolem fixed point and the disequality now depend on the
# branch. Each of the two branches must cite its own witness.
cat > "$stage/input" <<'INPUT'
tff(s_type,type,'S$':$tType).
tff(a_type,type,a:'S$').
tff(b_type,type,b:'S$').
tff(f_type,type,f:'S$'>'S$').
tff(p_type,type,p:('S$' * 'S$') > $o).
tff(q_type,type,q:'S$' > $o).
tff(z_type,type,z:$int).
tff(r,axiom, ! [X:'S$',Y:'S$'] : (X = Y | p(X,Y))).
tff(d,axiom, ! [X:'S$'] : (q(X) => ? [Y:'S$'] : X != Y)).
tff(i,axiom,z = 0).
tff(goal,conjecture,((q(a)|q(b)) => (? [Z:'S$'] : (p(a,Z) | p(b,Z))))).
INPUT
run queued ,urr_tags=1
check queued VerifiedGood
grep -Fq 'erased TFF verified: 40 records' "$stage/queued.check"
grep -Fq 'tag_sort1(a) = sk0(a) | ~spl0), inference(superposition, [status(thm)], [p18, p16])' "$stage/queued.proof"
sed 's/\[p18, p16\]/[p18]/' "$stage/queued.proof" > "$stage/lost.proof"
check lost Unknown
run witness ,urr_tags=2
check witness VerifiedGood
grep -Fq 'erased TFF verified: 42 records' "$stage/witness.check"
grep -Fq 'final conflict checked: 3 clauses over 2 names' "$stage/witness.check"
grep -Fq 'tag_sort1(sk0(a)) = sk0(a) [resolve 1,8] {step:0}' "$stage/witness.trace"
grep -Fq 'p(a,sk0(a)) [resolve 0,19] {step:0}' "$stage/witness.trace"
grep -Fq 'tag_sort1(a) != tag_sort1(sk0(a)) | ~spl0), inference(superposition, [status(thm)], [p16, p18])' "$stage/witness.proof"
grep -Fq 'tag_sort1(b) != tag_sort1(sk0(b)) | ~spl2), inference(superposition, [status(thm)], [p30, p35])' "$stage/witness.proof"
reject_branch() {
  sed "$2" "$stage/witness.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/witness.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject_branch no_fixed 's/\[p16, p18\]/[p18]/'
reject_branch cross 's/\[p30, p35\]/[p16, p35]/'
reject_branch no_guard '/^cnf(p19,/s/ | ~spl0//'
reject_branch swap_guard '/^cnf(p36,/s/~spl2/~spl0/'
reject_branch changed_term '/^cnf(p16,/s/sk0(a)/sk0(b)/g'
reject_branch skolem '/^fof(f1_sk,/s/X != sk0(X)/X != sk0(a)/'
reject_branch closure 's/\[ssp0, sct0, sct1\]/[ssp0, sct1]/'
sed 's/X != Y/X = Y/' "$stage/input" > "$stage/other"
mv "$stage/other" "$stage/input"
check witness Unknown

# A fresh positive predicate supplies the image of the Skolem witness.
cat > "$stage/input" <<'INPUT'
tff(s_type,type,'S$':$tType).
tff(a_type,type,a:'S$').
tff(b_type,type,b:'S$').
tff(c_type,type,c:'S$').
tff(f_type,type,f:'S$'>'S$').
tff(p_type,type,p:'S$' > $o).
tff(q_type,type,q:'S$' > $o).
tff(z_type,type,z:$int).
tff(r,axiom, ! [X:'S$',Y:'S$'] : (X = Y | f(X) != f(Y))).
tff(j,axiom, ! [X:'S$'] : (p(X) => f(X) = c)).
tff(k,axiom, ! [X:'S$'] : (q(X) => f(X) = c)).
tff(d,axiom, ! [X:'S$'] : (q(X) => ? [Y:'S$'] : (p(Y) & X != Y))).
tff(i,axiom,z = 0).
tff(goal,conjecture,~(q(a)|q(b))).
INPUT
cfg="$cfg,bd_mode=0,fd_mode=0,otter_fd=2"
run delayed ,urr_tags=2
check delayed VerifiedGood
grep -Fq 'f(sk0(a)) = c [resolve 1,21] {step:3}' "$stage/delayed.trace"
run image ,urr_tags=3
check image VerifiedGood
grep -Fq 'f(sk0(a)) = c [resolve 1,21] {step:0}' "$stage/image.trace"
grep -Eq 'steps 20 r=1' "$stage/delayed.trace"
grep -Eq 'steps 1 r=1' "$stage/image.trace"
grep -Fq 'erased TFF verified: 59 records' "$stage/image.check"
grep -Fq 'f(sk0(a)) = c | ~spl0), inference(resolution, [status(thm)], [c1, p21])' "$stage/image.proof"
grep -Fq 'f(sk0(b)) = c | ~spl2), inference(resolution, [status(thm)], [c1, p30])' "$stage/image.proof"
grep -Fq 'c != c | ~spl0), inference(demodulation, [status(thm)], [p26_f1, p23])' "$stage/image.proof"
reject_image() {
  sed "$2" "$stage/image.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/image.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject_image no_pred 's/\[c1, p21\]/[c1]/'
reject_image wrong_pred 's/\[c1, p30\]/[c1, p21]/'
reject_image unguarded '/^cnf(p23,/s/ | ~spl0//'
reject_image wrong_image 's/\[p26_f1, p23\]/[p26_f1, p32]/'
sed 's/p(X) => f(X) = c/p(X) => f(X) = b/' "$stage/input" > "$stage/other"
mv "$stage/other" "$stage/input"
check image Unknown
