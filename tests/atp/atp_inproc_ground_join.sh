#!/usr/bin/env bash
# One grounded equation can close many disjoint differences in a clause.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
prove() {
  timeout 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
  grep -q '^tptp lane ground-join ' "$tmp/log"
  test "$(grep -c 'inference(instantiate,' "$tmp/out")" = "$1"
  grep -q 'inference(consequence,' "$tmp/out"
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check" || { tail -7 "$tmp/check"; exit 1; }
  done
}
reject() {
  local profile=1
  THVM_PROOFCHECK_STRICT=$profile timeout 14 "$cli" --check --szs "$tmp/edited" > "$tmp/check"
  if grep -q '^% SZS status VerifiedGood ' "$tmp/check"; then
    echo "accepted an invalid proof"
    exit 1
  fi
}
cat > "$tmp/input" <<'PROBLEM'
cnf(sw,axiom,f(X,Y)=g(Y,X)).
cnf(erase,axiom,h(X)=X).
cnf(side,axiom, (p(X) | q(X))).
cnf(goal,negated_conjecture,t(f(a,b),g(d,c),s(h(d),f(a,b))) != t(g(b,a),f(c,d),s(d,g(b,a)))).
PROBLEM
prove 3
sed -E '/inference\(instantiate,/s/f\(a,b\)/f(b,b)/g' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed -E '/inference\(consequence,/s/,dt2,/,dt1,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed 's/s(d,g(b,a))/s(d,g(a,b))/' "$tmp/input" > "$tmp/mutated"
mv "$tmp/mutated" "$tmp/input"
timeout 14 "$solver" --proof --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log" || :
if grep -q '^% SZS status Unsatisfiable ' "$tmp/out"; then
  exit 1
fi

# A goal larger than the fixed CNF serialization buffer. Preserve the
# original file leaf, certify the common rewrite once and check it again
# with the hypothesis removed.
awk 'BEGIN {
  print "cnf(sw,axiom,f(X,Y)=g(Y,X))."
  print "cnf(side,axiom,(p(X)|q(X)))."
  a="f(a,b)"; b="g(b,a)"
  for(i=0;i<8;i++){a="combine("a","a","a")"; b="combine("b","b","b")"}
  print "cnf(goal,negated_conjecture,pair("a","a")!=pair("b","b"))."
}' > "$tmp/input"
test "$(wc -c < "$tmp/input")" -gt 262144
prove 1
cp "$tmp/out" "$tmp/edited"
sed '1d' "$tmp/input" > "$tmp/mutated"
mv "$tmp/mutated" "$tmp/input"
reject
# Each parent has the same repeated argument internally. The arguments
# of the two parents only become equal after the child joins.
awk 'BEGIN {
  print "cnf(base,axiom,f(X,Y)=g(Y,X))."
  print "cnf(level,axiom,pack(I,X,X,X)=unpack(X,X,X,I))."
  print "cnf(side,axiom,(p(gj0)|q(X)))."
  a="f(a,b)"; b="g(b,a)"
  for(i=1;i<=9;i++){a="pack(k"i","a","a","a")"; b="unpack("b","b","b",k"i")"}
  print "cnf(goal,negated_conjecture,"a"!="b")."
}' > "$tmp/input"
prove 10
grep -q 'introduced(definition' "$tmp/out"
if grep -q '^cnf(ga[0-9]*,axiom,gj0 =' "$tmp/out"; then exit 1; fi
sed '/^cnf(ga0,/s/pack(k1,/pack(k2,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject
sed '/^cnf(gj_end,/s/,ga0,/,ga1,/' "$tmp/out" > "$tmp/edited"
! cmp -s "$tmp/edited" "$tmp/out"
reject

# Distinct variables in a right side are allowed. A repeated variable
# cannot be given two values in an attempt to match either side.
cat > "$tmp/input" <<'PROBLEM'
cnf(base,axiom,f(X,Y)=g(Y,X)).
cnf(pair,axiom,src(I,X,X)=dst(X,X,I)).
cnf(side,axiom,(p(gj0)|q(X))).
cnf(goal,negated_conjecture,src(k,f(a,b),f(a,b))!=dst(g(b,a),g(b,c),k)).
PROBLEM
timeout 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Satisfiable ' "$tmp/out"
if grep -Eq '^tptp lane ground-join .* r=1' "$tmp/log"; then exit 1; fi
echo 'Disjoint and nested ground rewrites, shared definitions and mutations passed'
