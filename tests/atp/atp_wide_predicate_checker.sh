#!/usr/bin/env bash
set -euo pipefail
checker=${1:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  timeout 12 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -Eq "^% SZS status ($status) " "$tmp/$name.check"
  if [[ "$status" == VerifiedGood ]]; then
    grep -q ' skipped=0 ' "$tmp/$name.check"
  fi
}

# The first and last arguments must receive the same substitution.
for n in 16 17 61; do
  mid=$(awk -v n="$n" 'BEGIN {for (i=2;i<n;i++) printf ",c"}')
  for kind in resolve units; do
    suffix=' | p(X)'
    if [[ $kind == units ]]; then suffix=''; fi
    name="$kind$n"
    cat > "$tmp/$name.p" <<INPUT
cnf(left,axiom,w(X$mid,X)$suffix).
cnf(right,axiom,~w(a$mid,a)).
cnf(deny,axiom,~p(a)).
INPUT
    {
      echo "cnf(left,axiom,w(X$mid,X)$suffix,file('$name.p',left))."
      echo "cnf(right,axiom,~w(a$mid,a),file('$name.p',right))."
      if [[ $kind == units ]]; then
        echo 'cnf(done,plain,$false,inference(resolution,[status(thm)],[left,right])).'
      else
        echo "cnf(deny,axiom,~p(a),file('$name.p',deny))."
        echo 'cnf(derived,plain,p(a),inference(resolution,[status(thm)],[left,right])).'
        echo 'cnf(done,plain,$false,inference(resolution,[status(thm)],[derived,deny])).'
      fi
    } > "$tmp/$name.proof"
    check "$name" VerifiedGood
    if [[ $kind == resolve ]]; then
      sed 's/derived,plain,p(a)/derived,plain,p(b)/' "$tmp/$name.proof" > "$tmp/wrong$n.proof"
      check "wrong$n" 'Unknown|VerifiedBad'
    fi
    sed '/^cnf(right,/s/,a)/,b)/' "$tmp/$name.p" > "$tmp/changed"
    cp "$tmp/changed" "$tmp/$name.p"
    cp "$tmp/$name.proof" "$tmp/binding$name.proof"
    check "binding$name" 'Unknown|VerifiedBad'
    sed '/^cnf(right,/s/,a)/,b)/' "$tmp/$name.proof" > "$tmp/pivot$name.proof"
    check "pivot$name" 'Unknown|VerifiedBad'
    grep -q 'step=right .*verdict=VALID' "$tmp/pivot$name.check"
  done
done
# A wide transition uses more than half of the variable bank. Both
# directions must keep the variables of the second premise apart.
for n in 33 54 63 86 127; do
  vars=$(awk -v n="$n" 'BEGIN {for (i=1;i<n;i++) printf ",X%d",i}')
  mid=$(awk -v n="$n" 'BEGIN {for (i=1;i<n-1;i++) printf ",k"}')
  for order in rule,unit unit,rule; do
    name="split$n${order%,*}"
    cat > "$tmp/$name.p" <<INPUT
cnf(rule,axiom,~w(X0$vars) | emit(X$((n-1)),X0)).
cnf(unit,axiom,w(X0$mid,a)).
cnf(deny,axiom,~emit(a,b)).
INPUT
    cat > "$tmp/$name.proof" <<PROOF
cnf(rule,axiom,~w(X0$vars) | emit(X$((n-1)),X0),file('$name.p',rule)).
cnf(unit,axiom,w(X0$mid,a),file('$name.p',unit)).
cnf(deny,axiom,~emit(a,b),file('$name.p',deny)).
cnf(derived,plain,emit(a,X),inference(resolution,[status(thm)],[$order])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[derived,deny])).
PROOF
    check "$name" VerifiedGood
    sed '/^cnf(derived,/s/emit(a,X)/emit(X,X)/' "$tmp/$name.proof" > "$tmp/wrong$name.proof"
    check "wrong$name" 'Unknown|VerifiedBad'
  done
done
# Both parents carry wide predicates. The pivot fixes the very last
# argument of the surviving literal, even with disjoint variable banks.
for n in 86 128; do
  xs=$(awk -v n="$n" 'BEGIN {for (i=0;i<n-1;i++) printf "X%d,",i}')
  ys=$(awk -v n="$n" 'BEGIN {for (i=0;i<n-1;i++) printf "Y%d,",i}')
  cs=$(awk -v n="$n" 'BEGIN {for (i=0;i<n-1;i++) printf "c,"}')
  name="residue$n"
  cat > "$tmp/$name.p" <<INPUT
cnf(rule,axiom,~w(${xs}V) | emit(${xs}V)).
cnf(unit,axiom,w(${ys}a)).
cnf(deny,axiom,~emit(${cs}a)).
INPUT
  cat > "$tmp/$name.proof" <<PROOF
cnf(rule,axiom,~w(${xs}V) | emit(${xs}V),file('$name.p',rule)).
cnf(unit,axiom,w(${ys}a),file('$name.p',unit)).
cnf(deny,axiom,~emit(${cs}a),file('$name.p',deny)).
cnf(derived,plain,emit(${xs}a),inference(resolution,[status(thm)],[unit,rule])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[derived,deny])).
PROOF
  check "$name" VerifiedGood
  grep -q 'step=derived .*matched clausal resolvent' "$tmp/$name.check"
  sed '/^cnf(derived,/s/,a)/,V)/' "$tmp/$name.proof" > "$tmp/wrong$name.proof"
  check "wrong$name" 'Unknown|VerifiedBad'
done
# A branch that derives the empty clause still carries its split guards.
for n in 54 86; do
  xs=$(awk -v n="$n" 'BEGIN {for (i=0;i<n;i++) printf ",X%d",i}')
  name="guard$n"
  cat > "$tmp/$name.p" <<INPUT
cnf(left,axiom,w(a$xs) | ~g).
cnf(right,axiom,~w(a$xs) | ~g).
cnf(deny,axiom,g).
INPUT
  cat > "$tmp/$name.proof" <<PROOF
cnf(left,axiom,w(a$xs) | ~g,file('$name.p',left)).
cnf(right,axiom,~w(a$xs) | ~g,file('$name.p',right)).
cnf(deny,axiom,g,file('$name.p',deny)).
cnf(derived,plain,(\$false | ~g),inference(resolution,[status(thm)],[left,right])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[derived,deny])).
PROOF
  check "$name" VerifiedGood
  grep -q 'step=derived .*matched clausal resolvent' "$tmp/$name.check"
  sed '/^cnf(derived,/s/ | ~g//' "$tmp/$name.proof" > "$tmp/unguarded$name.proof"
  check "unguarded$name" 'Unknown|VerifiedBad'
  sed '/^cnf(derived,/s/ | ~g/ | g/' "$tmp/$name.proof" > "$tmp/negated$name.proof"
  check "negated$name" 'Unknown|VerifiedBad'
done
echo 'strict wide predicates: ok'
