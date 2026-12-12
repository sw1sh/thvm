#!/usr/bin/env bash
# Optional second argument is the retained check directory with CSR084+3.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
captures=${2:-}
if [[ -n $captures ]]; then captures=$(cd "$captures" && pwd); fi
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cd "$scratch"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1
check() {
  timeout 29 "$checker" --check --szs proof.p > check.log 2>&1
  grep -Eq "^% SZS status ($1) " check.log || { tail -15 check.log >&2; exit 1; }
}
positive() {
  check VerifiedGood
  grep -Fq 'why=exact ground axiom in a distinct include' check.log
}
negative() {
  check 'Unknown|VerifiedBad'
}
mkdir Axioms
cat > input <<'EOF'
include('Axioms/left.ax').
include('Axioms/right.ax').
fof(deny,axiom,~part(a,b)).
EOF
cat > proof.p <<'EOF'
% SZS output start Proof for input
fof(f,axiom,part(a,b),file('input',same)).
fof(g,axiom,~part(a,b),file('input',deny)).
cnf(done,plain,$false,inference(resolution,[status(thm)],[f,g])).
% SZS output end Proof for input
EOF
echo 'fof(same,axiom,! [X] : different(X)).' > Axioms/left.ax
echo 'fof(same,axiom,part(a,b)).' > Axioms/right.ax
positive
cp Axioms/right.ax good
echo 'fof(same,axiom,part(b,a)).' > Axioms/right.ax
negative
echo 'fof(same,conjecture,part(a,b)).' > Axioms/right.ax
negative
echo 'fof(renamed,axiom,part(a,b)).' > Axioms/right.ax
negative
cat good good > Axioms/right.ax
negative
cp good Axioms/right.ax
echo 'fof(same,axiom,broken(,)).' >> Axioms/right.ax
negative
cat good >> Axioms/left.ax
echo 'fof(elsewhere,axiom,different(a)).' > Axioms/right.ax
negative
if [[ -n $captures ]]; then
  cp "$captures/CSR084+3/"{proof.p,input} .
  positive
  grep -Fq 'loaded steps=93 skipped=0' check.log
  [[ $(grep -c 'verdict=VALID' check.log) == 93 ]]
  for record in f107633 f93542 f93543; do
    grep -Fq "step=$record rule=0 verdict=VALID why=exact ground axiom in a distinct include" check.log
  done
  cp proof.p original
  sed '/^fof(f93542,/s/kb_SUMO_37957/kb_SUMO_37958/' original > proof.p
  if cmp -s original proof.p; then exit 1; fi
  negative
fi
