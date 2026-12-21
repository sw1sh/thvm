#!/usr/bin/env bash
# The small-domain probe must preserve the main slot and single-lane runs.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"

cat > "$tmp/small.p" <<'EOF'
cnf(id,axiom,f(X,X)=X).
cnf(goal,negated_conjecture,f(a,b)!=a).
EOF
"$cli" --schedule --wall=15 --szs --proof "$tmp/small.p" > "$tmp/output" 2> "$tmp/log"
grep -q '^% FindProof schedule winner: fmb-small$' "$tmp/log"
"$tmp/check" "$tmp/small.p" "$tmp/output"

# Keep the lattice witness out of the specialized two-operation lane.
cp "$here/data/inproc_fmb/LAT101-1.p" "$tmp/resume.p"
echo 'cnf(id,axiom,identity(X)=X).' >> "$tmp/resume.p"
echo 'cnf(copy,axiom,copy(X)=meet(X,X)).' >> "$tmp/resume.p"
"$solver" --proof --wall=15 "$tmp/resume.p" > "$tmp/output" 2> "$tmp/log"
grep -Eq '^tptp lane fmb-small .* r=0$' "$tmp/log"
grep -Eq '^tptp lane fmb .* r=1$' "$tmp/log"
grep -q '^fmb probe pause ' "$tmp/log"
grep -q '^fmb eliminated 1 functions$' "$tmp/log"
test "$(grep -c '^fmb setup ' "$tmp/log")" -eq 1
awk '/^fmb size / { if ($3 != ++n) exit 1 } END { if (n != 9) exit 1 }' "$tmp/log"
"$tmp/check" "$tmp/resume.p" "$tmp/output"

"$solver" --ueq-lane=fmb --proof --wall=3 "$tmp/small.p" > "$tmp/output" 2> "$tmp/log"
grep -Eq '^tptp lane fmb .* r=1$' "$tmp/log"
if grep -q '^tptp lane fmb-small ' "$tmp/log"; then
  exit 1
fi
"$tmp/check" "$tmp/small.p" "$tmp/output"
echo 'Small-domain probe and resume checks passed'
