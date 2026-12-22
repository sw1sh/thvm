#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cat > "$stage/input" <<'TFF'
tff(word_t,type,word:$tType).
tff(x_t,type,x:word).
tff(y_t,type,y:word).
tff(n_t,type,n:word>$int).
tff(same_t,type,same:(word*word)>$o).
tff(ext,axiom,![X:word,Y:word]:(same(X,Y) => X=Y)).
tff(pair,axiom,same(x,y)).
tff(goal,conjecture,n(x)=n(y)).
TFF
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=14,sup=1,avatar=0,tha=1,awr=1:0,der=0,fsr=0,bd_mode=2,bs_off=1,lrs=0,discount=1,ev=3,tfa_simple=1,unfold_defs=0
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -6 "$stage/$1.check"; exit 1; }
  echo "$1 $2"
}

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
  test "$(grep -c 'typed step=.*verdict=VALID' "$stage/$1.check")" = "$3"
  grep -q 'rule=superposition verdict=VALID' "$stage/$1.check"
}
run direct ',sel_untag=1' 21
grep -Fq 'tag_word(x) = tag_word(y) [resolve 1,0]' "$stage/direct.trace"
sed 's/X0/Z0/g;s/X1/Z1/g' "$stage/direct.proof" > "$stage/renamed.proof"
check renamed VerifiedGood
reject() {
  sed "$2" "$stage/direct.proof" > "$stage/$1.proof"
  ! cmp -s "$stage/direct.proof" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
reject binder '/^tff(c0,/s/X1:word/X1:$int/'
reject aliased '/^tff(c0,/s/same(X0,X1)/same(X0,X0)/'
reject polarity '/^tff(c0,/s/~ (same/(same/'
reject instance '/^tff(p6,/s/x = y/x = x/'
reject reversed '/^tff(p6,/s/x = y/y = x/'
reject changed_order '/^tff(p7,/s/x = y/y = x/'
reject wrong_parent '/^tff(p6,/s/c1, c0/c1, c1/'
reject tag_equality '/^tff(p7,/s/x = y/x = x/'
reject tag_source '/^tff(p7,/s/c4, p6/c1, p6/'
reject tag_target '/^tff(p8,/s/x = y/y = y/'
reject guard '/^tff(c5,/s/$true/$false/'
reject rewrite '/^tff(p11,/s/n(x) != n(x)/x != x/'
reject copy '/^tff(p11,/s/n(x) != n(x)/n(x) != n(y)/'
reject wrong_sign '/^tff(p11,/s/!=/=/'
reject two_rewrites '/^tff(p11,/s/n(x) != n(x)/n(y) != n(x)/'
reject conflict '/^tff(p12,/s/p11/c2/'
reject unsupported '/^tff(p11,/s/superposition/unrecognized/'
sed 's/same(x,y)/same(y,x)/' "$stage/input" > "$stage/other"
cp "$stage/other" "$stage/input"
check direct Unknown
