#!/usr/bin/env bash
# Strict proof-only replay. Optional second argument is a retained check directory.
# LAT239-1 also needs TPTP set to the corpus with the LAT001 includes.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
captures=${2:-}
if [[ -n $captures ]]; then captures=$(cd "$captures" && pwd); fi
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cd "$scratch"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1
check() {
  local name=$1 status=$2
  timeout 25 "$checker" --check --szs "$name.p" > "$name.log" 2>&1
  grep -Eq "^% SZS status ($status) " "$name.log" || { tail -15 "$name.log" >&2; exit 1; }
}
positive() {
  check proof VerifiedGood
  grep -Fq 'why=checked completion extension' proof.log
  if [[ $# -eq 2 ]]; then
    grep -Fq "loaded steps=$1 skipped=0 nprob=$2" proof.log
    [[ $(grep -c 'verdict=VALID' proof.log) == "$1" ]]
  fi
}
reject() {
  sed "$2" proof.p > "$1.p"
  if cmp -s proof.p "$1.p"; then echo "$1 edit missed" >&2; exit 1; fi
  check "$1" 'Unknown|VerifiedBad'
}
fresh() {
  cp input unchanged
  echo "cnf(unused,axiom,$1 = unused)." >> input
  check proof 'Unknown|VerifiedBad'
  mv unchanged input
}
cat > input <<'EOF'
cnf(excludes,negated_conjecture,f(X) != a).
cnf(witness,axiom,f(a) = a).
EOF
cat > proof.p <<'EOF'
% SZS output start Proof for input
cnf(n,negated_conjecture,f(X) != a,file('input',excludes)).
fof(nn,plain,! [X] : (f(X) != a),inference(nnf_transformation,[status(thm)],[n])).
cnf(nc,plain,f(V) != a,inference(cnf_transformation,[status(esa)],[nn])).
cnf(encoded,plain,eq(f(W),a) = efalse,inference(equality_encoding,[status(esa)],[nc])).
cnf(w,axiom,f(a) = a,file('input',witness)).
cnf(inst,plain,efalse = eq(a,a),inference(cp,[status(thm)],[encoded,w])).
cnf(refl,plain,eq(Y,Y) = etrue,introduced(definition)).
cnf(both,plain,efalse = etrue,inference(rw,[status(thm)],[inst,refl])).
cnf(goal,negated_conjecture,etrue != efalse,introduced(definition)).
cnf(triv,plain,etrue != etrue,inference(rw,[status(thm)],[goal,both])).
cnf(done,plain,$false,inference(trivial_inequality_removal,[status(thm)],[triv])).
% SZS output end Proof for input
EOF
positive 11 2
reject alias '/^cnf(refl,/s/eq(Y,Y)/eq(Y,Z)/'
reject false_goal '/^cnf(goal,/s/etrue != efalse/efalse != efalse/'
reject wrong_role '/^cnf(goal,/s/negated_conjecture/axiom/'
reject wrong_body '/^cnf(encoded,/s/f(W)/f(a)/'
reject wrong_parent '/^cnf(encoded,/s/\[nc\]/[w]/'
reject wrong_rule '/^cnf(encoded,/s/equality_encoding/other/'
reject wrong_status '/^cnf(encoded,/s/status(esa)/status(thm)/'
reject extra_info '/^cnf(encoded,/s/status(esa)/status(esa),status(esa)/'
reject extra_decl '/^cnf(refl,/s/introduced(definition)/introduced(definition,[])/'
reject duplicate '/^cnf(refl,/p'
reject no_refl '/^cnf(refl,/d'
reject wrong_arity '/^cnf(refl,/s/eq(Y,Y)/eq(Y,Y,Y)/'
fresh 'eq(a,a)'
fresh 'etrue'
fresh 'efalse'
cp input unchanged
sed 's/f(X) != a/f(X) != b/' unchanged > input
check proof 'Unknown|VerifiedBad'
mv unchanged input

if [[ -n $captures ]]; then
  for case_id in COL024-1 COL025-1 COL052-1; do
    cp "$captures/$case_id/"{proof.p,input} .
    case $case_id in
      COL024-1) positive 29 4 ;;
      COL025-1) positive 29 3 ;;
      COL052-1) positive 37 4 ;;
    esac
    reject var 's/eq(X1,X1) = etrue/eq(X1,X2) = etrue/'
    reject claim 's/etrue != efalse, introduced/etrue != etrue, introduced/'
    reject target '/= efalse, inference(equality_encoding/s/X1))/X2))/'
  done
