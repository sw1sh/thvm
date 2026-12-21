#!/usr/bin/env bash
# The active axioms cannot resolve with each other. The selected goal
# must meet the unselected X = Y in both orders to reach the ground edge.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cat > "$stage/input" <<'PROBLEM'
fof(ext,axiom,![X,Y] : (rel(X,Y) => X=Y)).
fof(edge,axiom,rel(b,a)).
fof(goal,conjecture,a=b).
PROBLEM
lane=cfg:select=1,vorder=1,vq=1,sos=2,fsr=1
for sup in 0 1; do
  THVM_TPTP_LANE=$lane,sup=$sup,er=1 timeout -k 2 10 "$solver" --proof --wall=2 "$stage/input" > "$stage/proof"
  grep -q '^% SZS status Theorem ' "$stage/proof"
  grep -q '~rel(b,a), inference(resolution,' "$stage/proof"
  timeout 14 "$checker" --check --szs "$stage/proof" > "$stage/verdict"
  grep -q '^% SZS status VerifiedGood ' "$stage/verdict"
  sed 's/~rel(b,a), inference(resolution,/~rel(a,b), inference(resolution,/' "$stage/proof" > "$stage/wrong"
  timeout 14 "$checker" --check --szs "$stage/wrong" > "$stage/verdict"
  grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$stage/verdict"
done
THVM_TPTP_LANE=$lane,er=0 timeout -k 2 10 "$solver" --proof --wall=2 "$stage/input" > "$stage/off"
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$stage/off"
sed 's/rel(b,a)/rel(c,a)/' "$stage/input" > "$stage/open"
THVM_TPTP_LANE=cfg:select=1,vorder=1,sup=0,er=1 timeout -k 2 10 "$solver" --proof --wall=2 "$stage/open" > "$stage/result"
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$stage/result"
for bad in er=1,vgen=0 er=2 er=257; do
  THVM_TPTP_LANE=$lane,$bad timeout -k 2 10 "$solver" --wall=2 "$stage/input" > "$stage/result"
  grep -q '^% SZS status Error ' "$stage/result"
done
echo 'Extensionality resolution, strict replay and negative controls passed'
