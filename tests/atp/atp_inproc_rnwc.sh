#!/usr/bin/env bash
# The final goal has lost its last goal symbol but still has its ancestry.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_ATP_RSS_ABORT_MB=1400 THVM_ATP_SCHED_MAX_PAR=1
cfg=cfg:select=9,avatar=0,sup=1,discount=1,der=1,awr=1:1,fd_mode=2,bd_mode=0,nwc=0.5,vgen=1,vorder=1
cat > "$tmp/problem.p" <<'EOF'
cnf(left,axiom,f(f(X))=b).
cnf(right,axiom,g(g(X))=d).
cnf(goal,negated_conjecture,f(f(a))!=g(g(c))).
EOF
for mode in 0 1; do
  THVM_TPTP_LANE="$cfg,rnwc=$mode" "$solver" --proof --wall=3 "$tmp/problem.p" > "$tmp/out" 2> "$tmp/log"
  grep -Eq 'active: .*f\(f\(a\)\) != g\(g\(c\)\).*pri:70,goal:1' "$tmp/log"
  grep -Eq 'active: .*d != f\(f\(a\)\).*pri:50,goal:1' "$tmp/log"
  priority=$((30 - mode * 15))
  grep -Eq "active: .*b != d .*pri:$priority,goal:1" "$tmp/log"
done
echo 'Restricted goal weight checks passed'
