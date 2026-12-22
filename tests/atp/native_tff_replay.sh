#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixtures=$root/tests/atp/data/tfa/native_replay
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 verdict=$2 detail=$3
  local log=$stage/$name.log
  "$checker" --szs --check "$stage/proof.p" >"$log" 2>&1
  if ! grep -Fxq "% SZS status $verdict for proof.p" "$log" ||
     ! grep -Fq "$detail" "$log"; then
    cat "$log" >&2
    return 1
  fi
  printf '%s %s\n' "$name" "$verdict"
}

cp "$fixtures/bd-rewrite/"{input,proof.p} "$stage"
check rewrite VerifiedGood 'step=p113 rule=evaluation verdict=VALID'
sed 's/tff(p113, plain, p(7)/tff(p113, plain, p(8)/' "$fixtures/bd-rewrite/proof.p" >"$stage/proof.p"
check wrong_ground_sum Unknown 'step=p113 rule=evaluation verdict=UNKNOWN'

cat > "$stage/compare" <<'P'
tff(bound, axiom, $less(1,1)).
P
cat > "$stage/compare.p" <<'P'
tff(f0, axiom, $less(1,1), file('input', bound)).
tff(close, plain, $false, inference(evaluation, [status(thm)], [f0,theory(arithmetic)])).
P
compare_unit() {
  sed "s/\\\$less(1,1)/$1/g" "$stage/compare" > "$stage/input"
  sed "s/\\\$less(1,1)/$1/g" "$stage/compare.p" > "$stage/proof.p"
  check "$2" "$3" "step=close rule=evaluation verdict=$4"
}
compare_unit '$less(1,1)' equal_endpoints VerifiedGood VALID
compare_unit '~ $less(1,2)' false_negative_bound VerifiedGood VALID
compare_unit '$less(1,2)' true_positive_bound Unknown UNKNOWN
compare_unit '~ $less(1,1)' true_negative_bound Unknown UNKNOWN
compare_unit '$less(9007199254740992,9007199254740993)' adjacent_bound Unknown UNKNOWN
sed 's/,theory(arithmetic)//' "$stage/compare.p" > "$stage/proof.p"
cp "$stage/compare" "$stage/input"
check bound_without_theory Unknown 'step=close rule=evaluation verdict=UNKNOWN'

cp "$fixtures/polynomial-demod/"{input,proof.p} "$stage"
check polynomial VerifiedGood 'step=p9 rule=polynomial_evaluation verdict=VALID'
sed 's/^tff(p9, plain, p(\$sum(\$product(2,b)/tff(p9, plain, p($sum($product(3,b)/' \
  "$fixtures/polynomial-demod/proof.p" >"$stage/proof.p"
check wrong_coefficient Unknown 'step=p9 rule=polynomial_evaluation verdict=UNKNOWN'

cp "$fixtures/polynomial-demod/proof.p" "$stage/proof.p"
sed 's/f(a,b,c) = \$sum(b,c)/f(a,b,c) = $sum(b,b)/' "$fixtures/polynomial-demod/input" >"$stage/input"
check wrong_original Unknown 'step=f1 rule=file verdict=UNKNOWN'
sed 's/b: \$int/b: $rat/' "$fixtures/polynomial-demod/input" >"$stage/input"
check wrong_type Unknown 'reason=type declaration'
sed 's/b: \$int/b: '\''$int'\''/' "$fixtures/polynomial-demod/input" >"$stage/input"
check quoted_type Unknown 'problem_unread=1'

cp "$fixtures/polynomial-demod/input" "$stage/input"
sed 's/inference(polynomial_evaluation,/inference(unsupported_rule,/' \
  "$fixtures/polynomial-demod/proof.p" >"$stage/proof.p"
check unknown_inference Unknown 'step=p9 rule=unsupported_rule verdict=UNKNOWN'

cp "$fixtures/polynomial-demod/proof.p" "$stage/proof.p"
printf '\0tff(extra,plain,$false,inference(unsupported_rule,[],[])).\n' >>"$stage/proof.p"
check binary_tail Unknown 'proof_formulas=13'

for file in input proof.p; do
  sed 's/\$product(2,/$product(9007199254740993,/g' \
    "$fixtures/polynomial-demod/$file" >"$stage/$file"
