#!/usr/bin/env bash
# The ground instances over the smallest terms (tools/atp_cli/herbrand.c):
# refutations with proofs that check, and no claim on clauses with a model.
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

echo "native_ground_terms: ok"
