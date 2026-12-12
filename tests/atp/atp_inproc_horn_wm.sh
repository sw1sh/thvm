#!/usr/bin/env bash
# Optional third argument is the original TPTP LCL093-1.p.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0
export THVM_PROOFCHECK_WALL=20 THVM_PROOFCHECK_DBG=1
unset THVM_TPTP_LANE

check() {
  local dir=$1
  "$checker" --check --szs "$dir/proof.p" > "$dir/check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$dir/check"
  grep -Eq 'skipped=0 nprob=3([^0-9]|$)' "$dir/check"
}

prove() {
  local dir=$1
  THVM_TPTP_LANE=horn-wm "$solver" --proof --wall=15 "$dir/input" > "$dir/out" 2> "$dir/trace"
  grep -q '^% SZS status Unsatisfiable ' "$dir/out"
  grep -E '^tptp completion wm: [1-9][0-9]* selections, [1-9][0-9]* critical pair enqueues' "$dir/trace"
  grep -Eq '^tptp lane ueq-wm .* r=1$' "$dir/trace"
  [[ $(grep -c '^tptp lane ' "$dir/trace") == 1 ]]
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$dir/out" > "$dir/proof.p"
  grep -Fq "file('input'," "$dir/proof.p"
  grep -q 'inference(equality_encoding,' "$dir/proof.p"
  grep -q 'inference(cp,' "$dir/proof.p"
  if grep -q 'inference(hyper_resolution,' "$dir/proof.p"; then exit 1; fi
  check "$dir"
}

cat > "$tmp/input" <<'P'
cnf(detachment,axiom,(~ p(f(X,Y)) | ~ p(X) | p(Y))).
cnf(fact,axiom,p(f(X,a))).
cnf(goal,negated_conjecture,~ p(a)).
P
prove "$tmp"
mkdir "$tmp/changed"
sed 's/~ p(a)/~ p(b)/' "$tmp/input" > "$tmp/changed/input"
cp "$tmp/proof.p" "$tmp/changed/proof.p"
"$checker" --check --szs "$tmp/changed/proof.p" > "$tmp/changed/check" 2>&1
grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/changed/check"

# The same Horn input still runs through the requested clausal lane.
mkdir "$tmp/ordinary"
cp "$tmp/input" "$tmp/ordinary/input"
THVM_TPTP_LANE=cfg:select=0,sup=1,avatar=0,awr=1:1 "$solver" --proof --wall=4 \
  "$tmp/ordinary/input" > "$tmp/ordinary/out" 2> "$tmp/ordinary/trace"
grep -q '^% SZS status Unsatisfiable ' "$tmp/ordinary/out"
grep -q '^tptp lane cfg ' "$tmp/ordinary/trace"
if grep -q '^tptp completion ' "$tmp/ordinary/trace"; then exit 1; fi
sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/ordinary/out" > "$tmp/ordinary/proof.p"
check "$tmp/ordinary"

# Reject non-Horn clauses, including in otherwise refutable problems.
cat > "$tmp/not-horn" <<'P'
cnf(ab,axiom,(p(a) | q(a))).
cnf(np,axiom,~p(a)).
cnf(nq,negated_conjecture,~q(a)).
P
printf 'cnf(pos,axiom,p(a)).\n' > "$tmp/model"
printf 'fof(pos,axiom,p(a)).\nfof(goal,conjecture,p(a)).\n' > "$tmp/fof"
printf 'tff(goal,conjecture,$true).\n' > "$tmp/typed"
printf 'cnf(pos,axiom,a=b).\ncnf(goal,negated_conjecture,a!=b).\n' > "$tmp/ueq"
for case_name in not-horn model fof typed ueq; do
  expected=Error
  if [[ $case_name == not-horn || $case_name == model ]]; then expected=GaveUp; fi
  THVM_TPTP_LANE=horn-wm "$solver" --wall=3 --proof "$tmp/$case_name" > "$tmp/no.out" 2> "$tmp/no.trace"
  grep -q "^% SZS status $expected " "$tmp/no.out"
  if grep -q '^% SZS output start' "$tmp/no.out" || grep -q '^tptp completion ' "$tmp/no.trace"; then exit 1; fi
done
if [[ -n ${3:-} ]]; then
  mkdir "$tmp/real"
  cp "$3" "$tmp/real/input"
  prove "$tmp/real"
  cmp "$3" "$tmp/real/input"
fi
echo 'In-process Horn completion and strict replay passed.'