done
check large_coefficient VerifiedGood 'step=p9 rule=polynomial_evaluation verdict=VALID'
sed '/^tff(p9,/s/9007199254740993/9007199254740992/' \
  "$stage/proof.p" >"$stage/altered.p"
mv "$stage/altered.p" "$stage/proof.p"
check adjacent_coefficient Unknown 'step=p9 rule=polynomial_evaluation verdict=UNKNOWN'

guarded=$fixtures/guarded-file
cp "$guarded/"{input,proof.p} "$stage"
check guarded_file_links VerifiedGood 'step=rule rule=file verdict=VALID'
grep -Fq 'step=def rule=file verdict=VALID' "$stage/guarded_file_links.log"
sed '/^tff(rule,/s/\$less(U,0)/$less(0,U)/' "$guarded/proof.p" >"$stage/proof.p"
check reversed_integer_guard Unknown 'step=rule rule=file verdict=UNKNOWN'
sed '/^tff(rule,/s/\$less(U,0)/~ $less(U,0)/' "$guarded/proof.p" >"$stage/proof.p"
check wrong_integer_complement Unknown 'step=rule rule=file verdict=UNKNOWN'
sed '/^tff(def,/s/d(U,V)/d(V,U)/' "$guarded/proof.p" >"$stage/proof.p"
check wrong_alpha_binding Unknown 'step=def rule=file verdict=UNKNOWN'
sed '/^tff(def,/s/\[V:\$int\]/[V:$rat]/' "$guarded/proof.p" >"$stage/proof.p"
check wrong_quantifier_sort Unknown 'step=def verdict=UNKNOWN reason=clause or type'
sed '/^tff(def,/s/, definition))/, guarded))/' \
  "$guarded/proof.p" >"$stage/proof.p"
check wrong_file_citation Unknown 'step=def rule=file verdict=UNKNOWN'
cp "$guarded/proof.p" "$stage/proof.p"
sed '/^tff(guarded,/s/\$lesseq(0,X)/$lesseq(1,X)/' "$guarded/input" >"$stage/input"
check changed_guard_endpoint Unknown 'step=rule rule=file verdict=UNKNOWN'

witness=$fixtures/thi-witness
cp "$witness/"{input,proof.p} "$stage"
check theory_witness VerifiedGood 'step=p44 original=interval binder=X0 value=74 removed=2'
for value in 73 75; do
  sed "/^tff(p44,/s/p(74)/p($value)/" "$witness/proof.p" >"$stage/proof.p"
  check "open_interval_$value" Unknown 'step=p44 rule=theory_instantiation verdict=UNKNOWN'
done

cp "$witness/proof.p" "$stage/proof.p"
sed 's/\$less(73,X)/$less(74,X)/' "$witness/input" >"$stage/input"
check altered_interval Unknown 'step=f0 rule=file verdict=UNKNOWN'
sed 's/! \[X:\$int\] : (~\$less(73,X)/! [X:$int] : ! [X:$int] : (~$less(73,X)/' \
  "$witness/input" >"$stage/input"
check nested_shadowing Unknown 'typed original=interval verdict=UNKNOWN reason=clause or type'

cp "$witness/input" "$stage/input"
sed '/^tff(c0,/s/p(X0)/p(Y)/' "$witness/proof.p" >"$stage/proof.p"
check free_variable Unknown 'proof_unread=1'
sed '/^tff(c0,/s/X0:\$int/X0:$rat/' "$witness/proof.p" >"$stage/proof.p"
check wrong_binder_sort Unknown 'step=c0 verdict=UNKNOWN reason=clause or type'

for file in input proof.p; do
  sed -e 's/\$less(73,/$less(9007199254740992,/g' -e 's/,75)/,9007199254740994)/g' \
      -e 's/p(74)/p(9007199254740993)/g' "$witness/$file" >"$stage/$file"
done
check large_interval VerifiedGood 'step=p44 original=interval binder=X0 value=9007199254740993 removed=2'
sed '/^tff(p44,/s/p(9007199254740993)/p(9007199254740994)/' \
  "$stage/proof.p" >"$stage/altered.p"
mv "$stage/altered.p" "$stage/proof.p"
check large_interval_endpoint Unknown 'step=p44 rule=theory_instantiation verdict=UNKNOWN'

