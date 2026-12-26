#!/usr/bin/env bash
# Usage: bash tests/atp/atp_tff_duplicate_sources.sh CLI TPTP_ROOT [OUTPUT]
set -euo pipefail
solver=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
corpus=$(cd "$2" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$corpus/Problems/DAT/DAT033_1.p" "$stage/input"
(
  cd "$stage"
  TPTP="$corpus" timeout 12 "$solver" --proof --szs --wall=6 input > result
  grep -Fq '% SZS status Theorem for input' result
  sed -n '/^% SZS output start Proof/,/^% SZS output end Proof/p' result > proof.p
  # The first included file has unrelated ax3, ax4 and ax5 records.
  # Each fact and definition comes from the second included file, whose
  # ax3 and ax4 are about add and whose ax5 and ax6 are about remove.
  grep "^tff(.* axiom, .*file('input', ax[3-6])" proof.p > cited
  grep -q 'ax[345])' cited
  if grep 'ax[34])' cited | grep -Fv 'count(add('; then exit 1; fi
  if grep 'ax[56])' cited | grep -Fv 'count(remove('; then exit 1; fi
  grep -Fq 'inference(instantiation,' proof.p
  grep -Fq 'inference(resolution,' proof.p
  TPTP="$corpus" THVM_PROOFCHECK_STRICT=1 timeout 20 "$solver" --check --szs proof.p | grep -q '^% SZS status VerifiedGood '
)
if [[ $# == 3 ]]; then
  mkdir -p "$3"
  cp "$stage/input" "$stage/proof.p" "$3/"
fi
echo 'Typed arithmetic proof disambiguates repeated input names'
