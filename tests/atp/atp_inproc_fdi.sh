#!/usr/bin/env bash
# Two different contexts share h(f(a)). The new symbol must avoid sF0,
# and a later definition can refer to an earlier one.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1 THVM_FOL_TRACE_NEW=1
cat > "$stage/input" <<'EOF'
cnf(trigger,axiom,sF0 = zz).
cnf(a,axiom,p(h(f(a))) = b).
cnf(b,axiom,p(X) = q(X)).
cnf(c,negated_conjecture,q(h(f(a))) != b).
EOF
cfg=cfg:select=9,avatar=0,sup=1,discount=1,goal_tier=-1,sine=-1,age_depth=1,fd_mode=0,bd_mode=0,vorder=1,otter_fd=2,otter_fsr=1,awr=1:10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.tstp" > "$stage/$1.check" 2>&1 || true
  grep -Fxq "% SZS status $2 for $1.tstp" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Unsatisfiable ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' \
    "$stage/$1.out" > "$stage/$1.tstp"
  check "$1" VerifiedGood
}
run ordinary ''
run disabled ',fdi=0'
cmp "$stage/ordinary.tstp" "$stage/disabled.tstp"
if grep -Fq 'function definition' "$stage/disabled.trace"; then
  exit 1
fi
run enabled ',fdi=3'
THVM_FOL_VGEN=0 run explicit ',fdi=3,vgen=1'
cmp "$stage/enabled.tstp" "$stage/explicit.tstp"
grep -Fq 'h(f(a)) = sF1 [function definition]' "$stage/enabled.trace"
grep -Fq 'f(a) = sF2, introduced(definition, [new_symbols(definition, [sF2])])' "$stage/enabled.tstp"
grep -Fq 'h(sF2) = sF' "$stage/enabled.tstp"
sed 's/sF2/sF0/g' "$stage/enabled.tstp" > "$stage/collision.tstp"
check collision Unknown
for bad in "$cfg,fdi=-1" "$cfg,fdi=3,vgen=0" "$cfg,fdi=2147483648" cfg:vorder=0,fdi=4 cfg:vorder=1,sup=0,fdi=4; do
  THVM_TPTP_LANE="$bad" timeout 9 "$solver" --wall=4 "$stage/input" > "$stage/bad.out" || true
  grep -q '^% SZS status Error ' "$stage/bad.out"
done
echo 'Fresh function definitions and strict replay passed'