square=$fixtures/square-nonnegative
cp "$square/"{input,proof.p} "$stage"
check square_nonnegative VerifiedGood 'step=tv16 rule=arithmetic_lemma verdict=VALID'

sed '/^tff(tv16,/s/~ \$less/$less/' "$square/proof.p" >"$stage/proof.p"
check square_wrong_polarity Unknown 'step=tv16 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv16,/s/sk_X1, sk_X1/sk_X1, other/' "$square/proof.p" >"$stage/proof.p"
check square_different_factors Unknown 'step=tv16 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv16,/s/), 0)/), 1)/' "$square/proof.p" >"$stage/proof.p"
check square_wrong_bound Unknown 'step=tv16 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv16,/s/sk_X1, sk_X1/unbound, unbound/' "$square/proof.p" >"$stage/proof.p"
check square_unbound Unknown 'step=tv16 verdict=UNKNOWN reason=clause or type'
sed '/^tff(tv16,/s/\[arithmetic_lemma\]/[arithmetic_lemma, certificate([0])]/' \
  "$square/proof.p" >"$stage/proof.p"
check square_unchecked_certificate Unknown 'step=tv16 rule=introduced verdict=UNKNOWN'
sed '/^tff(tv16,/s/arithmetic_lemma/unsupported_rule/' "$square/proof.p" >"$stage/proof.p"
check square_unknown_annotation Unknown 'step=tv16 rule=introduced verdict=UNKNOWN'

cp "$square/proof.p" "$stage/proof.p"
sed 's/sk_X1, sk_X1/sk_X1, other/' "$square/input" >"$stage/input"
check square_changed_original Unknown 'step=original rule=file verdict=UNKNOWN'
sed 's/sk_X1: \$int/sk_X1: $rat/' "$square/input" >"$stage/input"
check square_wrong_sort Unknown 'typed original=x_type verdict=UNKNOWN reason=type declaration'

avatar=$fixtures/avatar-arithmetic
cp "$avatar/"{input,proof.p} "$stage"
check avatar_arithmetic VerifiedGood 'step=sat_ref rule=avatar_sat_refutation verdict=VALID'
sed '/^tff(p22,/s/~ (\$less(\$sum(a,1),b))/($less($sum(a,1),b))/' \
  "$avatar/proof.p" >"$stage/proof.p"
check false_arithmetic_lemma Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'
sed '/^tff(p22,/s/theory(arithmetic)/theory(equality)/' "$avatar/proof.p" >"$stage/proof.p"
check wrong_theory Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'

cp "$avatar/proof.p" "$stage/proof.p"
sed 's/\$sum(a,1)/$sum(a,2)/' "$avatar/input" >"$stage/input"
check altered_avatar_original Unknown 'step=f1 rule=file verdict=UNKNOWN'
cp "$avatar/input" "$stage/input"
sed '/^tff(p23,/s/\[p22, c1\]/[p22]/' "$avatar/proof.p" >"$stage/proof.p"
check missing_arithmetic_premise Unknown 'step=p23 rule=resolution verdict=UNKNOWN'
sed '/^tff(sct0,/s/\[p24\]/[]/' "$avatar/proof.p" >"$stage/proof.p"
check missing_branch_premise Unknown 'step=sct0 rule=avatar_contradiction_clause verdict=UNKNOWN'
sed '/^tff(ssp0,/s/ | \$less(c,a)//' "$avatar/proof.p" >"$stage/proof.p"
check changed_split Unknown 'step=ssp0 rule=avatar_split_clause verdict=UNKNOWN'
sed '/^tff(sat_ref,/s/, sct1//' "$avatar/proof.p" >"$stage/proof.p"
check missing_component_conflict Unknown 'step=sat_ref rule=avatar_sat_refutation verdict=UNKNOWN'
sed '/^tff(sat_ref,/s/ssp0, //' "$avatar/proof.p" >"$stage/proof.p"
check missing_split_premise Unknown 'step=sat_ref rule=avatar_sat_refutation verdict=UNKNOWN'
sed '/^tff(sat_ref,/s/sct1/sct0/' "$avatar/proof.p" >"$stage/proof.p"
check duplicated_component_conflict Unknown 'step=sat_ref rule=avatar_sat_refutation verdict=UNKNOWN'

