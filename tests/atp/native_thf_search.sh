#!/usr/bin/env bash
# The higher-order search (src/hol/) and the checker of its proofs
# (tools/atp_cli/pc_hol.c): theorems are proved with proofs that check, open
# goals are not, and a proof with one wrong record is refused.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
prover=${2:-$root/bin/tptp_inproc}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8

verdict() {
  THVM_PROOFCHECK_STRICT=1 timeout 13 "$checker" --check --szs "$1" 2>"$d/why" | sed -n 's/^% SZS status \([A-Za-z]*\) .*/\1/p'
}

# solve NAME theorem|open: the problem in $d/input on every lane.
solve() {
  local lane proved=0 wall=2
  [[ $2 == open ]] || wall=8
  for lane in hol-base hol-deep hol-abs hol-lazy hol-ground hol-base,test=1 hol-deep,fluid=2; do
    THVM_TPTP_LANE=$lane "$prover" --proof --wall=$wall "$d/input" >"$d/out" 2>/dev/null || true
    grep -q '^% SZS status ' "$d/out" || { echo "$1: $lane died"; exit 1; }
    if grep -q '^% SZS status \(Theorem\|Unsatisfiable\)' "$d/out"; then
      [[ $2 == theorem ]] || { echo "$1: $lane proved an open goal"; exit 1; }
      [[ $(verdict "$d/out") == VerifiedGood ]] || { echo "$1: $lane: $(cat "$d/why")"; exit 1; }
      proved=1
    fi
  done
  [[ $2 == open || $proved == 1 ]] || { echo "$1: no lane proved it"; exit 1; }
}

