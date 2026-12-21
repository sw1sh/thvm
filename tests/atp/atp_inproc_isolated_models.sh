#!/usr/bin/env bash
# A model witnesses satisfiability. Absence of a two-element model alone
# settles nothing, so require a checked derivation for each direct win.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8
here=$(cd "$(dirname "$0")" && pwd)
"${CC:-cc}" -std=c11 -O2 "$here/isolated_models.c" -o "$tmp/oracle"
"$tmp/oracle" > "$tmp/all"
models=0
proofs=0
count=0
while read -r sat atom goal; do
  count=$((count+1))
  cat > "$tmp/input" <<EOF
cnf(diff,axiom,a != b).
cnf(rule,axiom,(Z=h(X) | $atom)).
cnf(deny,axiom,($goal)).
EOF
  timeout -k 2 10 "$solver" --proof --wall=1 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  if [[ $sat = 1 ]]; then
    models=$((models+1))
    grep -Eq '^% SZS status (Satisfiable|GaveUp|Timeout) ' "$tmp/out" || {
      cat "$tmp/input" "$tmp/out" >&2
      exit 1
    }
  fi
  if grep -Eq '^tptp lane isolated .* r=1$' "$tmp/log"; then
    test "$sat" = 0
    grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
    timeout -k 2 12 "$checker" --check --szs "$tmp/out" > "$tmp/check"
    grep -q '^% SZS status VerifiedGood ' "$tmp/check" || {
      cat "$tmp/input" "$tmp/out" "$tmp/check" >&2
      exit 1
    }
    proofs=$((proofs+1))
  fi
done < "$tmp/all"
echo "$count isolated-variable cases, $models countermodels, $proofs checked proofs"
test "$count" = 1152
test "$models" -gt 500
test "$proofs" -gt 50
