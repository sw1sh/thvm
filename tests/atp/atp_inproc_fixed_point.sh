#!/usr/bin/env bash
# The application laws and the ban on a fixed point suffice by themselves.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

cat > "$tmp/laws" <<'END'
fof(ident,axiom,! [A,X] : op(u(A),X)=X).
fof(subst,axiom,! [A,X,Y,Z] : op(op(op(s(A),X),Y),Z)=op(op(X,Z),op(Y,Z))).
fof(comp,axiom,! [A,X,Y,Z] : op(op(op(b(A),X),Y),Z)=op(X,op(Y,Z))).
fof(goal,conjecture,unrelated(c)).
END
for i in {1..100}; do
  echo "fof(irrelevant$i,axiom,p$i(c) | q$i(c))."
done >> "$tmp/laws"
cat > "$tmp/negative" <<'END'
fof(left,axiom,! [X] : (~q(op(g,X)) | ~q(X))).
fof(right,axiom,! [Y] : (q(Y) | q(op(g,Y)))).
END
cat > "$tmp/diseq" <<'END'
fof(free,axiom,! [X,Y,A] : X != op(op(cons(A),Y),X)).
END

prove() {
  timeout -k 2 17 "$solver" --proof --wall=7 "$tmp/input" > "$tmp/proof" 2> "$tmp/log"
  grep -q '^% SZS status Theorem ' "$tmp/proof"
  grep -Eq '^tptp lane fixed-point .* r=1$' "$tmp/log"
  if grep -q 'irrelevant' "$tmp/proof"; then exit 1; fi
  timeout -k 2 15 "$checker" --check --szs "$tmp/proof" > "$tmp/replay"
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
}
cat "$tmp/laws" "$tmp/negative" > "$tmp/input"
prove
sed 's/op(/call(/g;s/q(/atom(/g;s/ident/eval/g' "$tmp/laws" "$tmp/negative" > "$tmp/input"
prove
sed -e 's/op(u(A),X)=X/X=op(u(A),X)/' "$tmp/laws" "$tmp/diseq" > "$tmp/input"
prove
sed '/^fof(ident,/d' "$tmp/laws" "$tmp/negative" > "$tmp/input"
echo 'fof(const,axiom,! [A,X,Y] : X=op(op(k(A),X),Y)).' >> "$tmp/input"
prove
# Either changing just one guard's operator or sharing an extra
# parameter with its argument defeats the proposed substitution.
sed '/^fof(left,/s/op(g,X)/op(d,X)/' "$tmp/laws" "$tmp/negative" > "$tmp/input"
timeout -k 2 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/model" 2> "$tmp/log" || :
if grep -q '^tptp lane fixed-point .* r=1' "$tmp/log"; then exit 1; fi
sed '/^fof(right,/s/op(g,Y)/op(h(Y),Y)/; /^fof(left,/s/op(g,X)/op(h(b),X)/' "$tmp/laws" "$tmp/negative" > "$tmp/input"
timeout -k 2 15 "$solver" --proof --wall=3 "$tmp/input" > "$tmp/model" 2> "$tmp/log" || :
if grep -q '^tptp lane fixed-point .* r=1' "$tmp/log"; then exit 1; fi
for i in left right; do
  sed "/^fof($i,/d" "$tmp/laws" "$tmp/negative" > "$tmp/input"
  timeout -k 2 15 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/model" 2> "$tmp/log"
  grep -q '^% SZS status CounterSatisfiable ' "$tmp/model"
  if grep -q '^tptp lane fixed-point .* r=1' "$tmp/log"; then exit 1; fi
done
echo 'Fixed points checked with primitive and derived identity, both polarities and renaming'