for file in input proof.p; do
  sed -e 's/\$less(\$sum(a,1),b)/$less(a,b)/g' -e 's/\$less(b,a)/$less(b,$sum(a,1))/g' \
      "$avatar/$file" >"$stage/$file"
done
check strict_integer_gap VerifiedGood 'step=p22 rule=arithmetic_tautology verdict=VALID'
sed '/^tff(p22,/s/\$sum(a,1)/$sum(a,2)/' "$stage/proof.p" >"$stage/altered.p"
mv "$stage/altered.p" "$stage/proof.p"
check satisfiable_integer_gap Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'

# Keep the originals and both branches in sync so a false cycle fails at the lemma.
for file in input proof.p; do
  sed -e 's/tff(a_type, type, a: \$int)./tff(f_type, type, f: $int > $int)./' \
      -e 's/\$sum(a,1)/$sum(f(c),1)/g' -e 's/\$less(a,c)/$less(f(c),c)/g' \
      -e 's/,a)/,f(c))/g' "$avatar/$file" >"$stage/compound.$file"
done
printf '%s\n' 'tff(d_type,type,d:$int).' 'tff(g_type,type,g:$int > $int).' \
  "tff(quoted_type,type,'f(c)':\$int)." >>"$stage/compound.input"
compound() {
  local file
  for file in input proof.p; do
    sed "$1" "$stage/compound.$file" >"$stage/$file"
  done
}
compound ''
check compound_order VerifiedGood 'step=p22 rule=arithmetic_tautology verdict=VALID'
grep -Fq 'step=sat_ref rule=avatar_sat_refutation verdict=VALID' "$stage/compound_order.log"
sed 's/\$sum(f(c),1)/$sum(f(d),1)/' "$stage/compound.input" >"$stage/input"
check compound_original Unknown 'step=f1 rule=file verdict=UNKNOWN'
for other in 'f(d)' 'g(c)' "'f(c)'"; do
  compound "s/less(b,f(c))/less(b,$other)/g"
  check "compound_vertex_$other" Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'
done
compound 's/\$less(\$sum(f(c),1),b)/$less($difference(f(c),f(d)),0)/g'
check compound_cancellation Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'
compound 's/f(c)/f(f(c))/g; s/less(b,/less(f(d),/g; s/,b)/,f(d))/g'
check nested_order VerifiedGood 'step=sat_ref rule=avatar_sat_refutation verdict=VALID'
cp "$stage/compound.input" "$stage/input"
sed '/^tff(p22,/s/f(c)/f(r)/g' "$stage/compound.proof.p" >"$stage/proof.p"
check compound_argument_sort Unknown 'step=p22 verdict=UNKNOWN reason=clause or type'
sed '/^tff(p22,/s/plain, (/plain, ![X:$int]: (/; /^tff(p22,/s/f(c)/f(X)/g' \
  "$stage/compound.proof.p" >"$stage/proof.p"
check compound_quantified Unknown 'step=p22 rule=arithmetic_tautology verdict=UNKNOWN'

resolution=$fixtures/ground-resolution
cp "$resolution/"{input,proof.p} "$stage"
check ground_binary VerifiedGood 'step=joined rule=resolution verdict=VALID'
grep -Fq 'step=permuted rule=resolution verdict=VALID' "$stage/ground_binary.log"
grep -Fq 'step=factored rule=factoring verdict=VALID' "$stage/ground_binary.log"
sed '/^tff(joined,/s/a | r | r | ~q/a | r | r | q/' \
  "$resolution/proof.p" >"$stage/proof.p"