cat > "$d/input" <<'END'
thf(g,conjecture,~ ? [F:$i>$i>$o] : ! [S:$i>$o] : ? [X:$i] : ((F @ X) = S)).
END
solve cantor theorem
# hol-deep runs out of clauses on it and starts over with more rules.
THVM_TPTP_LANE=hol-deep "$prover" --proof --wall=8 "$d/input" >"$d/out" 2>/dev/null || true
[[ $(verdict "$d/out") == VerifiedGood ]] || { echo "cantor: hol-deep: $(grep -m1 SZS "$d/out")"; exit 1; }
cat > "$d/input" <<'END'
thf(r,type,r:$i>$i>$o).
thf(a,axiom,! [X:$i] : ? [Y:$i] : (r @ X @ Y)).
thf(g,conjecture,? [F:$i>$i] : ! [X:$i] : (r @ X @ (F @ X))).
END
solve choice theorem
cat > "$d/input" <<'END'
thf(h,type,h:$o>$i).
thf(p,type,p:$o).
thf(q,type,q:$o).
thf(g,conjecture,(p <=> q) => ((h @ p) = (h @ q))).
END
solve boolean theorem
cat > "$d/input" <<'END'
thf(r,type,r:$i>$i>$o).
thf(a,axiom,! [X:$i] : ? [Y:$i] : (r @ X @ Y)).
thf(g,conjecture,? [Y:$i] : ! [X:$i] : (r @ X @ Y)).
END
solve swapped open
cat > "$d/input" <<'END'
thf(h,type,h:$o>$o).
thf(g,conjecture,! [X:$o] : ((h @ (h @ X)) = (h @ X))).
END
solve twice open
cat > "$d/input" <<'END'
thf(g,conjecture,? [F:$i>$i>$o] : ! [S:$i>$o] : ? [X:$i] : ((F @ X) = S)).
END
solve surjection open
# A function by cases: its test is a predicate known at two arguments only.
cat > "$d/cases" <<'END'
thf(c,type,c:$i).
thf(d,type,d:$i).
thf(ite,type,ite:$o>$i>$i>$i).
thf(t,axiom,! [U:$i,V:$i] : ((ite @ $true @ U @ V) = U)).
thf(e,axiom,! [U:$i,V:$i] : ((ite @ $false @ U @ V) = V)).
thf(n,axiom,c != d).
END
{ cat "$d/cases"; echo 'thf(g,conjecture,? [H:$i>$i] : (((H @ c) = d) & ((H @ d) = c))).'; } > "$d/input"
solve swap theorem
{ cat "$d/cases"; echo 'thf(g,conjecture,? [H:$i>$i] : (((H @ c) = d) & ((H @ c) = c))).'; } > "$d/input"
solve two_values open
# The same without a function in the problem that decides: the axiom of a
# witness gives one.
cat > "$d/input" <<'END'
thf(c,type,c:$i).
thf(d,type,d:$i).
thf(g,conjecture,? [H:$i>$i] : (((H @ c) = d) & ((H @ d) = c))).
END
solve swap_alone theorem
cat > "$d/input" <<'END'
thf(c,type,c:$i).
thf(d,type,d:$i).
thf(g,conjecture,? [H:$i>$i] : (((H @ c) = d) & ((H @ c) = c))).
END
solve two_values_alone open
# Every function of a coded domain has a fixed point: the equation of the code
# is used from its small side, on a function that is not yet known.
cat > "$d/input" <<'END'
thf(t,type,t:$i>$i>$i).
thf(h,type,h:($i>$i)>$i).
thf(f,type,f:$i>$i).
thf(a,axiom,! [G:$i>$i] : ((t @ (h @ G)) = G)).
thf(g,conjecture,? [N:$i] : ((f @ N) = N)).
END
solve fixed_point theorem
# Rewriting with the axiom takes the hypothesis to itself: the instance of an
# equation that applies a variable need not get smaller.
cat > "$d/input" <<'END'
thf(app,type,app:$i>$i>$i).
thf(lam,type,lam:($i>$i)>$i).
thf(p,type,p:$i>$o).
thf(c,type,c:$i).
thf(beta,axiom,! [F:$i>$i,X:$i] : ((app @ (lam @ F) @ X) = (F @ X))).
thf(omega,axiom,p @ (app @ (lam @ ^ [X:$i] : (app @ X @ X)) @ (lam @ ^ [X:$i] : (app @ X @ X)))).
thf(g,conjecture,p @ c).
END
solve omega open
# Problems that some first-order encoding could get wrong.
for name in bools_differ lift_free_var choice_empty description_multiple ho_skolem_false partial_false \
            abs_closure_false abs_induction_false lam_instance_false poly_general_false; do
  cp "$root/tests/atp/data/thf/$name.p" "$d/input"
  solve "$name" open
done

