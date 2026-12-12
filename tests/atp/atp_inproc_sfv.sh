#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_SFV
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,bd_mode=2,discount=1,sp=0,bs_off=1,nwc10=10
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q "^% SZS status $3 " "$tmp/$name.out"
  if [[ $3 == Theorem ]]; then
    grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
    sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
    timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
    grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  fi
}
for mode in 0 1; do
  export THVM_FOL_VGEN=$mode
  cp "$here/data/inproc_lanes/superposition_from_variables.p" "$tmp/input"
  run ordinary '' Theorem
  run explicit ',sfv_off=0' Theorem
  cmp "$tmp/ordinary.proof" "$tmp/explicit.proof"
  cmp "$tmp/ordinary.search" "$tmp/explicit.search"
  grep -Fq '[TN] new: p(c) [paramod' "$tmp/ordinary.search"
  run restricted ',sfv_off=1' Theorem
  if grep -Fq '[TN] new: p(c) [paramod' "$tmp/restricted.search"; then exit 1; fi
  grep -Fq 'p(a), inference(superposition,' "$tmp/restricted.proof"
  THVM_FOL_SFV=0 run env '' Theorem
  cmp "$tmp/restricted.search" "$tmp/env.search"
  cmp "$tmp/restricted.proof" "$tmp/env.proof"
  cat > "$tmp/input" <<'P'
fof(collapse,axiom,![X]: X=c).
fof(fact,axiom,p(a)).
fof(goal,conjecture,p(b)).
P
  run needed '' Theorem
  run incomplete ',sfv_off=1' Timeout
  printf 'cnf(fact,axiom,p(a)).\n' > "$tmp/input"
  run pure ',sfv_off=1' Satisfiable
done
for bad in -1 2 256 on; do
  run bad ",sfv_off=$bad" Error
done
echo 'inproc variable-source superposition: ok'
