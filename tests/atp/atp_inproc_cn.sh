#!/usr/bin/env bash
# cn=1 (Vampire's cn=on) tries the literals of a clause that does not split
# alone.  p(X) then subsumes every p(X) | r(f(...f(X))), which without it are
# made for ever, as the negative literal is selected.  A refutation found
# under such a guess replays strictly.
#
# Usage: tests/atp/atp_inproc_cn.sh [bin/tptp_inproc] [bin/FindProof]
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=$(realpath "${2:-bin/FindProof}")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_VAVATAR
base='cnf(a, axiom, (p(X) | r(f(X)))). cnf(b, axiom, (~r(X) | r(f(X)))). cnf(e, axiom, (~p(a) | ~r(a))).'
echo "$base" > "$tmp/open.p"
echo "$base cnf(c, axiom, ~p(a)). cnf(d, axiom, ~r(f(f(a))))." > "$tmp/closed.p"
run() {
  THVM_TPTP_LANE="cfg:select=16,sup=1,avatar=1,vavatar=1,discount=1,awr=1:1,$1" \
    timeout 10 "$solver" --proof --wall=2 "$tmp/$2.p" > "$tmp/out" 2> "$tmp/trace" || true
}
for sac in 0 1; do
  run "sac=$sac,cn=1" open
  grep -q '^% SZS status Satisfiable ' "$tmp/out"
  run "sac=$sac,cn=0" open
  if grep -q '^% SZS status Satisfiable ' "$tmp/out"; then
    echo "sac=$sac: a finite saturation without cn=1" >&2
    exit 1
  fi
  for cn in 0 1; do
    run "sac=$sac,cn=$cn" closed
    grep -q '^% SZS status Unsatisfiable ' "$tmp/out"
    sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/out" > "$tmp/proof"
    (cd "$tmp" && cp closed.p input && timeout 14 "$checker" --check --szs proof > check 2>&1) || true
    grep -q '^% SZS status VerifiedGood ' "$tmp/check"
  done
done
for bad in 2 -1 1,avatar=0 1,vavatar=0; do
  run "cn=$bad" open
  grep -q '^% SZS status Error ' "$tmp/out" "$tmp/trace"
done
echo 'inproc AVATAR single literals: ok'
