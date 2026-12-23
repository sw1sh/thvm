#!/usr/bin/env bash
# Usage: bash native_txf_puz.sh CHECKER [SAVED_REPLAY_DIRECTORY]
set -euo pipefail
checker=$1
saved=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=5

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -14 "$log" >&2
    return 1
  fi
}

sample() {
  src=$saved/$1
  cp "$src/input" "$stage/input"
  cp "$src/proof.p" "$stage/sample.p"
  check sample VerifiedGood
  grep -Fq "$2" "$stage/sample.check"
}

reject() {
  local from=$src/proof.p to=$stage/$1.p
  cp "$src/input" "$stage/input"
  cp "$src/proof.p" "$to"
  if [[ $# == 3 ]]; then
    from=$src/input
    to=$stage/input
  fi
  sed "$2" "$from" > "$to"
  if cmp -s "$from" "$to"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

sample PUZ137_8 'TXF quantified selectors verified: 2 sources, 28 records'
reject bad_const 's/peter: \$i/peter: $o/' input
reject bad_pred 's/\$i \* \$o/$i * $i/' input
reject bad_codomain 's/> \$o/> $i/' input
reject bad_binder 's/\[X: \$o\]/[X: $i]/' input
reject bad_variable 's/~ (X)/~ (Y)/' input
reject wrong_sign 's/=> ~ (X)/=> (X)/' input
reject wrong_connective 's/=> ~ (X)/\& ~ (X)/' input
reject selector_alias 's/peter/tt/g' input
reject missing_symbol 's/says(peter,(X))/says(abc,(X))/' input
reject wrong_goal 's/: says(peter,(X))/: says(peter,$true)/' input
reject wrong_source '/^tff(f0,/s/ax1/thm/'
reject wrong_file '/^tff(f1,/s/input/other/'
reject changed_role '/^tff(f0,/s/axiom/conjecture/'
reject wrong_branch '/^tff(f0,/s/peter,tt/peter,ff/'
reject bad_selector '/^tff(f0,/s/peter,tt/peter,peter/'
reject bad_position '/^tff(f0,/s/peter,tt/tt,tt/'
reject wrong_goal_order '/^tff(f1,/s/peter,ff/peter,tt/'
reject missing_type '/proof_guard_0,/d'
reject wrong_type '/proof_guard_0,/s/\$o/$i/'
reject wrong_guard '/^tff(sdef2,/s/peter,tt/peter,ff/'
reject guard_alias '/^tff(sdef2,/s/\[spl2\]/[spl1]/'
reject bad_component '/^tff(p4,/s/sdef2/sdef1/'
reject bad_component_sign '/^tff(p4,/s/~ //'
reject bad_parent '/^tff(p6,/s/p4, p1/p4, p2/'
reject bad_clause '/^tff(c2,/s/peter,tt/peter,ff/'
reject bad_split '/^tff(ssp1,/s/sdef2/sdef1/'
reject missing_conflict '/^tff(sat_ref,/s/, sct2//'
reject missing_final '/^tff(sat_ref,/d'
reject unsupported '/^tff(c1,/s/cnf_transformation/unsupported/'
echo 'Typed quantified selector replay and refusal controls passed'