fi

cat > input <<'EOF'
cnf(horn,axiom,(a != b | f(X) != d | h(X) = g(X))).
cnf(first,axiom,a = b).
cnf(second,axiom,f(c) = d).
cnf(goal,negated_conjecture,h(c) != g(c)).
EOF
cat > proof.p <<'EOF'
% SZS output start Proof for input
cnf(h,axiom,(a != b | f(X) != d | h(X) = g(X)),file('input',horn)).
fof(hn,plain,! [Y] : ((a != b | f(Y) != d) | h(Y) = g(Y)),inference(nnf_transformation,[status(thm)],[h])).
cnf(hc,plain,(a != b | f(Z) != d | h(Z) = g(Z)),inference(cnf_transformation,[status(esa)],[hn])).
cnf(encoded,plain,ifeq(a,b,ifeq(f(V),d,h(V),g(V)),g(V)) = g(V),inference(equality_encoding,[status(esa)],[hc])).
cnf(one,axiom,a = b,file('input',first)).
cnf(two,axiom,f(c) = d,file('input',second)).
cnf(helper,plain,ifeq(P,P,Q,R) = Q,introduced(definition)).
cnf(before,plain,ifeq(b,b,ifeq(f(V),d,h(V),g(V)),g(V)) = g(V),inference(rw,[status(thm)],[encoded,one])).
cnf(after,plain,ifeq(f(V),d,h(V),g(V)) = g(V),inference(rw,[status(thm)],[before,helper])).
cnf(inst,plain,g(c) = ifeq(d,d,h(c),g(c)),inference(cp,[status(thm)],[after,two])).
cnf(end_eq,plain,g(c) = h(c),inference(rw,[status(thm)],[inst,helper])).
cnf(goal,negated_conjecture,h(c) != g(c),file('input',goal)).
cnf(triv,plain,h(c) != h(c),inference(rw,[status(thm)],[goal,end_eq])).
cnf(done,plain,$false,inference(trivial_inequality_removal,[status(thm)],[triv])).
% SZS output end Proof for input
EOF
positive 14 4
reject bad_test '/^cnf(helper,/s/ifeq(P,P,Q,R)/ifeq(P,S,Q,R)/'
reject bad_return '/^cnf(helper,/s/ = Q/ = R/'
reject bad_drop '/^cnf(encoded,/s/ifeq(a,b,ifeq(f(V),d,h(V),g(V)),g(V))/ifeq(f(V),d,h(V),g(V))/'
reject bad_then '/^cnf(encoded,/s/h(V)/h(W)/'
reject bad_else '/^cnf(encoded,/s/h(V),g(V)/h(V),g(W)/'
reject bad_outer '/^cnf(encoded,/s/)),g(V))/)),g(W))/'
reject bad_order '/^cnf(encoded,/s/a,b/b,a/'
reject bad_cite '/^cnf(encoded,/s/\[hc\]/[h]/'
fresh 'ifeq(a,b,a,b)'

if [[ -n $captures ]]; then
  cp "$captures/LAT239-1/"{proof.p,input} .
  positive 172 14
  reject dropped_col '/^cnf(t12,/s/ifeq(meet(X1,X2),zero,ifeq(join(X1,X2),one,complement(X1),X2),X2)/ifeq(meet(X1,X2),zero,complement(X1),X2)/'
  reject bad_else '/^cnf(t12,/s/complement(X1),X2/complement(X1),X1/'
  reject bad_ite '/^cnf(t5,/s/ = X2/ = X3/'
  reject bad_copy '/^cnf(t61,/s/join(sF0,b)/join(sF0,a)/'
fi
