#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww-trees
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=20
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  if ! timeout 26 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1 ||
     ! grep -q "^% SZS status $status " "$stage/$name.log" ||
     { [ "$status" = VerifiedGood ] && ! grep -Fq 'erased TFF verified: 116 records' "$stage/$name.log"; } ||
     { [ "$status" = Unknown ] && grep -Fq 'erased TFF verified:' "$stage/$name.log"; }; then
    echo "$name expected $status" >&2
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
  printf '%s %s\n' "$name" "$status"
}

reject() {
  local name=$1 expr=$2 source=${3:-proof.p}
  local dest=$stage/$name.p
  if [ "$source" = input ]; then
    cp "$fixture/proof.p" "$dest"
    dest=$stage/input
  else
    cp "$fixture/input" "$stage/input"
  fi
  sed "$expr" "$fixture/$source" > "$dest"
  if cmp -s "$fixture/$source" "$dest"; then
    echo "$name mutation did not match" >&2
    return 1
  fi
  check "$name" Unknown
}

cp "$fixture/input" "$stage/input"
cp "$fixture/proof.p" "$stage/original.p"
check original VerifiedGood
test "$(grep -c 'erased TFF step=.*verdict=VALID' "$stage/original.log")" = 116
grep -Fq 'erased TFF AVATAR final conflict checked: 6 clauses over 5 names' "$stage/original.log"
grep -Fq 'step=p1762 rule=arithmetic_tautology verdict=VALID' "$stage/original.log"
grep -Fq 'step=p2033 rule=arithmetic_tautology verdict=VALID' "$stage/original.log"
grep -Fq 'step=p875 rule=evaluation verdict=VALID' "$stage/original.log"

reject changed_input 's/size1(empty1) = 0/size1(empty1) = 1/' input
reject changed_type 's/size1: tree1 > \$int/size1: tree1 > tree1/' input
reject wrong_source '/^fof(f62,/s/, size_def)/, select_eq)/'
reject wrong_goal '/^fof(f77,/s/wP_parameter_all_trees/size_def/'
reject normalized_bound '/^fof(f77,/s/int_less(N,int_m1)/int_less(N,int_0)/'
reject wrong_negation '/^fof(f77_neg,/s/~((!/((!/'
reject skolem_name '/^fof(f77_sk,/s/sk21,sk22\]/sk21,sk23]/'
reject duplicate_skolem '/^fof(f77_sk,/s/sk21,sk22\]/sk21,sk21]/'
reject wrong_witness '/^fof(f77_sk,/s/int_less(sk9,int_0)/int_less(sk12,int_0)/'
reject wrong_projection '/^cnf(c157,/s/sk19(X16)/sk20(X16)/'
reject wrong_tag '/^fof(f109,/s/tag_tree1(node1/tag_uni(node1/'
reject tag_permutation '/^fof(f93,/s/ = set(X1,X2,/ = set(X2,X1,/'
reject missing_tag '/^cnf(c166,/s/tag_tree1(sk22)/sk22/'
reject altered_coeff '/^cnf(p1762,/s/int_sum(int_1,/int_sum(int_2,/'
reject wrong_sign '/^cnf(p1762,/s/int_neg(sk15)/sk15/'
reject altered_result '/^cnf(p1762,/s/ = sk12,/ = int_sum(sk12,int_1),/'
reject no_arithmetic '/^cnf(p1762,/s/theory(arithmetic)/theory(equality)/'
reject wrong_bound '/^cnf(p2033,/s/int_sum(sk15,int_1)/int_sum(sk15,int_m1)/'
reject no_evaluation_source '/^cnf(p875,/s/, theory(arithmetic)//'
reject missing_parent '/^cnf(p1763,/s/p1762, p1756/p1756/'
reject wrong_rewrite '/^cnf(p1756,/s/size1(sk22)/size1(sk19(sk22))/'
reject wrong_superposition '/^cnf(p185,/s/size1(sk19(X0))/size1(sk20(X0))/'
reject dropped_guard '/^cnf(p1765,/s/ | ~spl50//'
reject unsupported '/^cnf(p1764,/s/inference(resolution,/inference(unsupported,/'
reject wrong_component '/^cnf(p1417,/s/sdef51/sdef50/'
reject branch_polarity '/^cnf(p1416,/s/~spl50/spl50/'
reject split_polarity '/^cnf(ssp40,/s/~spl26/spl26/'
reject wrong_conflict '/^cnf(sct6,/s/p2035/p1766/'
reject missing_sct6 '/^cnf(sat_ref,/s/, sct6//'
reject dangling_sct6 '/^cnf(sct6,/d'
reject wrong_conclusion '/^cnf(sat_ref,/s/\$false/spl51/'
reject malformed_record '/^cnf(p1762,/s/^cnf(/cnfbogus(/'
reject malformed_role '/^cnf(p1764,/s/, plain,/, unknown,/'
reject unexpected_dialect '/^fof(f77_sk,/s/^fof(/cnf(/'
reject normalized_file '/^fof(f77,/s/file(.input.,/file(other,/'
reject wrong_survivor '/^cnf(p875,/s/sk22 !=/sk22 =/'
reject changed_tag_name '/^fof(f109,/s/\[tag_tree1\]/[tag_uni]/'
reject active_conjecture '/^cnf(p1763,/s/p1762, p1756/f77, p1756/'
reject int_collision 's/size1/int_sum/g' input
reject tag_collision 's/size1/tag_uni/g' input
reject duplicate_binder '/size1(node1(X,X1))/s/X1: tree1/X: tree1/' input
cp "$fixture/input" "$stage/input"
sed '/^fof(f62,/s/X1/B/g; /^fof(f62,/s/X/A/g' "$fixture/proof.p" > "$stage/alpha.p"
check alpha VerifiedGood