check wrong_resolvent Unknown 'step=joined rule=resolution verdict=UNKNOWN'
sed '/^tff(joined,/s/\[f0,f1\]/[f0,f0]/' "$resolution/proof.p" >"$stage/proof.p"
check missing_pivot Unknown 'step=joined rule=resolution verdict=UNKNOWN'
sed '/^tff(permuted,/s/~q/q/' "$resolution/proof.p" >"$stage/proof.p"
check changed_polarity Unknown 'step=permuted rule=resolution verdict=UNKNOWN'
sed '/^tff(permuted,/s/~q | r/~q | a/' "$resolution/proof.p" >"$stage/proof.p"
check wrong_multiplicity Unknown 'step=permuted rule=resolution verdict=UNKNOWN'
sed '/^tff(permuted,/s/~q | r/~q/' "$resolution/proof.p" >"$stage/proof.p"
check dropped_duplicate Unknown 'step=permuted rule=resolution verdict=UNKNOWN'
sed '/^tff(permuted,/s/\[joined\]/[]/' "$resolution/proof.p" >"$stage/proof.p"
check missing_unary_parent Unknown 'step=permuted rule=resolution verdict=UNKNOWN'
sed '/^tff(factored,/s/a | r | ~q/r | r | ~q/' "$resolution/proof.p" >"$stage/proof.p"
check wrong_factor Unknown 'step=factored rule=factoring verdict=UNKNOWN'

skolem=$fixtures/guarded-skolem
cp "$skolem/"{input,proof.p} "$stage"
check guarded_skolem VerifiedGood 'step=witness rule=skolemize verdict=VALID'
grep -Fq 'step=branch rule=clausify verdict=VALID' "$stage/guarded_skolem.log"
sed '/^tff(witness,/s/bind(X,k)/bind(Y,k)/' "$skolem/proof.p" >"$stage/proof.p"
check wrong_skolem_binding Unknown 'step=witness rule=skolemize verdict=UNKNOWN'
sed '/^tff(witness,/s/new_symbols(skolem,\[k\])/new_symbols(skolem,[m])/' \
  "$skolem/proof.p" >"$stage/proof.p"
check wrong_skolem_introduction Unknown 'step=witness rule=skolemize verdict=UNKNOWN'
sed '/^tff(branch,/s/\$less(\$product(k,k),0)/$less(k,0)/' \
  "$skolem/proof.p" >"$stage/proof.p"
check wrong_clausification Unknown 'step=branch rule=clausify verdict=UNKNOWN'
cp "$skolem/proof.p" "$stage/proof.p"
printf '%s\n' 'tff(original_k, type, k: $int).' >>"$stage/input"
check nonfresh_skolem Unknown 'step=witness rule=skolemize verdict=UNKNOWN'

exists=$fixtures/guarded-exists
cp "$exists/"{input,proof.p} "$stage"
check existential_witness VerifiedGood 'step=f15_sk rule=skolemisation verdict=VALID'
grep -Fq 'step=c19 rule=cnf_transformation verdict=VALID' "$stage/existential_witness.log"
sed 's/\$greatereq(Y,0)/$lesseq(0,Y)/' "$exists/input" >"$stage/input"
check reversed_guard_equivalent VerifiedGood 'step=f15 rule=file verdict=VALID'
sed 's/\$greatereq(Y,0)/$greatereq(0,Y)/' "$exists/input" >"$stage/input"
check wrong_guard_orientation Unknown 'step=f15 rule=file verdict=UNKNOWN'
sed 's/[?] \[Y:/! [Y:/' "$exists/input" >"$stage/input"
check changed_quantifier Unknown 'step=f15 rule=file verdict=UNKNOWN'
cp "$exists/input" "$stage/input"
sed '/^tff(f15_nnf,/s/\$less(C,0)/$less(C,1)/' "$exists/proof.p" >"$stage/proof.p"
check changed_nnf_guard Unknown 'step=f15_nnf rule=nnf_transformation verdict=UNKNOWN'
sed '/^tff(f15_sk,/s/bind(C,sk0)/bind(D,sk0)/' "$exists/proof.p" >"$stage/proof.p"
check changed_witness_binder Unknown 'step=f15_sk rule=skolemisation verdict=UNKNOWN'
sed '/^tff(f15_sk,/s/small(sk0)/small(0)/' "$exists/proof.p" >"$stage/proof.p"
check changed_witness_term Unknown 'step=f15_sk rule=skolemisation verdict=UNKNOWN'
sed '/^tff(c19,/s/!=/=/' "$exists/proof.p" >"$stage/proof.p"
check wrong_conjunct Unknown 'step=c19 rule=cnf_transformation verdict=UNKNOWN'

identities=$fixtures/integer-identities
cp "$identities/"{input,proof.p} "$stage"
check integer_identities VerifiedGood 'step=c72 rule=cnf_transformation verdict=VALID'
for id in f21 f33 f31 f68; do
  grep -Fq "step=$id rule=theory_axiom verdict=VALID" "$stage/integer_identities.log"
