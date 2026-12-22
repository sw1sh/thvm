#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1
cat >"$stage/input" <<'INPUT'
tff(sk7_type,type,sk7:$int).
tff(sk2_type,type,sk2:$int).
tff(f_type,type,f:$int>$int).
tff(p_type,type,p:$int>$o).
tff(nested,axiom,! [B:$int] : (~$less(f($sum(sk7,B)),sk7) | p(B))).
tff(number,axiom,f($sum(sk7,1))=0).
tff(sum,axiom,$sum(sk7,1)=sk2).
tff(bound,axiom,$less(sk7,sk2)).
tff(opposite,axiom,~$less(sk7,sk2)).
INPUT
cat >"$stage/good.tstp" <<'PROOF'
% SZS output start Proof for input
tff(schema,axiom,! [B:$int] : (~$less(f($sum(sk7,B)),sk7) | p(B)),file('input',nested)).
tff(inner,plain,! [T:$int,U:$int,V:$int,W:$int,Z:$int] : (~$less(U,Z) | f(V)!=U | $sum(W,T)!=V | sk7!=W | sk7!=Z | p(T)),inference(theory_flattening,[status(thm)],[schema,theory(arithmetic)])).
tff(outer,plain,! [A:$int,B:$int,C:$int,D:$int] : (~$less(A,B) | f($sum(C,D))!=A | sk7!=C | sk7!=B | p(D)),inference(gaussian_variable_elimination,[status(thm)],[inner,theory(arithmetic)])).
tff(num,axiom,f($sum(sk7,1))=0,file('input',number)).
tff(num_flat,plain,! [X:$int,Y:$int] : (f(X)=0 | $sum(Y,1)!=X | sk7!=Y),inference(theory_flattening,[status(thm)],[num,theory(arithmetic)])).
tff(add,axiom,$sum(sk7,1)=sk2,file('input',sum)).
tff(add_flat,plain,! [X:$int,Y:$int] : ($sum(X,1)=Y | sk7!=X | sk2!=Y),inference(theory_flattening,[status(thm)],[add,theory(arithmetic)])).
tff(left,axiom,$less(sk7,sk2),file('input',bound)).
tff(right,axiom,~$less(sk7,sk2),file('input',opposite)).
tff(flat,plain,! [X:$int,Y:$int] : ($less(X,Y) | sk7!=X | sk2!=Y),inference(theory_flattening,[status(thm)],[left,theory(arithmetic)])).
tff(first,plain,! [Z:$int] : ($less(sk7,Z) | sk2!=Z),inference(gaussian_variable_elimination,[status(thm)],[flat,theory(arithmetic)])).
tff(last,plain,$less(sk7,sk2),inference(gaussian_variable_elimination,[status(thm)],[first,theory(arithmetic)])).
tff(close,plain,$false,inference(resolution,[status(thm)],[last,right])).
% SZS output end Proof for input
PROOF

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.tstp" >"$stage/$name.log" 2>&1
  grep -q "^% SZS status $status " "$stage/$name.log"
}
reject() {
  sed "$2" "$stage/good.tstp" >"$stage/$1.tstp"
  ! cmp -s "$stage/good.tstp" "$stage/$1.tstp"
  check "$1" Unknown
}

check good VerifiedGood
grep -q 'typed step=inner rule=theory_flattening verdict=VALID' "$stage/good.log"
grep -q 'typed step=outer rule=gaussian_variable_elimination verdict=VALID' "$stage/good.log"
grep -q 'typed step=last rule=gaussian_variable_elimination verdict=VALID' "$stage/good.log"
sed '/^tff(first,/s/\$less(sk7,Z) | sk2!=Z/$less(Z,sk2) | sk7!=Z/' "$stage/good.tstp" >"$stage/reverse.tstp"
check reverse VerifiedGood

reject sign '/^tff(inner,/s/~\$less/$less/'
reject order '/^tff(inner,/s/sk7!=W | sk7!=Z/sk7!=Z | sk7!=W/'
reject reused '/^tff(inner,/s/\$less(U,Z)/$less(U,U)/'
reject shared '/^tff(inner,/s/,Z:\$int//; /^tff(inner,/s/\$less(U,Z)/$less(U,W)/; /^tff(inner,/s/ | sk7!=Z//'
reject cycle '/^tff(inner,/s/f(V)!=U/f(U)!=U/'
reject capture '/^tff(inner,/s/p(T)/p(W)/'
reject side '/^tff(inner,/s/ | p(T)//'
reject altered_substitution '/^tff(outer,/s/\$sum(C,D)/$sum(C,C)/'
reject altered_scope '/^tff(outer,/s/p(D)/p(C)/'
reject dropped_guard '/^tff(outer,/s/ | sk7!=C//'
reject numeric_endpoint '/^tff(num_flat,/s/f(X)=0/f(X)=1/'
reject numeral_guard '/^tff(add_flat,/s/\$sum(X,1)=Y/$sum(X,X)=Y/'
reject guard_sign '/^tff(flat,/s/sk7!=X/sk7=X/'
reject wrong_value '/^tff(flat,/s/sk7!=X/sk2!=X/'
reject unused '/^tff(flat,/s/X:\$int,/X:$int,W:$int,/'
reject sort '/^tff(flat,/s/Y:\$int/Y:$real/'
reject wrong_parent '/^tff(flat,/s/left,theory/right,theory/'
reject extra_parent '/^tff(flat,/s/left,theory/left,right,theory/'
reject no_theory '/^tff(flat,/s/,theory(arithmetic)//'
reject status '/^tff(flat,/s/status(thm)/status(esa)/'
reject role '/^tff(flat,/s/flat,plain/flat,axiom/'
reject rule '/^tff(flat,/s/theory_flattening/theory_flatten/'
reject first_witness '/^tff(first,/s/\$less(sk7,Z)/$less(sk2,Z)/'
reject first_guard '/^tff(first,/s/sk2!=Z/sk7!=Z/'
reject first_theory '/^tff(first,/s/theory(arithmetic)/theory(equality)/'
reject last_witness '/^tff(last,/s/sk7,sk2/sk7,sk7/'
sed 's/bound,axiom,\$less(sk7,sk2)/bound,axiom,$less(sk2,sk7)/' "$stage/input" >"$stage/other"
mv "$stage/other" "$stage/input"
cp "$stage/good.tstp" "$stage/original.tstp"
check original Unknown
echo 'native typed theory flattening and elimination passed'
