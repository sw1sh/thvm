#!/usr/bin/env bash
# Usage: bash native_txf_split.sh CHECKER [SAVED_REPLAY_DIRECTORY]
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

sample SYO366_8 'TXF case split verified: 1 sources, 1 definitions'
grep -Fq 'erased TFF verified: 31 records' "$stage/sample.check"
reject wrong_type 's/cP: \$o > \$o/cP: $i > $o/' input
reject wrong_goal 's/cP(\$true)/cP($false)/' input
reject unknown_proposition 's/cP(( cA/cP(( undeclared/' input
reject wrong_label '/^fof(f1,/s/cTRIVEXT4/missing/'
reject changed_condition '/^fof(f0,/s/cA => cA/cA \& cA/'
reject missing_definition '/^fof(f0,/d'
reject wrong_name '/^fof(f0,/s/\[bG0\]/[bG1]/'
reject wrong_branch '/^fof(f1,/s/cP(ff)/cP(tt)/'
reject false_conflict '/^cnf(sat_ref,/s/\[ssp0, .*/[ssp0]))./'
reject wrong_split '/^cnf(ssp1,/s/sdef2/sdef1/'
reject unsupported '/^fof(f1_nnf,/s/nnf_transformation/unsupported/'

sample CSR151_8 'TXF case split verified: 2 sources, 2 definitions'
grep -Fq 'erased TFF verified: 35 records' "$stage/sample.check"
reject unused_decl 's/num: \$tType/num: missing/' input
reject removed_symbol '/^tff(lSue_THFTYPE_i,/{N;d;}' input
reject wrong_result 's/likes_THFTYPE_IiioI: ( \$i \* \$i ) > \$o/likes_THFTYPE_IiioI: ( $i * $i ) > $i/' input
reject wrong_axiom '/^tff(ax,/,/^tff(con,/s/lSue_THFTYPE_i/lMary_THFTYPE_i/' input
reject changed_symbol '/^fof(f2,/s/lSue_THFTYPE_i/lMary_THFTYPE_i/'
reject changed_name '/^fof(f2,/s/bG1/bG0/g'
reject alias_source '/^fof(f3,/s/, con))/, ax))/'
reject changed_role '/^fof(f3,/s/conjecture/axiom/'
reject wrong_argument '/^fof(f1,/s/lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i)/lBill_THFTYPE_i/'
reject false_clause '/^cnf(c9,/s/~likes/likes/'
reject wrong_end '/^cnf(p24,/s/p23/p17/'

sample CSR126_8 'TXF case split verified: 3 sources, 1 definitions'
grep -Fq 'erased TFF verified: 69 records' "$stage/sample.check"
reject bad_binder 's/\[X: \$i\]/[X: num]/' input
reject changed_input 's/lSue_THFTYPE_i,X)/lMary_THFTYPE_i,X)/' input
reject false_binder '/^fof(f1,/s/bG0(X)/bG0(lBill_THFTYPE_i)/'
reject free '/^fof(f1,/s/bG0(X)/bG0(Y)/'
reject false_arity '/^fof(f2,/s/bG0(X)/bG0/g'
reject wrong_antecedent '/^fof(f1,/s/lMary_THFTYPE_i/lSue_THFTYPE_i/'
reject missing_param '/^fof(f0,/s/(T,tt)/(lBill_THFTYPE_i,tt)/'
reject false_guard '/^cnf(p33,/s/spl10/spl9/'
reject false_split '/^cnf(ssp0,/s/sdef1/sdef4/'
reject no_refutation '/^cnf(sat_ref,/d'
echo 'Typed Boolean case splits and refusal controls passed'
