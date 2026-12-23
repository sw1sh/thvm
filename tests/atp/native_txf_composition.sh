#!/usr/bin/env bash
# Usage: bash native_txf_composition.sh CHECKER [SAVED_REPLAY_DIRECTORY]
set -euo pipefail
checker=$1
saved=${2:-$(cd "$(dirname "$0")" && pwd)/data/replay}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=5 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
  if [[ $status == VerifiedGood ]]; then
    grep -Fq "TXF Boolean composition verified: $3 definitions" "$log"
    grep -Fq "erased TFF verified: $4 records" "$log"
  fi
}

sample() {
  src=$saved/SYO500_8.$1
  cp "$src/input" "$stage/input"
  cp "$src/proof.p" "$stage/sample.p"
  check sample VerifiedGood "$2" "$3"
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

sample 003 10 318
sed 's/f0(/apply_bool(/g;s/f0:/apply_bool:/;s/kaminski3,/identity,/' "$src/input" > "$stage/input"
sed 's/f0(/apply_bool(/g;s/kaminski3)/identity)/' "$src/proof.p" > "$stage/renamed.p"
check renamed VerifiedGood 10 318
reject argument_type 's/f1: \$o > \$o/f1: $i > $o/' input
reject result_type 's/f1: \$o > \$o/f1: $o > $i/' input
reject proposition_type 's/x: \$o/x: $i/' input
reject undeclared 's/f2(x)/absent(x)/' input
reject changed_arity 's/f2(x)/f2(x,x)/' input
reject changed_term 's/f2(x)/f1(x)/' input
reject changed_sign 's/ = f0/ != f0/' input
reject changed_role 's/kaminski3,conjecture/kaminski3,axiom/' input
reject duplicate_decl 's/f2: \$o/f1: $o/' input
reject helper_collision 's/x: \$o/bG0: $o/;s/(x)/(bG0)/g' input
reject true_collision 's/x: \$o/tt: $o/;s/(x)/(tt)/g' input
reject wrong_goal '/^fof(f10,/s/kaminski3/other/'
reject wrong_outer '/^fof(f10,/s/f0(tt)/f2(tt)/'
reject dropped_record '/^fof(f9,/d'
reject duplicate_record '/^fof(f9,/p'
reject false_label '/^fof(f9,/s/\[bG9\]/[bG8]/'
reject false_role '/^fof(f9,/s/axiom/conjecture/'
reject extra_annotation '/^fof(f9,/s/))\.$/),[status(thm)])./'
reject cycle '/^fof(f9,/s/bG8/bG9/g'
reject crossed_chains '/^fof(f9,/s/bG8/bG3/g'
reject mismatched_branch '/^fof(f9,/s/~ (bG8)/~ (bG7)/'
reject wrong_branch '/^fof(f0,/s/f2(ff)/f1(ff)/'
reject false_constant '/^fof(f0,/s/f2(tt)/f2(ff)/'
reject first_polarity '/^fof(f0,/s/~ (x)/(x)/'
reject false_nnf '/^fof(f0_nnf,/s/~(bG0)/bG0/'
reject false_skolem '/^fof(f0_sk,/s/f2(tt)/f2(ff)/'
reject false_clause '/^cnf(c55,/s/f0(ff)/f0(tt)/'
reject false_cnf_name '/^cnf(c71,/s/\[def0\]/[bG9]/'
reject source_order '/^cnf(c55,/s/\[f9_sk\]/[f10_sk]/'
reject wrong_resolvent '/^cnf(p61,/s/bG9/bG8/'
reject unsupported '/^cnf(p61,/s/resolution/magic/'
reject wrong_status '/^cnf(p61,/s/status(thm)/status(esa)/'
reject wrong_final '/^cnf(p418,/s/p412/p416/'
reject not_false '/^cnf(p418,/s/\$false/$true/'

sample 004 14 319
reject avatar_alias '/^fof(sdef4,/s/spl4/bG0/g'
reject wrong_component '/^cnf(p6,/s/~x/x/'
reject missing_guard '/^cnf(p7,/s/ | ~spl4//'
reject wrong_split '/^cnf(ssp0,/s/sdef2/sdef4/'
reject guard_polarity '/^cnf(sct0,/s/~spl4/spl4/'
reject missing_conflict '/^cnf(sat_ref,/d'
reject false_conflict '/^cnf(sat_ref,/s/\[ssp0, .*/[ssp0]))./'

sample 008 30 639
reject large_false_branch '/^fof(f0,/s/f7(tt)/f6(tt)/'
reject large_false_conflict '/^cnf(sat_ref,/s/\[ssp0, .*/[ssp0]))./'
echo 'Boolean composition and refusal controls passed'