done
for id in c25 c37 c35; do
  grep -Fq "step=$id rule=cnf_transformation verdict=VALID" "$stage/integer_identities.log"
done
sed '/^tff(f21,/s/\$sum(Y,Z)/$sum(Y,Y)/' "$identities/proof.p" >"$stage/proof.p"
check changed_associativity Unknown 'step=f21 rule=theory_axiom verdict=UNKNOWN'
sed '/^tff(f33,/s/\$product(X,Z)/$product(Y,Z)/' "$identities/proof.p" >"$stage/proof.p"
check changed_distributivity Unknown 'step=f33 rule=theory_axiom verdict=UNKNOWN'
sed '/^tff(f31,/s/ = / != /' "$identities/proof.p" >"$stage/proof.p"
check negated_identity Unknown 'step=f31 rule=theory_axiom verdict=UNKNOWN'
sed '/^tff(f68,/s/-1,2/1,2/' "$identities/proof.p" >"$stage/proof.p"
check changed_integer_sign Unknown 'step=f68 rule=theory_axiom verdict=UNKNOWN'
sed '/^tff(f21,/s/! \[X:/? [X:/' "$identities/proof.p" >"$stage/proof.p"
check existential_identity Unknown 'step=f21 rule=theory_axiom verdict=UNKNOWN'
sed '/^tff(f21,/s/Z:\$int/Z:$rat/' "$identities/proof.p" >"$stage/proof.p"
check identity_wrong_sort Unknown 'step=f21 verdict=UNKNOWN reason=clause or type'
sed '/^tff(f31,/s/theory_axiom, \[\]/theory_axiom, [f21]/' "$identities/proof.p" >"$stage/proof.p"
check identity_annotation Unknown 'step=f31 rule=introduced verdict=UNKNOWN'
sed '/^tff(c25,/s/X1,X2/X2,X1/' "$identities/proof.p" >"$stage/proof.p"
check changed_identity_copy Unknown 'step=c25 rule=cnf_transformation verdict=UNKNOWN'
sed '/^tff(c37,/s/\[f33\]/[f21]/' "$identities/proof.p" >"$stage/proof.p"
check wrong_identity_parent Unknown 'step=c37 rule=cnf_transformation verdict=UNKNOWN'

