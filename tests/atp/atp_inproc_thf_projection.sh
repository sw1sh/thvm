#!/usr/bin/env bash
# The first-order pass can drop premises only for a refutation. Failure
# reloads the full problem, including a higher-order conjecture.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_TPTP_HOL=0 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12
cat > "$d/base" <<'END'
thf(p_type,type,p:$i>$o).
thf(f_type,type,f:$i>$i).
thf(c_type,type,c:$i).
thf(id_type,type,id:$i>$i).
thf(all_type,type,all:($i>$o)>$o).
thf(all_def,definition,all = (^ [P:$i>$o] : ! [X:$i] : (P @ X))).
thf(id_def,definition,id = (^ [Y:$i] : (f @ (f @ Y)))).
END
for ((i = 0; i < 68; i++)); do
  printf 'thf(t%d,type,s%d:$i).\nthf(d%d,definition,s%d=c).\n' "$i" "$i" "$i" "$i" >> "$d/base"
done
try_problem() {
  timeout -k 2 10 "$solver" --proof --wall=3 "$d/input" > "$d/proof" 2> "$d/log"
  if grep -Eq '^% SZS status (CounterSatisfiable|Satisfiable)' "$d/proof"; then exit 1; fi
}
cat "$d/base" - > "$d/input" <<'END'
thf(px,axiom,all @ (^ [V:$i] : (p @ (id @ V)))).
thf(goal,conjecture,all @ (^ [Z:$i] : (p @ (f @ (f @ Z))))).
END
try_problem
grep -q '^% SZS status Theorem ' "$d/proof"
grep -q 'tptp THF first-order projection' "$d/log"
grep -q 'definition_unfolding' "$d/proof"
if grep -q '^tptp load ' "$d/log"; then exit 1; fi
for x in 1 native; do
  THVM_PROOFCHECK_STRICT=$x timeout 16 "$checker" --check --szs "$d/proof" > "$d/check"
  grep -q '^% SZS status VerifiedGood ' "$d/check"
done
THVM_ATP_THF_PARTIAL=1 try_problem
if grep -q 'tptp THF first-order projection' "$d/log"; then exit 1; fi
THVM_TPTP_LANE=vamp-lrg try_problem
if grep -q 'tptp THF first-order projection' "$d/log"; then exit 1; fi

cat "$d/base" - > "$d/input" <<'END'
thf(needed,axiom,! [Q:$i>$o] : (p @ c)).
thf(goal,conjecture,p @ c).
END
try_problem
grep -q '^% SZS status Theorem ' "$d/proof"
grep -q 'tptp THF restore' "$d/log"
grep -q 'needed' "$d/proof"

cat "$d/base" - > "$d/input" <<'END'
thf(fact,axiom,p @ c).
thf(goal,conjecture,! [Q:$i>$o] : (p @ c)).
END
try_problem
grep -q '^% SZS status Theorem ' "$d/proof"
grep -q 'tptp THF restore' "$d/log"

cat "$d/base" - > "$d/input" <<'END'
thf(fact,axiom,p @ (f @ c)).
thf(goal,conjecture,p @ c).
END
try_problem
grep -Eq '^% SZS status (Timeout|GaveUp) ' "$d/proof"
if grep -q '^% SZS output start Proof ' "$d/proof"; then exit 1; fi
# Leave a branching set of object definitions as rewrite rules. Full
# unfolding of the large term would exhaust the node budget.
cat "$d/base" - > "$d/input" <<'END'
thf(h_type,type,h:$i>$i>$i).
thf(b0_type,type,b0:$i).
thf(b0_def,definition,b0=c).
END
for ((i = 1; i <= 23; i++)); do
  printf 'thf(b%d_type,type,b%d:$i).\nthf(b%d_def,definition,b%d=(h @ b%d @ b%d)).\n' \
    "$i" "$i" "$i" "$i" "$((i-1))" "$((i-1))" >> "$d/input"
done
cat >> "$d/input" <<'END'
thf(big,axiom,p @ b23).
thf(px,axiom,all @ (^ [V:$i] : (p @ (id @ V)))).
thf(goal,conjecture,all @ (^ [Z:$i] : (p @ (f @ (f @ Z))))).
END
try_problem
grep -q 'tptp THF first-order projection' "$d/log"
grep -q '^% SZS status Theorem ' "$d/proof"
THVM_PROOFCHECK_STRICT=native timeout 16 "$checker" --check --szs "$d/proof" > "$d/check"
grep -q '^% SZS status VerifiedGood ' "$d/check"
echo 'THF first-order refutation and restoration checks passed'
