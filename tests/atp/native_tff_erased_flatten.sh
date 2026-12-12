#!/usr/bin/env bash
# Replay two clauses of SWW609_2 through flattening and guard elimination.
# Keep their original names on the last steps so the refutation uses both.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/sww609
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
cp "$fixture/input" "$stage/input"
cat >"$stage/ground" <<'STEPS'
cnf(flat, plain, ~int_less(X,Y) | sk1 != X | sk2 != Y, inference(theory_flattening, [status(thm)], [ground, theory(arithmetic)])).
cnf(norm, plain, int_less(int_0,int_sum(int_sum(U,int_1),int_neg(V))) | sk1 != U | sk2 != V, inference(inequality_normalization, [status(thm)], [flat, theory(arithmetic)])).
cnf(first, plain, ~int_less(sk1,Z) | sk2 != Z, inference(gaussian_variable_elimination, [status(thm)], [flat, theory(arithmetic)])).
cnf(c31, plain, ~int_less(sk1,sk2), inference(gaussian_variable_elimination, [status(thm)], [first, theory(arithmetic)])).
STEPS
cat >"$stage/nested" <<'STEPS'
cnf(inner, plain, T = int_0 | ~int_less(U,V) | abs1(S) != U | abs1(W) != V | int_product(Z,T) != W | div1(S,T) != Z, inference(theory_flattening, [status(thm)], [nested, theory(arithmetic)])).
cnf(expand, plain, B = int_0 | ~int_less(C,D) | abs1(A) != C | abs1(int_product(E,B)) != D | div1(A,B) != E, inference(gaussian_variable_elimination, [status(thm)], [inner, theory(arithmetic)])).
cnf(divide, plain, B = int_0 | ~int_less(C,D) | abs1(A) != C | abs1(int_product(div1(A,B),B)) != D, inference(gaussian_variable_elimination, [status(thm)], [expand, theory(arithmetic)])).
cnf(left, plain, B = int_0 | ~int_less(abs1(A),D) | abs1(int_product(div1(A,B),B)) != D, inference(gaussian_variable_elimination, [status(thm)], [divide, theory(arithmetic)])).
cnf(c16, plain, X1 = int_0 | ~int_less(abs1(X0),abs1(int_product(div1(X0,X1),X1))), inference(gaussian_variable_elimination, [status(thm)], [left, theory(arithmetic)])).
STEPS
sed -e '/^cnf(c31,/s/c31,/ground,/' -e "/^cnf(ground,/r $stage/ground" \
    -e '/^cnf(c16,/s/c16,/nested,/' -e "/^cnf(nested,/r $stage/nested" \
    "$fixture/proof.p" > "$stage/good.p"

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log" >&2
    return 1
  fi
}
reject() {
  local name=$1 step=$2 edit=$3
  sed -e "/^cnf($step,/!b" -e "$edit" "$stage/good.p" >"$stage/$name.p"
  if cmp -s "$stage/good.p" "$stage/$name.p"; then
    echo "Missing mutation $name" >&2
    return 1
  fi
  check "$name" Unknown
  if [ -n "${4:-}" ]; then
    grep -Eq "erased TFF step=$step rule=.*verdict=UNKNOWN" "$stage/$name.log"
  fi
}

check good VerifiedGood
grep -Fq 'erased TFF verified: 167 records' "$stage/good.log"
test "$(grep -c 'rule=theory_flattening verdict=VALID' "$stage/good.log")" = 2
test "$(grep -c 'rule=gaussian_variable_elimination verdict=VALID' "$stage/good.log")" = 6
grep -Fq 'step=norm rule=inequality_normalization verdict=VALID' "$stage/good.log"
sed '/^cnf(first,/s/int_less(sk1,Z) | sk2 != Z/int_less(Z,sk2) | sk1 != Z/' "$stage/good.p" >"$stage/reverse.p"
check reverse VerifiedGood
reject sign flat 's/~int_less/int_less/' local
reject value flat 's/sk1 != X/sk2 != X/' local
reject missing flat 's/ | sk2 != Y//' local
reject extra flat 's/sk2 != Y/sk2 != Y | sk2 != Z/' local
reject order flat 's/sk1 != X | sk2 != Y/sk2 != Y | sk1 != X/' local
reject orientation flat 's/sk1 != X/X != sk1/' local
reject shared flat 's/int_less(X,Y)/int_less(X,X)/' local
reject partial flat 's/int_less(X,Y)/int_less(X,sk2)/;s/ | sk2 != Y//' local
reject wrong_parent flat 's/ground, theory/c27, theory/' local
reject bad_status flat 's/status(thm)/status(esa)/'
reject bad_rule flat 's/theory_flattening/theory_flattener/'
reject no_theory flat 's/, theory(arithmetic)//'
reject extra_parent flat 's/ground, theory/ground, c27, theory/'
reject bad_role flat 's/flat, plain/flat, axiom/'
reject bad_normalization norm 's/int_neg(V)/int_neg(U)/' local
reject cycle inner 's/abs1(W)/abs1(V)/' local
reject capture inner 's/abs1(S)/abs1(W)/;s/div1(S,T)/div1(W,T)/' local
reject alias inner 's/abs1(S)/abs1(T)/;s/div1(S,T)/div1(T,T)/' local
reject split_var inner 's/div1(S,T)/div1(X,T)/' local
reject drop_side inner 's/T = int_0 | //' local
reject nested_guard inner 's/int_product(Z,T)/int_product(T,Z)/' local
reject wrong_pivot first 's/int_less(sk1,Z)/int_less(sk2,Z)/' local
reject wrong_guard first 's/sk2 != Z/sk1 != Z/' local
reject wrong_theory first 's/theory(arithmetic)/theory(equality)/'
reject altered_subst expand 's/int_product(E,B)/int_product(B,E)/' local
reject altered_side expand 's/B = int_0/A = int_0/' local
reject dropped_guard expand 's/ | div1(A,B) != E//' local
reject two_steps c31 's/first, theory/flat, theory/' local
reject final_witness c16 's/div1(X0,X1)/div1(X1,X0)/' local
echo 'SWW609_2 erased theory flattening and elimination replay passed'
