#!/usr/bin/env bash
# Separate the passive order and inference order on the same comprehension input.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/inproc_lanes/NUM636^1.p" "$stage/input"
export THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=1000
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=15
check() {
  timeout 20 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -9 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$3" "$stage/$1.proof" > "$stage/$2.proof"
  if cmp -s "$stage/$1.proof" "$stage/$2.proof"; then
    echo "Missing mutation $2" >&2
    exit 1
  fi
  check "$2" Unknown
}
for mode in 00 01 20; do
  THVM_TPTP_LANE=vamp-n10 THVM_ATP_THF_COMPREHENSION=1 THVM_FOL_VQ=${mode:0:1} THVM_FOL_VGEN=${mode:1:1} \
    timeout 14 "$solver" --proof --wall=9 "$stage/input" > "$stage/$mode.out" 2> "$stage/$mode.trace"
  grep -q '^% SZS status Theorem ' "$stage/$mode.out"
  grep '^\[TP\] final' "$stage/$mode.trace" > "$stage/$mode.input"
  cmp "$stage/00.input" "$stage/$mode.input"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$mode.out" > "$stage/$mode.proof"
  check "$mode" VerifiedGood
done
grep -q 'inference(factoring,' "$stage/01.proof"
grep -q 'THF AVATAR witness matched: f11_sk' "$stage/20.check"
grep -q 'THF AVATAR witness matched: f1_sk' "$stage/20.check"
reject 01 side '/^cnf(p34,/s/ | ~esti(n_1,X0)//'
reject 01 wrong_factor '/^cnf(p34,/s/esti(sk0(X0),X0)/esti(n_1,X0)/'
reject 01 alias '/^cnf(p34,/s/~esti(n_1,X0)/~esti(n_1,Y)/'
reject 01 wrong_parent '/^cnf(p34,/s/\[c2\]/[c3]/'
reject 01 unknown '/^cnf(p34,/s/inference(factoring,/inference(unsupported_factoring,/'
reject 20 constant '/^fof(f6,/s/k_nat_o(ff)/k_nat_o(tt)/'
reject 20 constant_sign '/^fof(f6,/s/~ (app_nat_o/(app_nat_o/'
reject 20 constant_name '/^fof(f6,/s/\[k_nat_o\]/[other]/'
reject 20 tag '/^fof(f16,/s/= k_nat_o(X1)/= not_nat_o(X1)/'
reject 20 tag_name '/^fof(f17,/s/\[tag_fn_nat_o\]/[tag_nat]/'
reject 20 guard '/^fof(f11,/s/tag_nat(X1) = X1/tag_nat(X1) != X1/'
reject 20 ext '/^fof(f11,/s/app_nat_o(G,X1)/app_nat_o(F,X1)/'
reject 20 ext_role '/^fof(f11,/s/introduced(theory_axiom, \[\])/introduced(definition)/'
reject 20 witness '/^fof(f11_sk,/s/sk1(F,G)/sk1(G,F)/g'
reject 20 duplicate '/^fof(f11_sk,/s/\[sk1\]/[sk0]/'
reject 20 component '/^cnf(p5558,/s/\[sdef93\]/[sdef91]/'
reject 20 missing '/^cnf(p5558,/s/ | ~spl93//'
