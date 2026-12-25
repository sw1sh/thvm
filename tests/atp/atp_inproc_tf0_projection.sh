#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=1,avatar=0
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 12 "$solver" --proof --wall=6 "$stage/input" >"$stage/$1.out" 2>"$stage/$1.trace"
  grep -Eq "^% SZS status ($3) " "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" >"$stage/$1.proof"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.check" || { tail -5 "$stage/$1.check"; exit 1; }
}
invalid() {
  THVM_TPTP_LANE="$cfg$1" timeout 8 "$solver" --wall=4 "$stage/input" >"$stage/error" 2>&1 || true
  grep -q '^% SZS status Error ' "$stage/error"
}

cat >"$stage/input" <<'INPUT'
tff(a_sort,type,a:$tType).
tff(b_sort,type,b:$tType).
tff(x_type,type,x:a).
tff(y_type,type,y:a).
tff(box_type,type,box:a>b).
tff(open_type,type,open:b>a).
tff(q_type,type,q:a>$o).
tff(noise,axiom,q(y)).
tff(project,axiom, ! [X:a] : open(box(X)) = X).
tff(equal,axiom,box(x) = box(y)).
tff(goal,conjecture,x = y & box(x) = box(y)).
INPUT
run normal '' Theorem
run off ,tf0_projection=0 Theorem
cmp "$stage/normal.proof" "$stage/off.proof"
grep -E '^\[(TP|TN|TG)\]' "$stage/normal.trace" >"$stage/normal.search"
grep -E '^\[(TP|TN|TG)\]' "$stage/off.trace" >"$stage/off.search"
cmp "$stage/normal.search" "$stage/off.search"
check normal VerifiedGood
# A projected ground tag is printed as true. It must leave the entire
# ground clause unchanged and must cite the clausified identity.
grep -Eq '^tff\(p6, .*inference\(demodulation, \[status\(thm\)\], \[p6_f0, c[0-9]+\]\)' "$stage/normal.proof"
sed '/^tff(p6,/s/open(box(\([xy]\))) = [xy]/open(box(\1)) = \1/' "$stage/normal.proof" > "$stage/changed.proof"
sed '/^tff(p6,/s/p6_f0, c/p6_f0, f/' "$stage/normal.proof" > "$stage/early.proof"
sed '/^tff(p6,/s/demodulation/superposition/' "$stage/normal.proof" > "$stage/instance.proof"
for bad in changed early instance; do
  if cmp -s "$stage/$bad.proof" "$stage/normal.proof"; then exit 1; fi
  check "$bad" 'Unknown|VerifiedBad'
done
invalid ,tf0_projection=2
invalid ,tf0_projection=1,tfa_fsine=1/2/0/0
invalid ,tf0_projection=1,tfa_descent=1
run active ,tf0_projection=1 Theorem
grep -q 'tf0_projection=1 pruned=1' "$stage/active.trace"
grep -q "file('input', project)" "$stage/active.proof"
check active VerifiedGood
sed 's/open(box(X)) = X/X = open(box(X))/' "$stage/input" >"$stage/reverse"
mv "$stage/reverse" "$stage/input"
run reversed ,tf0_projection=1 Theorem
grep -q 'tf0_projection=1 pruned=1' "$stage/reversed.trace"
check reversed VerifiedGood
sed 's/X = open(box(X))/X = X/' "$stage/input" >"$stage/change"
mv "$stage/change" "$stage/input"
check active 'VerifiedBad|Unknown'
run absent ,tf0_projection=1 'CounterSatisfiable|GaveUp|Timeout'
grep -q 'tf0_projection=1 pruned=0' "$stage/absent.trace"
sed -e 's/X = X/open(box(X)) = X/' -e '/^tff(equal,/d' -e '/^tff(noise,/a\
tff(conflict,axiom,~q(y)).
' "$stage/input" >"$stage/partial"
mv "$stage/partial" "$stage/input"
run subset ,tf0_projection=1 'GaveUp|Timeout'
grep -q 'tf0_projection=1 pruned=1' "$stage/subset.trace"
echo 'inproc projection selection and full-input replay ok'