# A proof by hand with every kind of record.
cat > "$d/input" <<'END'
thf(p_type,type,p:$i>$o).
thf(q_type,type,q:$i>$o).
thf(r_type,type,r:$i>$i>$o).
thf(e_type,type,e:$i>$o).
thf(e_def,definition,e = (^ [X:$i] : ? [Y:$i] : (r @ X @ Y))).
thf(total,axiom,! [X:$i] : (e @ X)).
thf(either,axiom,! [X:$i,Y:$i] : ((p @ X) | (q @ Y))).
thf(shared,axiom,! [X:$i] : ((p @ X) | (q @ X))).
thf(left,axiom,! [X:$i,Y:$i] : ((r @ X @ Y) => ~ (p @ X))).
thf(goal,conjecture,! [X:$i] : (q @ X)).
END
cat > "$d/good" <<'END'
thf(a0,definition,(e = (^ [X:$i] : ? [Y:$i] : (r @ X @ Y))),file('input',e_def)).
thf(a1,axiom,(! [X:$i] : (e @ X)),file('input',total)).
thf(a2,axiom,(! [X:$i,Y:$i] : ((p @ X) | (q @ Y))),file('input',either)).
thf(a3,axiom,(! [X:$i,Y:$i] : ((r @ X @ Y) => ~ (p @ X))),file('input',left)).
thf(a4,conjecture,(! [X:$i] : (q @ X)),file('input',goal)).
thf(n4,negated_conjecture,(~ (! [X:$i] : (q @ X))),inference(negated_conjecture,[status(cth)],[a4])).
thf(u1,plain,(! [X:$i] : ? [Y:$i] : (r @ X @ Y)),inference(ho_unfold,[status(thm)],[a1,a0])).
thf(sk1_type,type,sk1:$i>$i).
thf(k1,definition,(! [X0:$i] : ((? [Y:$i] : (r @ X0 @ Y)) => (r @ X0 @ (sk1 @ X0)))),introduced(definition,[new_symbols(skolem,[sk1])])).
thf(sk2_type,type,sk2:$i).
thf(k2,definition,((? [X:$i] : (~ (q @ X))) => (~ (q @ sk2))),introduced(definition,[new_symbols(skolem,[sk2])])).
thf(c1,plain,(! [X0:$i] : (r @ X0 @ (sk1 @ X0))),inference(ho_clausify,[status(thm),instance($thf((^ [X:$i] : ? [Y:$i] : (r @ X @ Y))),$thf(X0))],[u1,k1:[bind(X0,$thf(X0))]])).
thf(c2,plain,(~ (q @ sk2)),inference(ho_clausify,[status(thm)],[n4,k2])).
thf(c3,plain,(! [X0:$i,X1:$i] : ((p @ X0) | (q @ X1))),inference(ho_clausify,[status(thm),instance($thf((^ [X:$i] : ! [Y:$i] : ((p @ X) | (q @ Y)))),$thf(X0)),instance($thf((^ [Y:$i] : ((p @ X0) | (q @ Y)))),$thf(X1))],[a2])).
thf(c4,plain,(! [X0:$i,X1:$i] : ((~ (r @ X0 @ X1)) | (~ (p @ X0)))),inference(ho_clausify,[status(thm),instance($thf((^ [X:$i] : ! [Y:$i] : ((r @ X @ Y) => ~ (p @ X)))),$thf(X0)),instance($thf((^ [Y:$i] : ((r @ X0 @ Y) => ~ (p @ X0)))),$thf(X1))],[a3])).
thf(sp0_type,type,sp0:$o).
thf(d0,definition,(sp0 = (! [X0:$i] : (p @ X0))),introduced(definition,[new_symbols(naming,[sp0])])).
thf(sp1_type,type,sp1:$o).
thf(d1,definition,(sp1 = (! [X0:$i] : (q @ X0))),introduced(definition,[new_symbols(naming,[sp1])])).
thf(s3,plain,(sp0 | sp1),inference(ho_split,[status(thm)],[c3:[bind(X0,$thf(W0_0)),bind(X1,$thf(W1_0))],d0,d1])).
thf(c5,plain,(! [X0:$i] : ((p @ X0) | (~ sp0))),inference(ho_component,[status(thm)],[d0:[bind(X0,$thf(X0))]])).
thf(c6,plain,(! [X0:$i] : ((q @ X0) | (~ sp1))),inference(ho_component,[status(thm)],[d1:[bind(X0,$thf(X0))]])).
thf(c7,plain,(~ sp1),inference(ho_resolution,[status(thm)],[c6:[bind(X0,$thf(sk2))],c2])).
thf(c8,plain,(! [X0:$i] : ((~ (r @ X0 @ (sk1 @ X0))) | (~ sp0))),inference(ho_resolution,[status(thm)],[c5:[bind(X0,$thf(X0))],c4:[bind(X0,$thf(X0)),bind(X1,$thf((sk1 @ X0)))]])).
thf(c9,plain,(~ sp0),inference(ho_resolution,[status(thm)],[c8:[bind(X0,$thf(sk2))],c1:[bind(X0,$thf(sk2))]])).
thf(c10,plain,$false,inference(ho_no_model,[status(thm)],[s3,c7,c9])).
END
[[ $(verdict "$d/good") == VerifiedGood ]] || { echo "the proof by hand: $(cat "$d/why")"; exit 1; }

