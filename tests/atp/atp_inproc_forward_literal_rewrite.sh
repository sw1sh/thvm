#!/usr/bin/env bash
# Usage: tests/atp/atp_inproc_forward_literal_rewrite.sh [bin/tptp_inproc [bin/FindProof]]
set -euo pipefail
inproc=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
problem=$(cd "$(dirname "$0")" && pwd)/data/inproc_lanes/forward_literal_rewrite.p
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$problem" "$tmp/input"

export THVM_TPTP_TRACE=1 THVM_ATP_RSS_ABORT_MB=2048
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:avatar=0,sup=1,sos=2,discount=1,select=0,fsr=0,awr=1:1
for flag in 0 1; do
  THVM_TPTP_LANE="$cfg,flr=$flag" "$inproc" --wall=5 --proof "$problem" \
    > "$tmp/$flag.out" 2> "$tmp/$flag.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$flag.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$flag.out" > "$tmp/$flag.proof"
  "$checker" --szs --check "$tmp/$flag.proof" > "$tmp/$flag.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$flag.check"
done

grep -Eq '^tptp lane cfg +.* steps 1 r=1$' "$tmp/0.trace"
grep -Eq '^tptp lane cfg +.* steps 0 r=1$' "$tmp/1.trace"
if grep -Eq '^tptp lane cfg +lost redundancy ' "$tmp/0.trace"; then
  exit 1
fi
grep -Eq '^tptp lane cfg +lost redundancy 2$' "$tmp/1.trace"
grep -Eq 'plain, ~p\(a,f\(a\)\), inference\(resolution, \[status\(thm\)\], \[(c0, c2|c2, c0)\]\)' "$tmp/1.proof"
echo 'inproc forward literal rewriting: ok'
