#!/usr/bin/env bash
# Usage: bash native_txf_seu.sh CHECKER [SAVED_REPLAY_DIRECTORY]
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

sample SEU503_8 'TXF quantified definitions verified: 10 records'
reject bad_original 's/in(Xx,emptyset)/in(Xx,Xx)/' input
reject bad_goal 's/~ in(Xx,emptyset)/in(Xx,emptyset)/' input
reject bad_role 's/emptysetE,definition/emptysetE,axiom/' input
reject bad_type 's/emptyset: \$i/emptyset: $o/' input
reject bad_binder 's/\[Xphi: \$o\]/[Xphi: $i]/' input
reject bad_boolean 's/: (Xphi)/: ~ (Xphi)/' input
reject bad_symbol 's/in(Xx,emptyset)/unknown(Xx,emptyset)/' input
reject bad_definition '/^tff(f0,/s/~ //'
reject bad_attribution '/^tff(f0,/s/, emptysetE))/, wrong))/'
reject alter_kind '/^tff(f0,/s/definition/axiom/'
reject alter_source '/^tff(f0,/s/input/other/'
reject alter_direction '/^tff(f0_pd,/s/=>/<=/'
reject alter_projection '/^tff(f0_pd,/s/~ //'
reject false_clause '/^tff(c0,/s/~ //'
reject bad_parent '/^tff(c0,/s/\[f0\]/[f0_pd]/'
reject bad_variable '/^tff(f1_sk,/s/bind(Xx,/bind(Xy,/'
reject bad_witness '/^tff(f1_sk,/s/bind(Xx,sk1)/bind(Xx,emptyset)/'
reject missing_type '/proof_witness_1,/d'
reject wrong_witness_type '/proof_witness_1,/s/\$i/$o/'
reject reused_witness 's/sk1/emptyset/g'
reject bad_instance '/^tff(c3,/s/in(sk1/in(emptyset/'
reject false_step '/^tff(p3,/s/~ //'
reject bad_contradiction '/^tff(p4,/s/p3, c3/c0, c3/'
reject wrong_status '/^tff(p4,/s/thm/esa/'
reject unsupported '/^tff(f0_pd,/s/unused_predicate_definition_removal/unsupported/'

sample SEU527_8 'TXF quantified definitions verified: 19 records'
reject bad_result 's/setadjoin: ( \$i \* \$i ) > \$i/setadjoin: ( $i * $i ) > $o/' input
reject wrong_variable 's/in(Xy,A)/in(Xx,A)/' input
reject binder_shadow 's/\[Xphi: \$o\]/[Xx: $o]/' input
reject changed_boolean 's/=> (Xphi)/=> ~ (Xphi)/' input
reject changed_equality 's/Xy = Xx/Xy != Xx/' input
reject wrong_equality '/^tff(f1,/s/Xy = Xx/Xy = A/'
reject wrong_negative '/^tff(f1_pd,/s/Xy != Xx/Xy = Xx/'
reject wrong_source_role '/^tff(f1_pd,/s/plain/definition/'
reject missing_guard '/^tff(c2,/s/~ (setadjoinE) | //'
reject changed_clause '/^tff(c2,/s/X2 = X0/X2 = X1/'
reject merged_binder '/^tff(c2,/s/X1:/X0:/'
reject crossed_binds '/^tff(f2_sk,/s/bind(Xx,sk4), bind(Xy,sk5)/bind(Xx,sk5), bind(Xy,sk4)/'
reject missing_bind '/^tff(f2_sk,/s/, bind(Xy,sk5)//'
reject bad_tuple '/^tff(f2_sk,/s/\[sk4,sk5\]/[sk5,sk4]/'
reject alias_tuple 's/sk5/sk4/g'
reject bad_negation '/^tff(f2_neg,/s/~ //'
reject wrong_argument '/^tff(c8,/s/in(sk4/in(sk5/'
reject bad_substitution '/^tff(p8,/s/in(sk4/in(sk5/'
reject wrong_selection '/^tff(p7,/s/c2, c7/c2, c8/'
reject changed_equality_parent '/^tff(p9,/s/p8, p6/p8, c6/'
reject altered_demod '/^tff(p11,/s/sk4 != sk4/sk4 != sk5/'
reject missing_parent '/^tff(p12,/s/p11/c9/'
reject missing_end '/^tff(p12,/d'
echo 'Typed definition and witness refusal controls passed'