# refuse NAME SED: the proof with one change.
refuse() {
  sed "$2" "$d/good" >"$d/bad"
  if cmp -s "$d/good" "$d/bad"; then
    echo "$1: nothing changed"
    exit 1
  fi
  case $(verdict "$d/bad") in
    VerifiedBad | Unknown) ;;
    *) echo "accepted: $1"; exit 1 ;;
  esac
}
refuse "an axiom that the problem lacks" '/^thf(a2,/s/(q @ Y)/(q @ X)/'
refuse "the conjecture as an axiom" 's/^thf(a4,conjecture/thf(a4,axiom/'
refuse "the conjecture as a premise" '/^thf(c2,/s/\[n4,k2\]/[a4,k2]/'
refuse "a conjecture that is not negated" '/^thf(n4,/s/(~ (! \[X:$i\] : (q @ X)))/(! [X:$i] : (q @ X))/'
refuse "another negated conjecture" '/^thf(n4,/s/(~ (! \[X:$i\] : (q @ X)))/(! [X:$i] : (~ (q @ X)))/'
refuse "a witness without its argument" 's/sk1:$i>$i/sk1:$i/; s/(sk1 @ X0)/sk1/g'
refuse "a witness for another variable" '/^thf(k1,/s/(r @ X0 @ (sk1 @ X0))/(r @ (sk1 @ X0) @ X0)/'
refuse "a witness of two formulas" '/^thf(sk2_type/d; s/sk2/(sk1 @ sk1)/g'
refuse "a symbol of the problem as a witness" '/^thf(k2,/s/new_symbols(skolem,\[sk2\])/new_symbols(skolem,[q])/'
refuse "an unfolding of no definition" '/^thf(u1,/s/\[a1,a0\]/[a1]/'
refuse "another unfolding" '/^thf(u1,/s/(r @ X @ Y)/(r @ Y @ X)/'
refuse "a definition by itself" '/^thf(d1,/s/(! \[X0:$i\] : (q @ X0))/(~ sp1)/'
refuse "a definition of a problem symbol" '/^thf(d1,/s/.*/thf(d1,definition,(q = (^ [X0:$i] : $true)),introduced(definition,[new_symbols(naming,[q])]))./'
refuse "a name of two clauses" '/^thf(d1,/s/sp1/sp0/g'
refuse "a split of parts that share a variable" "s/^thf(a2.*/thf(a2,axiom,(! [X:\$i] : ((p @ X) | (q @ X))),file('input',shared))./; /^thf(c3,/s/,X1:\$i//; /^thf(c3,/s/X1/X0/; /^thf(s3,/s/,bind(X1,\$thf(W1_0))//"
refuse "one witness for two parts" '/^thf(s3,/s/W1_0/W0_0/'
refuse "a part without its assumption" '/^thf(c5,/s/ | (~ sp0)//'
refuse "a resolvent of another clause" '/^thf(c9,/s/c1:\[bind(X0,$thf(sk2))\]/c2/'
refuse "a constant for a variable" '/^thf(c8,/s/(sk1 @ X0))) | /(sk1 @ sk2))) | /'
refuse "clauses with a model" '/^thf(c10,/s/\[s3,c7,c9\]/[s3,c7]/'
refuse "no contradiction" '/^thf(c10,/d'
refuse "a rule without a name" '/^thf(c9,/s/ho_resolution/resolution/'
refuse "a choice of the wrong value" '/^thf(c1,/i\
thf(x1,axiom,(! [P:$i>$o,X:$i] : ((P @ X) => (P @ (@+ [Y:$i] : (~ (P @ Y)))))),introduced(axiom_of_choice,[])).'

echo "native_thf_search: ok"
