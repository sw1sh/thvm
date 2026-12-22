#!/usr/bin/env bash
# A lane that clausifies the formulas itself drops the predicates of one
# polarity first, as Vampire does, and its proof replays strictly.  A changed
# removal step does not.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc} checker=${2:-$root/bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1 THVM_ATP_SCHED_MAX_PAR=1
cat > input <<'PROBLEM'
fof(ax1,axiom,![X]:(?[Y]:(e(X,Y) & only(Y)))).
fof(ax2,axiom,![X,Y]:(e(X,Y) => (g(Y) & (h(X) | ~never(Y))))).
fof(ax3,axiom,![X]:((d(X) <=> (g(X) & ?[Z]: e(Z,X))))).
fof(ax4,axiom,![X]:(d(X) => (f(X) | only2(X)))).
fof(ax5,axiom,![X]:(~f(X))).
fof(ax6,axiom,![X]:(only2(X) => ~g(X))).
fof(c,conjecture,$false).
PROBLEM
lane='cfg:select=28,sup=1,discount=1,nm=8,vorder=2,hyp_assume=1,vpp.fde=1,vpp.updr=1,awr=1:1'

check() {
  timeout 14 "$checker" --check --szs "$1" > "$1.check" 2>&1 || true
}
for cnf in 4 5; do
  THVM_TPTP_LANE="$lane,cnf=$cnf" timeout 9 "$solver" --proof --wall=4 input > out
  grep -q '^% SZS status Theorem ' out
  sed -n '/^% SZS output start/,/^% SZS output end/p' out > "ok$cnf"
  grep -q '^fof(f1_pd, .*inference(pure_predicate_removal, ' "ok$cnf"
  grep -q 'inference(unused_predicate_definition_removal, ' "ok$cnf"
  check "ok$cnf"
  grep -q '^% SZS status VerifiedGood ' "ok$cnf.check"
done

corrupt() {
  sed "/^fof(f1_pd, /$2" ok4 > "$1"
  if cmp -s ok4 "$1"; then
    echo "$1 left the proof unchanged"
    exit 1
  fi
  check "$1"
  grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$1.check"
  grep -Eq 'step=f1_pd .*verdict=(UNKNOWN|INVALID)' "$1.check"
}
corrupt stronger 's/(e(X,Y) => g(Y))/(e(X,Y) => (g(Y) \& h(X)))/'
corrupt swapped 's/e(X,Y) =>/e(Y,X) =>/'
corrupt dropped 's/(e(X,Y) => g(Y))/g(Y)/'
corrupt premise 's/\[f1\]/[f3]/'
echo 'pure predicate removal: ok'
