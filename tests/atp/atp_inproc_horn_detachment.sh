#!/usr/bin/env bash
# The same proof search covers a two-premise Horn rule, facts and an
# arbitrary ground target. The output cites only the original predicates.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12

cat > "$tmp/pair" <<'END'
cnf(detach,axiom,(~holds(link(X,Y)) | ~holds(X) | holds(Y))).
cnf(fact,axiom,holds(a)).
cnf(first,axiom,holds(link(a,link(m(X),n(X))))).
cnf(second,axiom,holds(m(c))).
cnf(goal,negated_conjecture,~holds(n(c))).
END
cat > "$tmp/laws" <<'END'
cnf(axiom1,axiom,post(imp(j(X,X),X))).
cnf(axiom2,axiom,post(imp(X,j(Y,X)))).
cnf(axiom3,axiom,post(imp(j(X,Y),j(Y,X)))).
cnf(axiom4,axiom,post(imp(imp(X,Y),imp(j(Z,X),j(Z,Y))))).
cnf(rule,axiom,(valid(X) | ~post(X))).
cnf(detach,axiom,(valid(Y) | ~valid(X) | ~valid(imp(X,Y)))).
cnf(arrow,axiom,imp(X,Y)=j(n(X),Y)).
cnf(goal,negated_conjecture,~valid(imp(a,a))).
END
# A long intermediate term can be reached from both ends. If it is
# itself the needed implication, only a wider forward pass can use it.
long=k
for ((i = 0; i < 21; i++)); do long="s($long)"; done
cat > "$tmp/back" <<END
cnf(detach,axiom,(~holds(link(X,Y)) | ~holds(X) | holds(Y))).
cnf(fact,axiom,holds(a)).
cnf(first,axiom,holds(link(a,$long))).
cnf(second,axiom,holds(link($long,b))).
cnf(goal,negated_conjecture,~holds(b)).
END
cat > "$tmp/widen" <<END
cnf(detach,axiom,(~holds(link(X,Y)) | ~holds(X) | holds(Y))).
cnf(fact,axiom,holds(a)).
cnf(first,axiom,holds(link(a,link($long,b)))).
cnf(second,axiom,holds($long)).
cnf(goal,negated_conjecture,~holds(b)).
END
prove() {
  timeout -k 2 14 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
  grep -Eq '^tptp lane horn-detachment .* r=1$' "$tmp/log"
  grep -q 'inference(resolution,' "$tmp/out"
  if grep -Eq 'trivial_inequality_removal|[$]true' "$tmp/out";then exit 1;fi
  for x in 1 native;do
    THVM_PROOFCHECK_STRICT=$x timeout 17 "$checker" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check"
  done
}
reject() {
  timeout -k 2 12 "$solver" --proof --wall=2 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Satisfiable ' "$tmp/out"
  if grep -q '^% SZS output start Proof ' "$tmp/out";then exit 1;fi
}
for mode in 0 1;do
  export THVM_ATP_PROOF_SHORTEN=$mode
  cp "$tmp/pair" "$tmp/input"
  prove
  sed '/^cnf(dt/s/n(c)/n(other)/g' "$tmp/out" > "$tmp/edited"
  if cmp -s "$tmp/edited" "$tmp/out"; then exit 1; fi
  THVM_PROOFCHECK_STRICT=1 timeout 17 "$checker" --check --szs "$tmp/edited" > "$tmp/check"
  if grep -q '^% SZS status VerifiedGood ' "$tmp/check"; then exit 1; fi
  cp "$tmp/back" "$tmp/input"
  prove
  grep -q '^backward detachment: 2 applications' "$tmp/log"
  cp "$tmp/widen" "$tmp/input"
  prove
  grep -q 'deferred at 15$' "$tmp/log"
  grep -q 'deferred at 29$' "$tmp/log"
  cp "$tmp/laws" "$tmp/input"
  prove
  grep -q 'inference(rw,' "$tmp/out"
done

sed '1s/holds(Y)/holds(X)/' "$tmp/pair" > "$tmp/input"
reject
sed 's/holds(m(c))/holds(m(d))/' "$tmp/pair" > "$tmp/input"
reject
sed '/^cnf(first,/d' "$tmp/pair" > "$tmp/input"
reject
sed 's/holds(a)/holds(other)/' "$tmp/back" > "$tmp/input"
reject
here=$(cd "$(dirname "$0")" && pwd)
"${CC:-cc}" -std=c11 -O2 "$here/detachment_terms.c" -o "$tmp/terms"
"$tmp/terms" > "$tmp/all"
test "$(wc -l < "$tmp/all")" -eq 570
sed '/^cnf(goal,/d;s/j(/v(/g' "$tmp/laws" > "$tmp/basis"
index=0
while read -r valid goal; do
  index=$((index+1))
  export THVM_ATP_PROOF_SHORTEN="$((index % 2))"
  cp "$tmp/basis" "$tmp/input"
  printf 'cnf(goal,negated_conjecture,~valid(%s)).\n' "$goal" >> "$tmp/input"
  if [[ $valid == 1 ]]; then
    prove
  else
    reject
  fi
done < "$tmp/all"
echo 'Horn detachment and all 570 two-atom truth tables passed'
