#!/usr/bin/env bash
# The ground instances over the smallest terms (tools/atp_cli/herbrand.c,
# hol_ground.c): refutations with proofs that check, and no claim on clauses
# with a model.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

# solve NAME LANE STATUS: the problem in $d/input.
solve() {
  THVM_TPTP_LANE=$2 "$prover" --proof --wall=3 "$d/input" >"$d/out" 2>/dev/null || true
  grep -q "^% SZS status $3 " "$d/out" || { echo "$1: $(grep -m1 SZS "$d/out"), not $3"; exit 1; }
  if [[ $3 != GaveUp ]]; then
    THVM_PROOFCHECK_STRICT=1 timeout 13 "$checker" --check --szs "$d/out" >"$d/verdict" 2>"$d/why" || true
    grep -q VerifiedGood "$d/verdict" || { echo "$1: $(tail -1 "$d/why")"; exit 1; }
  fi
}

# Five terms c, f(c), .. make the two clauses contradictory.
cat > "$d/input" <<'END'
cnf(one,axiom,p(X) | p(f(X))).
cnf(two,negated_conjecture,~ p(X) | ~ p(f(f(X)))).
END
solve chain herbrand Unsatisfiable
cat > "$d/input" <<'END'
cnf(one,axiom,p(X) | p(f(X))).
cnf(two,negated_conjecture,~ p(X) | ~ p(f(X))).
END
solve alternation herbrand GaveUp
# Congruence: three values under an injection that misses one.
cat > "$d/input" <<'END'
cnf(cover,axiom,X = a | X = b | X = g(b)).
cnf(injective,axiom,f(X) != f(Y) | X = Y).
cnf(misses,negated_conjecture,f(X) != a).
END
solve pigeons herbrand Unsatisfiable
cat > "$d/input" <<'END'
fof(cover,axiom,! [X] : (X = a | X = b | X = g(b))).
fof(injective,axiom,! [X,Y] : (f(X) = f(Y) => X = Y)).
fof(onto,conjecture,? [X] : f(X) = a).
END
solve pigeons_fof herbrand Theorem

# The lane after others in one process.
cat > "$d/input" <<'END'
thf(r,type,r: $i > $i > $o).
thf(b,type,b: $i > $i > $o).
thf(inf,axiom,? [F: $i > $i] : (! [X: $i,Y: $i] : (((F @ X) = (F @ Y)) => (X = Y)) & ? [Z: $i] : ! [X: $i] : ((F @ X) != Z))).
thf(cover,axiom,! [X: $i,Y: $i] : ((X = Y) | (r @ X @ Y) | (b @ X @ Y))).
thf(red,axiom,! [X: $i,Y: $i,Z: $i] : ((X = Y) | (X = Z) | (Y = Z) | ~ (r @ X @ Y) | ~ (r @ X @ Z) | ~ (r @ Y @ Z))).
thf(blue,axiom,! [X: $i,Y: $i,Z: $i] : ((X = Y) | (X = Z) | (Y = Z) | ~ (b @ X @ Y) | ~ (b @ X @ Z) | ~ (b @ Y @ Z))).
END
solve ramsey "" Unsatisfiable
grep -q 'ho_no_model' "$d/out" || { echo "ramsey: another proof"; exit 1; }

# Two types: the cover of one says nothing of the other.
cat > "$d/types" <<'END'
thf(u,type,u: $tType).
thf(v,type,v: $tType).
thf(a1,type,a1: u).
thf(a2,type,a2: u).
thf(v1,type,v1: v).
thf(v2,type,v2: v).
thf(v3,type,v3: v).
thf(h,type,h: v > u).
thf(cover,axiom,! [X: u] : ((X = a1) | (X = a2))).
thf(distinct,axiom,(v1 != v2) & (v1 != v3) & (v2 != v3)).
END
{ cat "$d/types"; echo 'thf(g,conjecture,? [X: v, Y: v] : ((X != Y) & ((h @ X) = (h @ Y)))).'; } > "$d/input"
solve two_types hol-ground Theorem
{ cat "$d/types"; echo 'thf(g,conjecture,(h @ v1) = (h @ v2)).'; } > "$d/input"
solve two_types_open hol-ground GaveUp
# A closed abstraction is a constant.
cat > "$d/input" <<'END'
thf(s,type,s: ($i > $i) > $i).
thf(p,type,p: $i > $o).
thf(f,type,f: $i > $i).
thf(one,axiom,! [X: $i] : ((p @ X) | (p @ (f @ X)))).
thf(two,axiom,! [X: $i] : (~ (p @ X) | ~ (p @ (f @ (f @ X))))).
thf(three,axiom,p @ (s @ ^ [X: $i] : (f @ X))).
thf(g,conjecture,$false).
END
solve abstraction hol-ground Theorem
# FindProof runs the lanes before its own search.
env -u THVM_TPTP_LANE "$checker" --szs --proof --wall=5 "$d/input" >"$d/out" 2>/dev/null || true
grep -q '^% SZS status Theorem ' "$d/out" || { echo "FindProof: $(grep -m1 SZS "$d/out")"; exit 1; }
grep -q 'inference(ho_' "$d/out" || { echo "FindProof: another proof"; exit 1; }
echo "native_ground_terms: ok"
