#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

cat >"$stage/input" <<'EOF'
tff(f_type, type, f:$int>$int).
tff(g_type, type, g:$int>$int).
tff(offset, axiom, ! [X:$int] : ($sum(1,f(X)) = $sum(88,$product(100,X)))).
tff(target, conjecture, f(2) = $sum(87,$product(100,2))).
EOF

cat >"$stage/original.p" <<'EOF'
tff(offset_leaf, axiom, ! [X:$int] : ($sum(1,f(X)) = $sum(88,$product(100,X))), file('input', offset)).
tff(shifted, plain, ! [Y:$int] : (f(Y) = $sum(87,$product(100,Y))), inference(polynomial_evaluation, [status(thm)], [offset_leaf, theory(arithmetic)])).
tff(goal, conjecture, f(2) = $sum(87,$product(100,2)), file('input', target)).
tff(negative, negated_conjecture, f(2) != $sum(87,$product(100,2)), inference(negated_conjecture, [status(cth)], [goal])).
tff(close, plain, $false, inference(resolution, [status(thm)], [shifted, negative])).
EOF

check() {
  local name=$1 status=$2 detail=$3
  if ! timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log" ||
     ! grep -Fq "$detail" "$stage/$name.log"; then
    printf '%s: expected %s and %s\n' "$name" "$status" "$detail" >&2
    cat "$stage/$name.log" >&2
    return 1
  fi
}

reject() {
  local name=$1 step=$2 rule=$3 edit=$4
  sed -e "/^tff($step,/!b" -e "$edit" "$stage/original.p" >"$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    printf '%s: mutation did not change the proof\n' "$name" >&2
    return 1
  fi
  check "$name" Unknown "step=$step rule=$rule verdict=UNKNOWN"
}

check original VerifiedGood 'step=shifted rule=polynomial_evaluation verdict=VALID'
grep -Fq 'step=close rule=resolution verdict=VALID' "$stage/original.log"

reject wrong_sign shifted polynomial_evaluation 's/ = / != /'
reject wrong_offset shifted polynomial_evaluation 's/\$sum(87,/$sum(89,/'
reject wrong_coefficient shifted polynomial_evaluation 's/\$product(100,Y)/$product(99,Y)/'
reject existential_binder shifted polynomial_evaluation 's/! \[Y/? [Y/'
reject independent_binder shifted polynomial_evaluation 's/Y:\$int\]/Y:$int,Z:$int]/;s/\$product(100,Y)/$product(100,Z)/'
reject wrong_function shifted polynomial_evaluation 's/f(Y)/g(Y)/'
reject wrong_argument shifted polynomial_evaluation 's/f(Y)/f(1)/'
reject missing_premise shifted polynomial_evaluation 's/offset_leaf, //'
reject missing_arithmetic shifted polynomial_evaluation 's/, theory(arithmetic)//'
reject missing_close_premise close resolution 's/, negative\]/]/'

sed '/^tff(offset, axiom,/s/\$sum(88,/$sum(89,/' "$stage/input" >"$stage/changed.input"
if cmp -s "$stage/input" "$stage/changed.input"; then
  printf 'changed_original: mutation did not change the input\n' >&2
  exit 1
fi
mv "$stage/changed.input" "$stage/input"
cp "$stage/original.p" "$stage/changed_original.p"
check changed_original Unknown 'step=offset_leaf rule=file verdict=UNKNOWN'

ground() {
  local name=$1 d=$2 rhs=$3 status=$4 verdict=$5
  cat >"$stage/input" <<EOF
tff(f_type,type,f:\$int>\$int).
tff(g_type,type,g:\$int>\$int).
tff(a,axiom,\$sum($d,g(2)) = \$sum(5,f(2))).
tff(b,axiom,$rhs != f(2)).
EOF
  cat >"$stage/$name.p" <<EOF
tff(a,axiom,\$sum($d,g(2)) = \$sum(5,f(2)),file('input',a)).
tff(b,axiom,$rhs != f(2),file('input',b)).
tff(shifted,plain,$rhs = f(2),inference(polynomial_evaluation,[status(thm)],[a,theory(arithmetic)])).
tff(end,plain,\$false,inference(resolution,[status(thm)],[shifted,b])).
EOF
  check "$name" "$status" "step=shifted rule=polynomial_evaluation verdict=$verdict"
}
ground cheaper 3 '$sum(-2,g(2))' VerifiedGood VALID
ground equal 5 'g(2)' VerifiedGood VALID
ground reversed_sign 3 '$sum(2,g(2))' Unknown UNKNOWN
ground dropped_nonzero 3 'g(2)' Unknown UNKNOWN
ground altered_ground_term 5 'g(1)' Unknown UNKNOWN

echo 'native typed quantified and ground offset evaluation: ok'
