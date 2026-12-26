#!/usr/bin/env bash
# The command-line and LibraryLink drivers run the same unit equality workers.
set -Eeuo pipefail
trap 'echo "failed at line $LINENO: $BASH_COMMAND" >&2' ERR
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=45

check_proof() {
  local problem=$1
  shift
  timeout 25 "$solver" --schedule --szs --proof --wall=15 "$@" "$problem" >"$stage/proof" 2>"$stage/log"
  grep -q '^% SZS status Unsatisfiable ' "$stage/proof"
  test "$(grep -c '^% SZS status ' "$stage/proof")" = 1
  test "$(grep -c '^% SZS output start Proof ' "$stage/proof")" = 1
  test "$(grep -c '^% SZS output end Proof ' "$stage/proof")" = 1
  grep -Fq "file('$problem'," "$stage/proof"
  test "$(grep -c '^% FindProof schedule winner: ' "$stage/log")" = 1
  timeout 55 "$solver" --check --szs "$stage/proof" >"$stage/check"
  grep -q '^% SZS status VerifiedGood ' "$stage/check"
}

problem=$root/tests/atp/data/ueq/COL006-5.p
check_proof "$problem" --cores=4
grep -Eq '^cores slice ueq-champ-[a-z]+ +[0-9.]+ limit ' "$stage/log"
grep -Eq '^cores slice [a-z0-9-]+ +[0-9.]+ exit 0$' "$stage/log"
grep -q '^cores workers 4$' "$stage/log"
# Loading the input belongs to the whole call, including workers that
# try several short searches before a proof is found.
test "$(grep -c '^tptp load [0-9]' "$stage/log")" = 1
if grep -q '^cores shared ' "$stage/log"; then exit 1; fi
# This one shares lemmas and is proved on any number of processors. On COL006-5 the order in
# which the workers run decides whether a lemma arrives, and a lemma can cost it the proof.
check_proof "$root/tests/atp/data/ueq/COL042-10.p" --cores=4 --share
grep -Eq '^cores shared [1-9][0-9]* lemmas' "$stage/log"

# Preserve include origin flags and problem paths across repeated starts.
echo 'cnf(eq,axiom,f(X)=X).' >"$stage/f.ax"
cat >"$stage/inc.p" <<'EOF'
include('f.ax').
cnf(goal,negated_conjecture,f(a)!=a).
EOF
THVM_ATP_SCHED_MAX_PAR=2 check_proof "$stage/inc.p"
grep -q '^cores workers 2$' "$stage/log"
THVM_ATP_SCHED_MAX_PAR=4 check_proof "$stage/inc.p" --cores=1
if grep -q '^cores ' "$stage/log"; then exit 1; fi

echo 'cnf(neq,axiom,a!=b).' >"$stage/sat.p"
timeout 20 "$solver" --cores=2 --proof --szs --wall=8 "$stage/sat.p" >"$stage/model" 2>"$stage/log"
grep -q '^% SZS status Satisfiable ' "$stage/model"
test "$(grep -c '^% SZS output start FiniteModel ' "$stage/model")" = 1
test "$(grep -c '^% SZS output end FiniteModel ' "$stage/model")" = 1
timeout 15 "$solver" --cores=2 --szs --wall=5 "$stage/inc.p" >"$stage/status" 2>"$stage/log"
test "$(wc -l < "$stage/status")" = 1
grep -q '^% SZS status Unsatisfiable ' "$stage/status"

# First-order clauses continue to use the general schedule.
printf '%s\n' 'cnf(p,axiom,p(X)).' 'cnf(n,negated_conjecture,~p(a)).' >"$stage/rest.p"
timeout 20 "$solver" --cores=2 --szs --wall=10 "$stage/rest.p" >"$stage/status" 2>"$stage/log"
grep -q '^% SZS status Unsatisfiable ' "$stage/status"
if grep -q '^cores ' "$stage/log"; then exit 1; fi
for bad in --cores --cores= --cores=0 --cores=-1 --cores=4x --cores=99999999 --share=no; do
  rc=0
  timeout 10 "$solver" "$bad" "$stage/inc.p" >"$stage/out" 2>&1 || rc=$?
  test "$rc" = 2
done
echo 'Parallel FindProof proofs, sharing, models, width selection and fallback passed'
