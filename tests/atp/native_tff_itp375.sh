#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/itp375
cp "$fixture/input" "$stage/input"
cp "$fixture/inline" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$fixture/inline" > "$stage/$1.proof"
  ! cmp -s "$fixture/inline" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 198 records' "$stage/target.check"
grep -Fq 'step=p636 rule=demodulation verdict=VALID' "$stage/target.check"
sed '/^cnf(p636,/s/X1/X8/g' "$fixture/inline" > "$stage/renamed.proof"
check renamed VerifiedGood
reject variable '/^cnf(p636,/s/sk3(X1)/sk3(X0)/'
reject alias '/^cnf(p636,/s/X1/X0/g'
reject first_witness '/^cnf(p636,/s/sk2(X0)/sk3(X0)/'
reject last_witness '/^cnf(p636,/s/sk3(X1)/sk2(X1)/'
reject different_head '/^cnf(p636,/s/of_nat\$/other$/'
reject polarity '/^cnf(p636,/s/ != / = /'
reject specious_rule '/^cnf(p636,/s/c1383, c8/c8, c8/'
reject wrong_clause '/^cnf(p636,/s/c1383, c8/c1383, c10/'
reject missing_citation '/^cnf(p636,/s/c1383, //'
reject unsupported '/^cnf(p636,/s/demodulation/unsupported/'
reject dropped_guard '/^cnf(p641,/s/ != X1/ != X0/'
reject conflict '/^cnf(sat_ref,/s/, sct38//'
cp "$fixture/vq" "$stage/vq.proof"
check vq VerifiedGood
grep -Fq 'erased TFF verified: 134 records' "$stage/vq.check"
sed '/^tff(axiom615,/,/^$/s/ = / != /' "$fixture/input" > "$stage/input"
! cmp -s "$fixture/input" "$stage/input" || exit 1
check target Unknown
check vq Unknown
