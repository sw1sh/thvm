#!/usr/bin/env bash
# A higher-order existential discharged by two Church numerals. Both
# instances must use the same witnesses and the actual source definitions.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_TPTP_HOL=0 TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cat > "$stage/base.ax" <<'PROBLEM'
thf(one_t,type,one:($i>$i)>$i>$i).
thf(two_t,type,two:($i>$i)>$i>$i).
thf(unused_t,type,unused:($i>$i)>$i>$i).
thf(one_d,definition,one = (^ [F:$i>$i,A:$i] : (F @ A))).
thf(two_d,definition,two = (^ [F:$i>$i,A:$i] : (F @ (F @ A)))).
thf(unused_d,definition,unused = (^ [F:$i>$i,A:$i] : A)).
PROBLEM
cat > "$stage/goals" <<'PROBLEM'
thf(thm,conjecture,? [N:($i>$i)>$i>$i,M:($i>$i)>$i>$i] :
   ( (N = (^ [G:$i>$i,B:$i] : (G @ (G @ B))))
   & (! [G:$i>$i,B:$i] : ((M @ G @ B) = (G @ B))) ) ).
PROBLEM
echo "include('base.ax')." > "$stage/input"
cat "$stage/goals" >> "$stage/input"
check() {
  local data=$1 expected=$2
  for mode in native 1 0; do
    THVM_PROOFCHECK_STRICT=$mode timeout -k 2 14 "$checker" --check --szs "$stage/$data" > "$stage/check"
    grep -Eq "^% SZS status $expected " "$stage/check"
  done
}
prove() {
  timeout -k 2 12 "$solver" --proof --wall=3 "$stage/input" > "$stage/proof" 2> "$stage/log"
  grep -q '^% SZS status Theorem ' "$stage/proof"
  grep -q 'THF witness' "$stage/log"
  grep -Fq 'bind(N,$thf(two)),bind(M,$thf(one))' "$stage/proof"
  grep -q 'inference(beta_eta_simplification,' "$stage/proof"
  if grep -q 'unused' "$stage/proof"; then exit 1; fi
  check proof VerifiedGood
}
prove
for edit in 's/bind(N,$thf(two))/bind(N,$thf(one))/' \
            's/bind(M,$thf(one))/bind(M,$thf(two))/' \
            's/bind(N,/bind(U,/' 's/,two_d)/,one_d)/' \
            's/inference(instantiation,/inference(resolution,/' \
            '/inference(instantiation,/s/one @/two @/' \
            's/[$]false/[$]true/' '/inference(negated_conjecture,/d' \
            '/inference(beta_eta_simplification,/s/thwi/thwn/' ;do
  sed "$edit" "$stage/proof" > "$stage/bad"
  if cmp -s "$stage/bad" "$stage/proof"; then echo "unchanged $edit";exit 1;fi
  check bad Unknown
done
# The two bindings and the entire instance agree. The equation is false.
sed '/inference(instantiation,/ { s/two/swap/g;s/one/two/g;s/swap/one/g; }' "$stage/proof" > "$stage/bad"
grep -Fq 'bind(N,$thf(one)),bind(M,$thf(two))' "$stage/bad"
grep -Fq '((two @ G) @ B)' "$stage/bad"
check bad Unknown
cat "$stage/proof" > "$stage/bad"
echo 'thf(extra,plain,$false).' >> "$stage/bad"
check bad Unknown
cp "$stage/base.ax" "$stage/saved"
sed 's/F @ (F @ A)/F @ A/' "$stage/saved" > "$stage/base.ax"
check proof Unknown
cat "$stage/saved" "$stage/goals" > "$stage/input"
prove
THVM_TPTP_LANE=vamp-lrg timeout -k 2 10 "$solver" --proof --wall=1 "$stage/input" > "$stage/isolated" 2> "$stage/log"
if grep -q 'THF witness' "$stage/log"; then exit 1; fi
sed 's/M @ G @ B/N @ G @ B/' "$stage/goals" > "$stage/incompatible"
cat "$stage/saved" "$stage/incompatible" > "$stage/input"
timeout -k 2 10 "$solver" --proof --wall=1 "$stage/input" > "$stage/open" 2> "$stage/log"
if grep -q 'THF witness' "$stage/log" || grep -q '^% SZS status Theorem ' "$stage/open"; then exit 1; fi
# A function can match the identity extensionally after beta and eta.
cat > "$stage/input" <<'PROBLEM'
thf(ident_t,type,ident:$i>$i).
thf(ident_d,definition,ident = (^ [X:$i] : X)).
thf(c,conjecture,? [F:$i>$i] :
   ( (F = (^ [Y:$i] : Y)) & ((^ [X:$i] : (F @ X)) = F) )).
PROBLEM
timeout -k 2 12 "$solver" --proof --wall=3 "$stage/input" > "$stage/proof" 2> "$stage/log"
grep -Fq 'bind(F,$thf(ident))' "$stage/proof"
check proof VerifiedGood
# Self-referential definitions cannot serve as rewrite rules.
sed 's/ident = (\^ \[X:\$i\] : X)/ident = (^ [X:$i] : (ident @ X))/' "$stage/input" > "$stage/tmp"
mv "$stage/tmp" "$stage/input"
sed 's/(ident = (\^ \[X:\$i\] : X))/(ident = (^ [X:$i] : (ident @ X)))/' "$stage/proof" > "$stage/bad"
grep -Fq '(ident @ X)' "$stage/bad"
check bad Unknown
echo 'Higher-order witness search, exact replay and negative controls passed'
