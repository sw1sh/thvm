#!/usr/bin/env bash
# Usage: bash native_txf_eq.sh CHECKER [SAVED_REPLAY_DIRECTORY]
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

sample SYO345_8 'TXF Boolean equation verified: 10 records'
reject bad_type 's/\$o > \$i/$i > $i/' input
reject bad_goal 's/= cH(\$false) )\./= cH($true) )./' input
reject bad_condition 's/cH(\$true)/cH($false)/' input
reject not_boolean 's/cH(\$true)/cH(tt)/' input
reject fresh 's/cH/tt/g' input
reject missing_symbol 's/cH(\$true)/foo($true)/' input
reject bad_label '/^tff(f0,/s/cTHM615/missing/'
reject bad_file '/^tff(f0,/s/input/other/'
reject changed_role '/^tff(f0,/s/conjecture/axiom/'
reject altered_case '/^tff(f0,/s/cH(tt)/cH(ff)/'
reject selector '/^tff(f0,/s/cH(tt)/cH(unknown)/'
reject wrong_negation '/^tff(f0_neg,/s/~ //'
reject changed_normal '/^tff(f0_nnf,/s/!=/=/'
reject bad_copy '/^tff(f0_sk,/s/cH(tt)/cH(ff)/'
reject wrong_status '/^tff(c0,/s/esa/thm/'
reject dropped_nonreflexive '/^tff(p4,/s/\[c1\]/[c0]/'
reject bad_factor '/^tff(p3,/s/\[c0\]/[c1]/'
reject changed_factor '/^tff(p3,/s/!=/=/'
reject changed_demod '/^tff(p5,/s/cH(tt)/cH(ff)/'
reject missing_unit '/^tff(p5,/s/p4, //'
reject role_flip '/^tff(p6,/s/plain/axiom/'
reject invalid_refutation '/^tff(p6,/s/p5/p3/'
reject extra_info '/^tff(p6,/s/status(thm)/status(thm), unsupported/'
reject unsupported '/^tff(p3,/s/factoring/unsupported/'
echo 'Typed Boolean equation and refusal controls passed'
