#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1
cfg=cfg:sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,lrs=0,age_depth=0,fd_mode=2,discount=1,sp=1,bs_off=1,nwc10=10
for rev in 0 1; do
  n='~'
  pos=''
  if [[ $rev == 1 ]]; then
    n=''
    pos='~'
  fi
  cat > "$tmp/input" <<P
fof(rule,axiom,(${n}p(f(f(a))) | ${n}q(a))).
fof(fact,axiom,${pos}p(f(f(a)))).
fof(goal,conjecture,${n}q(a)).
P
  for sel in 25 26; do
    x="$tmp/$rev-$sel"
    THVM_TPTP_LANE="$cfg,select=$sel,rev_pol=$rev" timeout 9 "$solver" --proof --wall=5 "$tmp/input" > "$x.out" 2> "$x.trace"
    grep -q '^% SZS status Theorem ' "$x.out"
    first="${n}q(a)"
    rest="${n}p(f(f(a)))"
    if [[ $sel == 26 ]]; then
      first="${n}p(f(f(a)))"
      rest="${n}q(a)"
    fi
    grep -Fq "active: 1. $first | $rest [input]" "$x.trace"
    grep -Fq "[TN] new: $rest [resolve " "$x.trace"
    sed -n '/^% SZS output start/,/^% SZS output end/p' "$x.out" > "$x.proof"
    grep -Fq "plain, $rest, inference(resolution," "$x.proof"
    timeout 12 "$checker" --check --szs "$x.proof" > "$x.check" 2>&1
    grep -q '^% SZS status VerifiedGood ' "$x.check"
    grep -q 'skipped=0 nprob=3' "$x.check"
    sed '/^fof(fact,/s/f(f(a))/f(f(b))/' "$tmp/input" > "$tmp/altered"
    sed "s/file('input', fact)/file('altered', fact)/" "$x.proof" > "$x.bad"
    timeout 12 "$checker" --check --szs "$x.bad" > "$x.bad.check" 2>&1
    grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$x.bad.check"
  done
done
cat > "$tmp/input" <<'P'
cnf(rule,axiom,(r(f(a),f(a)) | ~q(a) | p(X))).
cnf(r_block,axiom,~r(f(a),f(a))).
cnf(p_block,axiom,~p(a)).
cnf(trigger,negated_conjecture,q(a)).
P
cfg=cfg:sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,lrs=0,age_depth=0,fd_mode=2,bd_mode=2,discount=0,sp=1,bs_off=1,nwc10=10,vq=1,sos=2
for sel in 9 28; do
  x="$tmp/prefix-$sel"
  THVM_TPTP_LANE="$cfg,select=$sel" timeout 9 "$solver" --proof --wall=5 "$tmp/input" \
    > "$x.out" 2> "$x.trace"
  if [[ $sel == 9 ]]; then
    grep -Fq 'active: 1. r(f(a),f(a)) | p(X0) | ~q(a) [input] {id:0,step:0,nSel:2,' "$x.trace"
    continue
  fi
  grep -Fq 'active: 1. ~q(a) | r(f(a),f(a)) | p(X0) [input] {id:0,step:0,nSel:1,' "$x.trace"
  grep -Fq '[TN] new: r(f(a),f(a)) | p(X0) [resolve 3,0]' "$x.trace"
  grep -q '^% SZS status Unsatisfiable ' "$x.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$x.out" > "$x.proof"
  grep -Fq 'plain, r(f(a),f(a)) | p(X0), inference(resolution, [status(thm)], [c3, c0])' "$x.proof"
  timeout 12 "$checker" --check --szs "$x.proof" > "$x.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$x.check"
  grep -q 'loaded steps=18 skipped=0 nprob=4' "$x.check"
  sed '/^cnf(trigger,/s/q(a)/q(b)/' "$tmp/input" > "$tmp/altered"
  sed "s/file('input', trigger)/file('altered', trigger)/" "$x.proof" > "$x.bad"
  timeout 12 "$checker" --check --szs "$x.bad" > "$x.bad.check" 2>&1
  grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$x.bad.check"
done
echo 'inproc complete selection 3, 4 and 10: ok'