demod=$fixtures/quantified-demod
cp "$demod/"{input,proof.p} "$stage"
check quantified_demod VerifiedGood 'step=p99 rule=demodulation verdict=VALID'
grep -Fq 'step=repeated rule=demodulation verdict=VALID' "$stage/quantified_demod.log"
grep -Fq 'step=nested rule=demodulation verdict=VALID' "$stage/quantified_demod.log"
sed '/^tff(p99,/s/\$less(0,X0)/$less(0,X1)/' "$demod/proof.p" >"$stage/proof.p"
check changed_demod_guard Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(p99,/s/~ (\$less(0,X0)) | //' "$demod/proof.p" >"$stage/proof.p"
check dropped_demod_guard Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(p99,/s/X1,X2/X2,X1/' "$demod/proof.p" >"$stage/proof.p"
check changed_demod_context Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(p99,/s/ = 1/ = g0/' "$demod/proof.p" >"$stage/proof.p"
check unchanged_demod Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(p99,/s/ = 1/ != 1/' "$demod/proof.p" >"$stage/proof.p"
check changed_demod_sign Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(p99,/s/\[c1, c8\]/[c8, c8]/' "$demod/proof.p" >"$stage/proof.p"
check missing_demod_equality Unknown 'step=p99 rule=demodulation verdict=UNKNOWN'
sed '/^tff(repeated,/s/j0(2)/2/; /^tff(nested,/s/j0(2)/2/' "$demod/proof.p" >"$stage/proof.p"
check multiple_demod_instances VerifiedGood 'step=repeated rule=demodulation verdict=VALID'
sed '/^tff(repeated,/s/j0(2)/3/' "$demod/proof.p" >"$stage/proof.p"
check wrong_second_instance Unknown 'step=repeated rule=demodulation verdict=UNKNOWN'
sed '/^tff(nested,/s/\$sum(V,\$sum(V,j0(2)))/$sum(V,V)/' "$demod/proof.p" >"$stage/proof.p"
check wrong_demod_binding Unknown 'step=nested rule=demodulation verdict=UNKNOWN'
sed '/^tff(nested,/s/\[pair,repeated\]/[c4,repeated]/' "$demod/proof.p" >"$stage/proof.p"
check wrong_demod_parent Unknown 'step=nested rule=demodulation verdict=UNKNOWN'

# Isolate the four superposition steps by taking their cited formulas as input.
superpose=$fixtures/integer-superposition
cp "$superpose/"{input,proof.p} "$stage"
check integer_superposition VerifiedGood 'step=p1466_f0 rule=superposition verdict=VALID'
for id in p94_f0 p113 p91230_f0; do
  grep -Fq "step=$id rule=superposition verdict=VALID" "$stage/integer_superposition.log"
done
sed '/^tff(p1466_f0,/s/\$sum(X0,-1)/$sum(X0,-2)/' "$superpose/proof.p" >"$stage/proof.p"
check changed_source_residual Unknown 'step=p1466_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p1466_f0,/s/~ (\$less(0,\$sum(X0,-1))) | //' "$superpose/proof.p" >"$stage/proof.p"
check missing_source_residual Unknown 'step=p1466_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p1466_f0,/s/\$less(0,X0)/$less(0,X1)/' "$superpose/proof.p" >"$stage/proof.p"
check changed_target_residual Unknown 'step=p1466_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p1466_f0,/s/v0(\$sum(X0,-1),X1,X2)/1/' "$superpose/proof.p" >"$stage/proof.p"
check two_superposition_sites Unknown 'step=p1466_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p1466_f0,/s/\[p99, p86\]/[p99,p99]/' "$superpose/proof.p" >"$stage/proof.p"
check wrong_superposition_target Unknown 'step=p1466_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p94_f0,/s/ != / = /' "$superpose/proof.p" >"$stage/proof.p"
check changed_superposition_sign Unknown 'step=p94_f0 rule=superposition verdict=UNKNOWN'
sed '/^tff(p113,/s/\[p112, p95\]/[c12,p95]/' "$superpose/proof.p" >"$stage/proof.p"
check wrong_superposition_rule Unknown 'step=p113 rule=superposition verdict=UNKNOWN'
sed '/^tff(p113,/s/\$sum(4,/$sum(5,/' "$superpose/proof.p" >"$stage/proof.p"
check mismatched_superposition_instance Unknown 'step=p113 rule=superposition verdict=UNKNOWN'
sed '/^tff(p91230_f0,/s/\$sum(-4,/$sum(-5,/' "$superpose/proof.p" >"$stage/proof.p"
check changed_superposition_context Unknown 'step=p91230_f0 rule=superposition verdict=UNKNOWN'
cp "$superpose/proof.p" "$stage/proof.p"
sed '/^tff(p99,/s/ = 1/ = 2/' "$superpose/input" >"$stage/input"
check changed_superposition_original Unknown 'step=p99 rule=file verdict=UNKNOWN'

prime=$fixtures/prime-divides-square
cp "$prime/"{input,proof.p} "$stage"
check prime_divides_square VerifiedGood 'step=tv27 rule=resolution verdict=VALID'
grep -Fq 'step=tv16 rule=arithmetic_lemma verdict=VALID' "$stage/prime_divides_square.log"
sed '/^tff(tv16,/s/~ \$less/$less/' "$prime/proof.p" >"$stage/proof.p"
check prime_wrong_square Unknown 'step=tv16 rule=arithmetic_lemma verdict=UNKNOWN'
sed '/^tff(tv4,/s/\$less(X2, 0) | //' "$prime/proof.p" >"$stage/proof.p"
check prime_missing_guard Unknown 'step=tv4 rule=clausify verdict=UNKNOWN'

# This fragment deliberately has no refutation. Require every source binding.
leaves=$fixtures/swc-leaves
cp "$leaves/"{input,proof.p} "$stage"
check swc_leaves Unknown 'step=f11 rule=theory_normalization verdict=VALID'
for id in f0 f5 f9 f12; do
  grep -Eq "step=$id rule=(file|theory_normalization) verdict=VALID" "$stage/swc_leaves.log"
done
sed '/^tff(f0,/s/\$product(2,/\$product(3,/' "$leaves/proof.p" > "$stage/proof.p"
check normalized_coefficient Unknown 'step=f0 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(f0,/s/formula_1)/formula_12)/' "$leaves/proof.p" > "$stage/proof.p"
check wrong_normalization_source Unknown 'step=f0 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(f11,/s/status(thm)/status(esa)/' "$leaves/proof.p" > "$stage/proof.p"
check wrong_normalization_status Unknown 'step=f11 rule=theory_normalization verdict=UNKNOWN'
sed '/^tff(f0,/s/inference(theory_normalization, .*\[\(file(.*)\)\])).$/\1)./' "$leaves/proof.p" > "$stage/proof.p"
check missing_normalization Unknown 'step=f0 rule=file verdict=UNKNOWN'
sed '/^tff(f5,/s/\$sum(X,-1)/$sum(X,1)/' "$leaves/proof.p" > "$stage/proof.p"
check wrong_difference_sign Unknown 'step=f5 rule=file verdict=UNKNOWN'
sed '/^tff(f9,/s/\$uminus(X)/X/' "$leaves/proof.p" > "$stage/proof.p"
check missing_unary_minus Unknown 'step=f9 rule=file verdict=UNKNOWN'
cp "$leaves/proof.p" "$stage/proof.p"
sed 's/\$sum(2,X)/$sum(3,X)/' "$leaves/input" > "$stage/input"
check altered_normalized_input Unknown 'step=f0 rule=theory_normalization verdict=UNKNOWN'
cp "$fixtures/partial-theory/"{input,proof.p} "$stage"
check partial_theory VerifiedGood 'step=p109 rule=theory_instantiation verdict=VALID'
for step in p100 p98 p97 p1514 p96 p109; do
  grep -Fq "step=$step rule=theory_instantiation verdict=VALID" "$stage/partial_theory.log"
done

partial_reject() {
  local name=$1 step=$2 mutation=$3
  sed "/^tff($step,/$mutation" "$fixtures/partial-theory/proof.p" >"$stage/proof.p"
  check "partial_$name" Unknown "step=$step rule=theory_instantiation verdict=UNKNOWN"
}
partial_reject threshold p100 's/v0(1,X0,X1)/v0(0,X0,X1)/'
partial_reject positive p98 's/v0(0,X0,X1)/v0(1,X0,X1)/'
partial_reject collapsed p97 's/u0(0,X0,X1)/u0(0,X0,X0)/'
partial_reject different_parameter p98 's/= X1)/= X0)/'
partial_reject coefficient p1514 's/\$product(2,/\$product(3,/'
partial_reject mismatched_witness p109 's/\$sum(1,-1)/\$sum(2,-1)/'
partial_reject wrong_parent p96 's/\[c14,/[p89,/'
partial_reject wrong_theory p100 's/theory(arithmetic)/theory(other)/'
partial_reject extra_status p100 's/status(thm)/status(thm),status(esa)/'
partial_reject wrong_sort p100 's/X1:\$int/X1:\$rat/'

cp "$fixtures/partial-theory/proof.p" "$stage/proof.p"
sed 's/g0 = 1/g0 = 2/' "$fixtures/partial-theory/input" >"$stage/input"
check partial_original Unknown 'step=f1 rule=file verdict=UNKNOWN'

cp "$fixtures/partial-two-guards/"{input,proof.p} "$stage"
check partial_double VerifiedGood 'step=partial rule=theory_instantiation verdict=VALID'
sed '/^tff(partial,/s/u(2,A,B)/u(1,A,B)/' "$fixtures/partial-two-guards/proof.p" >"$stage/proof.p"
check partial_failed_first_guard Unknown 'step=partial rule=theory_instantiation verdict=UNKNOWN'
for file in input proof.p; do
  sed 's/\$less(0,I)/$less(2,I)/' "$fixtures/partial-two-guards/$file" >"$stage/$file"
done
check partial_failed_second_guard Unknown 'step=partial rule=theory_instantiation verdict=UNKNOWN'
for file in input proof.p; do
  sed 's/\$less(0,I)/$less(0,J)/' "$fixtures/partial-two-guards/$file" >"$stage/$file"
done
check partial_nonground_guard Unknown 'step=partial rule=theory_instantiation verdict=UNKNOWN'
