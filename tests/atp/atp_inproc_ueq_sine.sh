#!/usr/bin/env bash
# A chain of n equations needs depth ceil(n/2) from its two endpoints.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

for pair in 4-00 8-33 12-18; do
  n=${pair%-*}
  lane=ueq-v25-${pair#*-}
  awk -v n="$n" 'BEGIN {
    for (i = 0; i < 600; i++) printf "cnf(d%d,axiom,l%d=r%d).\n", i, i, i
    for (i = 0; i < n; i++) printf "cnf(e%d,axiom,a%d=a%d).\n", i, i, i+1
    printf "cnf(g,negated_conjecture,a0!=a%d).\n", n
  }' > "$tmp/input"
  timeout 20 "$solver" --proof --wall=10 "$tmp/input" > "$tmp/out" 2> "$tmp/log"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
  grep -Eq "^tptp lane $lane .* r=1$" "$tmp/log"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' \
    "$tmp/out" > "$tmp/chain.tstp"
  timeout 20 "$cli" --check --szs "$tmp/chain.tstp" > "$tmp/replay" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
  timeout 20 "$solver" --ueq-lane="$lane" --proof --wall=5 "$tmp/input" > "$tmp/alone" 2> "$tmp/log"
  grep -Eq "^tptp lane $lane .* r=1$" "$tmp/log"
  cmp "$tmp/out" "$tmp/alone"
done

# Saturation of the depth-two subset cannot certify a model of the input.
timeout 20 "$solver" --ueq-lane=ueq-v25-00 --proof --wall=5 "$tmp/input" > "$tmp/open" 2> "$tmp/log"
grep -Eq '^tptp lane ueq-v25-00 .* r=0$' "$tmp/log"
grep -Eq '^% SZS status (GaveUp|Timeout) ' "$tmp/open"

# Give every selection an unrelated goal. The split-queue probe
# should run while the preceding selections' symbol index is live.
awk 'BEGIN {
  for (i = 0; i < 600; i++) printf "cnf(d%d,axiom,l%d=r%d).\n", i, i, i
  print "cnf(g,negated_conjecture,a!=b)."
}' > "$tmp/unrelated"
timeout 20 "$solver" --proof --wall=5 "$tmp/unrelated" > "$tmp/out" 2> "$tmp/log"
awk '/^tptp lane .* steps [0-9]+ r=/ && n < 4 { print $3; n++ }' "$tmp/log" > "$tmp/lanes"
printf '%s\n' ueq-v25-00 ueq-v25-33 ueq-v25-18 ueq-vamp-slsq64 > "$tmp/want"
cmp "$tmp/want" "$tmp/lanes"
timeout 20 "$solver" --ueq-lane=ueq-vamp-slsq64 --proof --wall=5 "$tmp/unrelated" > "$tmp/out" 2> "$tmp/log"
test "$(grep -Ec '^tptp lane ueq-vamp-slsq64 .* steps [0-9]+ r=' "$tmp/log")" -eq 1
grep -Eq '^% SZS status (GaveUp|Timeout) ' "$tmp/out"
echo 'SInE selections retained their original proof citations'
