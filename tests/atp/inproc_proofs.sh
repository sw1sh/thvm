#!/usr/bin/env bash
# The in-process portfolio (bin/tptp_inproc: THVMLink's thvm_wl_tptp_solve,
# the path TFindProof["TPTP" -> text] takes) proves each problem in
# tests/atp/data/inproc/ and prints a proof CheckProof does not reject.
# thf_right_inverse.p: a goal-flattening definition (sFlat0 = inv(sk0))
# must declare the symbol it introduces and follow the skolemisation that
# introduces sk0, or CheckProof reads sk0 as reused.  definition_used.p: the
# unused definition pass reads a definition the goal uses and keeps it.
#
# Usage: tests/atp/inproc_proofs.sh [bin/tptp_inproc [bin/FindProof]]
#   (make bin/tptp_inproc WL_INCLUDE=<dir holding WolframLibrary.h>)
set -u
INPROC=${1:-bin/tptp_inproc}
FP=${2:-bin/FindProof}
DATA=$(cd "$(dirname "$0")" && pwd)/data/inproc
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

for case in thf_right_inverse.p:Theorem definition_used.p:Theorem; do
  f=${case%%:*}
  want=${case#*:}
  "$INPROC" --wall=15 --proof "$DATA/$f" > "$TMP/out" 2> /dev/null
  if ! grep -q "SZS status $want " "$TMP/out"; then
    echo "  FAIL: $f: want $want, got: $(grep -m1 'SZS status' "$TMP/out")"
    fail=1
    continue
  fi
  sed -n '/SZS output start/,/SZS output end/p' "$TMP/out" > "$TMP/proof.p"
  verdict=$("$FP" --check --szs "$TMP/proof.p" 2> /dev/null | grep -m1 'SZS status' | awk '{print $4}')
  if [ "$verdict" = "VerifiedBad" ] || [ -z "$verdict" ]; then
    echo "  FAIL: $f: CheckProof says ${verdict:-nothing}"
    "$FP" --check --szs "$TMP/proof.p" 2> /dev/null | grep -m1 'bad step'
    fail=1
    continue
  fi
  echo "  ok: $f: $want, CheckProof $verdict"
done

if [ $fail -ne 0 ]; then
  echo "INPROC PROOFS FAILED"
  exit 1
fi
echo "INPROC PROOFS OK"
