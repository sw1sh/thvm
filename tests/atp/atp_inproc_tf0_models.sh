#!/usr/bin/env bash
# A typed input gets a short model search before the proof lanes. A search
# that does not finish resumes with its grounding, and theorems still prove.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
export THVM_FMB_TRACE=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10

# An infinite search space for resolution with a model of size two per sort.
cat > "$stage/model.p" <<'PROBLEM'
tff(s_type,type,s: $tType).
tff(t_type,type,t: $tType).
tff(f_type,type,f: s > s).
tff(g_type,type,g: s > t).
tff(a_type,type,a: s).
tff(b_type,type,b: t).
tff(p_type,type,p: (s * t) > $o).
tff(step,axiom,![X:s,Y:t]: (p(X,Y) => (p(f(X),Y) | p(f(f(X)),g(X))))).
tff(start,axiom,p(a,b)).
tff(move,axiom,![X:s]: f(X) != X).
tff(split,axiom,?[X:t]: X != b).
PROBLEM
sed 's/^tff(split,.*/tff(goal,conjecture,![X:s]: p(X,b))./' "$stage/model.p" > "$stage/open.p"
cat > "$stage/input" <<'PROBLEM'
tff(s_type,type,s: $tType).
tff(f_type,type,f: s > s).
tff(a_type,type,a: s).
tff(p_type,type,p: s > $o).
tff(q_type,type,q: s > $o).
tff(step,axiom,![X:s]: (p(X) => (q(X) | q(f(X))))).
tff(start,axiom,p(a)).
tff(no,axiom,~ q(f(a))).
tff(goal,conjecture,q(a)).
PROBLEM

models_first() {
  awk '/^tptp lane /{ if ($3 ~ /^fmb/) { if (/r=1$/) found = 1; next } if (!found) lanes++ }
       END { exit !(found && lanes <= max) }' max="$2" "$1"
}

timeout 20 "$solver" --proof --wall=15 "$stage/model.p" > "$stage/out" 2> "$stage/log"
grep -q '^% SZS status Satisfiable ' "$stage/out"
models_first "$stage/log" 0
timeout 20 "$solver" --proof --wall=15 "$stage/open.p" > "$stage/out" 2> "$stage/log"
grep -q '^% SZS status CounterSatisfiable ' "$stage/out"
models_first "$stage/log" 0

timeout 20 "$solver" --proof --wall=15 "$stage/input" > "$stage/proof.p" 2> "$stage/log"
grep -q '^% SZS status Theorem ' "$stage/proof.p"
timeout 15 "$checker" --check --szs "$stage/proof.p" | grep '^% SZS status VerifiedGood '

# Twelve distinct constants need a larger domain than the first slot
# reaches at a short wall. The later slot continues at the same size.
{
  echo 'tff(s_type,type,s: $tType).'
  echo 'tff(op_type,type,op: (s * s) > s).'
  echo 'tff(inv_type,type,inv: s > s).'
  echo 'tff(e_type,type,e: s).'
  echo 'tff(c_type,type,c: s).'
  echo 'tff(d_type,type,d: s).'
  echo 'tff(assoc,axiom,![X:s,Y:s,Z:s]: op(op(X,Y),Z) = op(X,op(Y,Z))).'
  echo 'tff(left,axiom,![X:s]: op(e,X) = X).'
  echo 'tff(inverse,axiom,![X:s]: op(inv(X),X) = e).'
  echo 'tff(noncommutative,axiom,op(c,d) != op(d,c)).'
  echo 'tff(even,axiom,?[X:s]: (op(X,op(X,X)) != e & op(X,op(X,op(X,X))) = e & op(X,X) != e)).'
} > "$stage/group.p"
timeout 30 "$solver" --proof --wall=${GROUP_WALL:-4} "$stage/group.p" > "$stage/out" 2> "$stage/log"
grep -q '^% SZS status Satisfiable ' "$stage/out"
test "$(grep -Ec '^tptp lane fmb' "$stage/log")" -ge 2
test "$(grep -c '^fmb setup ' "$stage/log")" -eq 1
awk '/^fmb size / { if ($3 < n) exit 1; n = $3 } END { if (n < 8) exit 1 }' "$stage/log"

THVM_TPTP_LANE=vamp-lrg timeout 20 "$solver" --proof --wall=5 "$stage/input" > "$stage/out" 2> "$stage/log"
if grep -q '^tptp lane fmb' "$stage/log"; then exit 1; fi
echo 'Typed model search order, resume and theorem checks passed'
