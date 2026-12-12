#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cat > "$stage/input" <<'EOF'
cnf(left,axiom,(~r(X) | q(X) | t(X))).
cnf(right,axiom,(~r(X) | q(a) | t(X))).
cnf(force,axiom,(~r(X) | q(X))).
cnf(last,axiom,(~w(X) | p(X))).
cnf(choice,negated_conjecture,(~p(a) | ~q(a))).
cnf(trigger,negated_conjecture,r(a)).
cnf(end,negated_conjecture,w(a)).
EOF
unset THVM_FOL_VAVATAR
cfg=cfg:avatar=1,vavatar=1,acc=0,sac=0,sos=2,discount=0,select=17,fsr=1,otter_fsr=0,bs_off=1,bd_mode=2,fd_mode=2,sup=1,unfold_defs=0,der=0,updr_off=1,goal_tier=0,awr=1:0,vav_fsr=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
}
run ordinary ''
run disabled ',vav_thaw_fs=0'
cmp "$stage/ordinary.search" "$stage/disabled.search"
cmp "$stage/ordinary.proof" "$stage/disabled.proof"
run enabled ',vav_thaw_fs=1'
grep -Fq '[TG] fsr-park: id:13 side:6 step:1' "$stage/enabled.search"
grep -Fq '[TG] fsr-park: id:15 side:6 step:1' "$stage/enabled.search"
grep -Fq '[TG] thaw-subsumed: id:15 side:13 step:2' "$stage/enabled.search"
grep -Fv '[TG] thaw-subsumed:' "$stage/enabled.search" | cmp - "$stage/ordinary.search"
cmp "$stage/ordinary.proof" "$stage/enabled.proof"
# Without the level trace, guard updates run directly in guard order.
THVM_FOL_TRACE_GIVEN=0 run direct ',vav_thaw_fs=1'
grep -E '^\[TN\]' "$stage/enabled.search" > "$stage/enabled.new"
grep -E '^\[TN\]' "$stage/direct.search" | cmp - "$stage/enabled.new"
cmp "$stage/enabled.proof" "$stage/direct.proof"
grep -Fq 'cnf(p17, plain, ($false | ~spl2), inference(resolution, [status(thm)], [p6, p16]))' "$stage/enabled.proof"
for bad in -1 2 256 true 1,vav_fsr=0,avatar=0 1,vav_fsr=0,vavatar=0; do
  THVM_TPTP_LANE="$cfg,vav_thaw_fs=$bad" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$stage/bad.out"
done

reject() {
  sed "$2" "$stage/enabled.proof" > "$stage/$1.proof"
  if cmp -s "$stage/enabled.proof" "$stage/$1.proof"; then
    exit 1
  fi
  check "$1" VerifiedBad
  grep -Fq "% bad step: $3 " "$stage/$1.check"
}
reject other '/^cnf(p17,/s/\[p6, p16\]/[p6, p18]/' p17
reject attribution '/^cnf(sat_ref,/s/, sct1//' sat_ref
sed '/^cnf(force,/s/q(X)/q(b)/' "$stage/input" > "$stage/altered"
mv "$stage/altered" "$stage/input"
check enabled VerifiedBad
grep -Fq '% bad step: f2 ' "$stage/enabled.check"
echo 'AVATAR forward subsumption on restoration and three strict replay controls passed'
