#!/usr/bin/env bash
# The large-input allowance is for strict erased certificates only.
set -euo pipefail
checker=$1
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13
mkdir "$stage/Axioms"
check() {
  local key=$1 answer=$2
  timeout 18 "$checker" --check --szs "$stage/proof.p" > "$stage/$key.check" 2>&1
  grep -Fxq "% SZS status $answer for proof.p" "$stage/$key.check" || { tail -7 "$stage/$key.check"; exit 1; }
  if [[ "$answer" == VerifiedGood ]]; then
    grep -Fq 'erased TFF verified: 8 records' "$stage/$key.check"
  fi
}
cat > "$stage/base" <<'INPUT'
tff(sort,type,s:$tType).
tff(x_t,type,x:s).
tff(y_t,type,y:s).
tff(p_t,type,p:s>$o).
tff(seed,axiom,p(x)).
INPUT
cat > "$stage/input" <<'INPUT'
include('Axioms/export.ax').
tff(goal,conjecture,p(x)).
INPUT
cat > "$stage/proof.p" <<'PROOF'
% SZS output start Proof for input
fof(a,axiom,p(x),file('input',seed)).
fof(an,plain,p(x),inference(nnf_transformation,[status(thm)],[a])).
cnf(ac,plain,p(x),inference(cnf_transformation,[status(esa)],[an])).
fof(b,conjecture,p(x),file('input',goal)).
fof(bn,negated_conjecture,~p(x),inference(negated_conjecture,[status(cth)],[b])).
fof(bnn,plain,~p(x),inference(nnf_transformation,[status(thm)],[bn])).
cnf(bc,plain,~p(x),inference(cnf_transformation,[status(esa)],[bnn])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[ac,bc])).
% SZS output end Proof for input
PROOF
src="$stage/Axioms/export.ax"
cp "$stage/base" "$src"
awk 'BEGIN { for (i=0;i<2200;i++) print "tff(extra" i ",axiom,![X:s] : (p(X) => p(X)))." }' >> "$src"
check tf0 VerifiedGood
grep -Fq 'erased TFF checked inputs=2206' "$stage/tf0.check"
cp "$src" "$stage/original"
sed '/tff(seed,/s/p(x)/p(y)/' "$stage/original" > "$src"
check swapped Unknown
sed '/^tff(extra2199,/s/X:s/X:t/' "$stage/original" > "$src"
check uncited Unknown
sed '/^tff(extra2199,/s/extra2199/seed/' "$stage/original" > "$src"
check duplicate Unknown
sed 's/p:s>\$o/p: !>[A:$tType] : (A>$o)/;s/p(x)/p(s,x)/;s/p(X)/p(s,X)/g' "$stage/original" > "$src"
sed 's/p(x)/p(s,x)/' "$stage/input" > "$stage/typed"
cp "$stage/typed" "$stage/input"
sed 's/p(x)/p(s_,x)/g' "$stage/proof.p" > "$stage/typed-proof"
cp "$stage/typed-proof" "$stage/proof.p"
check tf1 VerifiedGood
grep -Fq 'erased TF1 checked inputs=2206' "$stage/tf1.check"
cp "$src" "$stage/poly"
sed '/^tff(extra2199,/s/p(s,X)/p(X,X)/' "$stage/poly" > "$src"
check bad_type_arg Unknown
cp "$stage/poly" "$src"
echo "include('Axioms/nested.ax')." >> "$src"
echo 'tff(nested,axiom,p(s,y)).' > "$stage/Axioms/nested.ax"
check nested Unknown
cp "$stage/poly" "$src"
sed "s/export.ax')/export.ax',[seed])/" "$stage/typed" > "$stage/input"
check selected Unknown
cp "$stage/typed" "$stage/input"
printf '\0' >> "$src"
check nul Unknown
cp "$stage/poly" "$src"
sed "1i\\
include('Axioms/common.ax').
" "$stage/typed" > "$stage/input"
common="$stage/Axioms/common.ax"
sed -n '1,5p' "$stage/poly" > "$common"
check common VerifiedGood
sed 's/seed,axiom,p(s,x)/seed,axiom,p(s,y)/' "$common" > "$stage/conflict"
cmp -s "$stage/conflict" "$common" && exit 1
cp "$stage/conflict" "$common"
check conflict Unknown
sed -n '1,5p' "$stage/poly" > "$common"
sed 's/y:s/y:missing/' "$common" > "$stage/conflict"
cp "$stage/conflict" "$common"
check conflict_type Unknown
sed -n '1,5p' "$stage/poly" > "$common"
echo 'tff(x_t,type,x:s).' >> "$common"
check local_dup Unknown
sed -n '1,5p' "$stage/poly" > "$common"
cat "$stage/typed" "$stage/typed" > "$stage/input"
check repeated_goal Unknown
echo 'strict large original checks passed'
