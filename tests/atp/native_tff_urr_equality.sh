#!/usr/bin/env bash
# CSR311_1 f185/f186 and ITP331_1 f2152/f2591, specialized to $int.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log" 2>&1
  if ! grep -Fxq "% SZS status $status for $name.p" "$stage/$name.log"; then
    tail -10 "$stage/$name.log"
    return 1
  fi
}
change() {
  local name=$1 status=$2 edit=$3
  sed "$edit" "$stage/original.p" > "$stage/$name.p"
  if cmp -s "$stage/original.p" "$stage/$name.p"; then
    echo "Missing proof mutation $name" >&2
    return 1
  fi
  check "$name" "$status"
}
cat > "$stage/input" <<'INPUT'
tff(aa,type,a:$int).
tff(bb,type,b:$int).
tff(ff,type,f:$int>$int).
tff(kk,type,k:($int*$int)>$int).
tff(rr,type,r:($int*$int)>$o).
tff(ee,axiom,![F:$int,E:$int] : (f(k(F,E))=F | ~r(E,F))).
tff(nn,axiom,![Y:$int] : a!=f(Y)).
tff(rr0,axiom,r(b,a)).
INPUT
cat > "$stage/original.p" <<'PROOF'
% SZS output start Proof for input
tff(schema,axiom,![F:$int,E:$int] : (f(k(F,E))=F | ~r(E,F)),file('input',ee)).
tff(unit,axiom,![Y:$int] : a!=f(Y),file('input',nn)).
tff(result,plain,![E:$int] : ~r(E,a),inference(resolution,[status(thm)],[schema,unit])).
tff(hit,axiom,r(b,a),file('input',rr0)).
tff(done,plain,$false,inference(resolution,[status(thm)],[result,hit])).
% SZS output end Proof for input
PROOF
check original VerifiedGood
grep -Fq 'typed step=result rule=resolution verdict=VALID' "$stage/original.log"
change parents VerifiedGood 's/\[schema,unit\]/[unit,schema]/'
change alpha VerifiedGood '/^tff(result,/s/E/T/g'
change sign Unknown '/^tff(result,/s/~r/r/'
change captured Unknown '/^tff(result,/s/r(E,a)/r(E,E)/'
change reordered Unknown '/^tff(result,/s/r(E,a)/r(a,E)/'
change dropped Unknown '/^tff(result,/s/~r(E,a)/$false/'
change extra Unknown '/^tff(result,/s/~r(E,a)/(~r(E,a) | r(E,b))/'
change wrong_parent Unknown 's/\[schema,unit\]/[schema,schema]/'
change unknown_rule Unknown '/^tff(result,/s/resolution/fake_resolution/'
change wrong_status Unknown '/^tff(result,/s/status(thm)/status(esa)/'
sed 's/a!=f(Y)/a!=f(f(Y))/' "$stage/input" > "$stage/wrong"
mv "$stage/wrong" "$stage/input"
change wrong_inner Unknown 's/a!=f(Y)/a!=f(f(Y))/'
sed 's/a!=f(f(Y))/f(Y)!=a/' "$stage/input" > "$stage/direct"
mv "$stage/direct" "$stage/input"
change forward VerifiedGood 's/a!=f(Y)/f(Y)!=a/'

cat > "$stage/input" <<'INPUT'
tff(aa,type,a:$int).
tff(bb,type,b:$int).
tff(ff,type,f:$int>$int).
tff(pp,type,p:($int*$int)>$o).
tff(qq,type,q:($int*$int)>$o).
tff(ee,axiom,![X:$int,Y:$int] : (~p(X,Y) | f(X)=Y | q(X,Y))).
tff(nn,axiom,a!=f(b)).
tff(pp0,axiom,p(b,a)).
tff(qq0,axiom,~q(b,a)).
INPUT
cat > "$stage/original.p" <<'PROOF'
% SZS output start Proof for input
tff(schema,axiom,![X:$int,Y:$int] : (~p(X,Y) | f(X)=Y | q(X,Y)),file('input',ee)).
tff(unit,axiom,a!=f(b),file('input',nn)).
tff(result,plain,(~p(b,a) | q(b,a)),inference(resolution,[status(thm)],[schema,unit])).
tff(here,axiom,p(b,a),file('input',pp0)).
tff(next,plain,q(b,a),inference(resolution,[status(thm)],[result,here])).
tff(no,axiom,~q(b,a),file('input',qq0)).
tff(done,plain,$false,inference(resolution,[status(thm)],[next,no])).
% SZS output end Proof for input
PROOF
check original VerifiedGood
grep -Fq 'typed step=result rule=resolution verdict=VALID' "$stage/original.log"
change missing_guard Unknown '/^tff(result,/s/~p(b,a) | //'
change wrong_guard Unknown '/^tff(result,/s/p(b,a)/p(a,b)/'
change split_subst Unknown '/^tff(result,/s/q(b,a)/q(b,b)/'
cp "$stage/original.p" "$stage/changed.p"
sed 's/a!=f(b)/a!=f(a)/' "$stage/input" > "$stage/changed"
mv "$stage/changed" "$stage/input"
check changed Unknown
