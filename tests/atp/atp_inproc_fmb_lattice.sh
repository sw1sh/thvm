#!/usr/bin/env bash
# Independent checks on the emitted operation tables and all source instances.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_LANE=fmb:cells=all THVM_ATP_RSS_ABORT_MB=1400
export THVM_ATP_SCHED_MAX_PAR=1
"${CC:-cc}" -std=c11 -O2 "$here/check_fmb_ueq.c" -o "$tmp/check"
check() {
  "$tmp/check" "$input" "$1"
}
for p in LAT101 LAT122; do
  input="$here/data/inproc_fmb/$p-1.p"
  for reuse in 0 1; do
    key="$tmp/$p-$reuse"
    THVM_FMB_CDCL_REUSE=$reuse "$solver" --proof --wall=12 "$input" > "$key.out" 2> "$key.trace"
    grep -q '^% SZS status Satisfiable ' "$key.out"
    grep -Eq '^fmb symmetry size [0-9]+ offdiag [1-9]' "$key.trace"
    grep -q "^fmb cdcl uniform reuse=$reuse " "$key.trace"
    check "$key.out"
  done
  sed "s/meet('fmb_\\\$i_1','fmb_\\\$i_1') = 'fmb_\\\$i_1'/meet('fmb_\$i_1','fmb_\$i_1') = 'fmb_\$i_2'/" \
    "$key.out" > "$tmp/mutated"
  if check "$tmp/mutated" > "$tmp/refusal" 2>&1; then exit 1; fi
  grep -q 'violated idempotence_of_meet' "$tmp/refusal"
  for pattern in 'finite_domain_' 'distinct_domain_' '^ *& meet('; do
    grep -v "${pattern}" "$key.out" > "$tmp/missing"
    if check "$tmp/missing" > "$tmp/refusal" 2>&1; then exit 1; fi
  done
done
# Ground definitions let both examples finish before the first restart.
# Exercise reuse on LAT111-1, which uses the same eight LAT001-0 laws.
input="$tmp/LAT111-1.p"
sed '/^cnf(equation_H21_dual/,$d' "$here/data/inproc_fmb/LAT122-1.p" > "$input"
cat >> "$input" <<'EOF'
cnf(equation_H45,axiom,
    meet(X,meet(Y,join(Z,meet(X,U)))) = meet(X,meet(Y,join(Z,meet(U,join(X,meet(Y,Z)))))) ).
cnf(prove_H40,negated_conjecture,
    meet(a,join(b,meet(c,join(a,d)))) != meet(a,join(b,meet(c,join(d,meet(c,join(a,b)))))) ).
EOF
THVM_FMB_CDCL_REUSE=1 "$solver" --proof --wall=12 "$input" > "$tmp/reuse" 2> "$tmp/reuse.trace"
grep -Eq '^fmb cdcl uniform reuse=1 .*hits=[1-9]' "$tmp/reuse.trace"
check "$tmp/reuse"
