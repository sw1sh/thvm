#!/usr/bin/env bash
# Erasure must preserve the exact positive multiplier used in a real bound.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/real-bounds
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Fx "% SZS status $2 for $1.p" "$stage/$1.log" || { tail -8 "$stage/$1.log"; exit 1; }
}
change() {
  local name=$1 status=$2 input=$3 proof=$4
  sed "$input" "$fixture/input" > "$stage/input"
  sed "$proof" "$fixture/proof.p" > "$stage/$name.p"
  if [[ -n $input ]] && cmp -s "$stage/input" "$fixture/input"; then
    echo "Missing input mutation $name" >&2
    exit 1
  fi
  if [[ -n $proof ]] && cmp -s "$stage/$name.p" "$fixture/proof.p"; then
    echo "Missing proof mutation $name" >&2
    exit 1
  fi
  check "$name" "$status"
}
change original VerifiedGood '' ''
change different VerifiedGood 's/47\.0/6.0/g;s/93\.0/14.0/g' 's/real_47_93/real_3_7/g'
change alpha VerifiedGood '/threshold/,$s/X/Y/g' '/^fof(f2,/s/X/Y/g'
change numerator Unknown 's/47\.0/46.0/' ''
change denominator Unknown 's/93\.0/94.0/' ''
change near Unknown 's/47\.0/47.0000000000000000001/' ''
change integer Unknown 's/c: \$real/c: $int/' ''
change rat Unknown 's/\$real/\$rat/g' ''
change mixed Unknown '1a\
tff(extra,axiom, ! [I:$int] : I = I).
' ''
change forged_name Unknown '1a\
tff(bad,type,real_47_93: $real).
' ''
change wrong_sign Unknown 's/47\.0/-47.0/' 's/real_47_93/real_m47_93/g'
change zero Unknown '' '/^cnf(p43,/s/real_47_93/real_0/'
change wrong_base Unknown '' '/^cnf(p43,/s/,c))/,real_47_93))/'
change unknown_name Unknown '' '/^cnf(p43,/s/real_47_93/real_12_37/'
change reversed Unknown '' '/^cnf(p43,/s/~real_less(real_0,c)/~real_less(c,real_0)/'
change same_sign Unknown '' '/^cnf(p43,/s/~real_less/real_less/'
change missing_theory Unknown '' '/^cnf(p43,/s/theory(arithmetic)//'
change mystery Unknown '' '/^cnf(p43,/s/arithmetic_tautology/mystery/'
change fake_axiom Unknown '' '/^fof(f2,/s/~ real_less(X,X)/~ real_less(X,real_0)/'
change fake_intro Unknown '' '/^fof(f2,/s/theory_axiom, \[\]/theory_axiom, [extra]/'
change missing_source Unknown '' '/^fof(f0,/s/threshold/other/'
change wrong_parent Unknown '' '/^cnf(p45,/s/p44/p41/'
change integer_law Unknown '' '/^fof(f2,/s/~ real_less(X,X)/int_neg(int_neg(X)) = X/'
