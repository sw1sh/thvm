#!/usr/bin/env bash
# The in-process portfolio (bin/tptp_inproc: THVMLink's thvm_wl_tptp_solve,
# the path TFindProof["TPTP" -> text] takes) routes effectively
# propositional input through the epr lane (tools/atp_cli/epr.c): the
# unsatisfiable problems in tests/atp/data/epr/ come back with a refutation
# CheckProof verifies, the lane's own except where a short clausal attempt
# is faster (unsat_cnf.p, four steps), and the problem satisfiable only with
# two constants equal comes back Satisfiable.
#
# Usage: tests/atp/epr_inproc.sh [bin/tptp_inproc [bin/FindProof]]
#   (make bin/tptp_inproc WL_INCLUDE=<dir holding WolframLibrary.h>)
set -u
INPROC=${1:-bin/tptp_inproc}
FP=${2:-bin/FindProof}
DATA=$(cd "$(dirname "$0")" && pwd)/data/epr
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

for case in theorem_eq.p:Theorem unsat_cnf.p:Unsatisfiable guarded.p:Unsatisfiable; do
  f=${case%%:*}
  want=${case#*:}
  "$INPROC" --wall=20 --proof "$DATA/$f" > "$TMP/out" 2> /dev/null
  if ! grep -q "SZS status $want " "$TMP/out"; then
    echo "  FAIL: $f: want $want, got: $(grep -m1 'SZS status' "$TMP/out")"
    fail=1
    continue
  fi
  if [ "$f" != unsat_cnf.p ] && ! grep -q "sat_refutation" "$TMP/out"; then
    echo "  FAIL: $f: $want without the epr lane's refutation"
    fail=1
    continue
  fi
  sed -n '/SZS output start/,/SZS output end/p' "$TMP/out" > "$TMP/proof.p"
  if ! "$FP" --check --szs "$TMP/proof.p" 2> /dev/null | grep -q "SZS status VerifiedGood"; then
    echo "  FAIL: $f: CheckProof does not verify the refutation"
    fail=1
    continue
  fi
  echo "  ok: $f: $want, the refutation verified"
done

"$INPROC" --wall=20 "$DATA/sat_eq.p" > "$TMP/out" 2> /dev/null
if grep -q "SZS status Satisfiable " "$TMP/out"; then
  echo "  ok: sat_eq.p: Satisfiable"
else
  echo "  FAIL: sat_eq.p: want Satisfiable, got: $(grep -m1 'SZS status' "$TMP/out")"
  fail=1
fi

if [ $fail -ne 0 ]; then
  echo "EPR INPROC FAILED"
  exit 1
fi
echo "EPR INPROC OK"
