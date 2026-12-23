#!/usr/bin/env bash
# Eliminate a shared open endpoint without adding universal order axioms.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/real-bounds
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=80
cfg=cfg:select=15,avatar=1,cnf=2,sup=1,sine=-1,tha=1,awr=1:1024
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 11 "$solver" --proof --wall=6 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TP|TN|TG)\]' "$stage/$1.trace" > "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  grep ' steps ' "$stage/$1.trace"
  grep '^% SZS status' "$stage/$1.out"
}
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -9 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$stage/${3:-enabled}.proof" > "$stage/$1.proof"
  if cmp -s "$stage/$1.proof" "$stage/${3:-enabled}.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
cp "$fixture/input" "$stage/input"
run default ''
run off ,bound_res=0
run integer ,bound_res=1
cmp "$stage/default.search" "$stage/off.search"
cmp "$stage/default.search" "$stage/integer.search"
grep -q '^% SZS status Timeout ' "$stage/default.out"
run enabled ,bound_res=2
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -Fq 'inference(theory_instantiation, [status(thm)], [c0, theory(arithmetic)])' "$stage/enabled.proof"
erased enabled.proof erased/real-bounds-enabled.proof
check enabled VerifiedGood
grep -Fq 'rule=theory_instantiation verdict=VALID' "$stage/enabled.check"
reject wrong_term '/inference(theory_instantiation,/s/real_product(real_47_93,c)/c/'
reject wrong_polarity '/inference(theory_instantiation,/s/~real_less/real_less/'
reject wrong_citation '/inference(theory_instantiation,/s/\[c0,/[c1,/'
reject missing_theory '/inference(theory_instantiation,/s/, theory(arithmetic)//'
reject wrong_elimination '/inference(theory_instantiation,/s/theory_instantiation/evaluation/'
reject wrong_rule '/inference(theory_instantiation,/s/theory_instantiation/mystery/'

# Mirror the bounds and bind the eliminated variable on the left.
cat > "$stage/input" <<'PROBLEM'
tff(c_type,type,c: $real).
tff(d_type,type,d: $real).
tff(threshold,axiom, ! [X:$real] : (~ $less(X,c) | $less(X,d))).
tff(ordered,conjecture,~ $less(d,c)).
PROBLEM
run mirror ,bound_res=2
grep -Fq 'inference(theory_instantiation,' "$stage/mirror.proof"
check mirror VerifiedGood
reject different_bound '/inference(arithmetic_tautology,/s/less(d,c)/less(c,d)/' mirror
reject not_strict '/inference(arithmetic_tautology,/s/~ (\$less(d,c))/\$less(d,c)/' mirror
reject wrong_sort '/^tff(c0,/s/X0:\$real/X0:$int/' mirror
reject mirror_order '/inference(theory_instantiation,/s/less(d,c)/less(c,d)/' mirror

# A second variable is shared by the new bound and a surviving literal.
cat > "$stage/input" <<'PROBLEM'
tff(c_type,type,c: $real).
tff(u_type,type,u: $real).
tff(p_type,type,p: $real > $o).
tff(threshold,axiom, ! [X:$real,Y:$real] : (~ $less(Y,X) | $less(c,X) | p(Y))).
tff(side,axiom, ~p(u)).
tff(ordered,conjecture,~ $less(u,c)).
PROBLEM
run guarded ,bound_res=2
grep -Fq 'inference(theory_instantiation,' "$stage/guarded.proof"
check guarded VerifiedGood
reject missing_side '/inference(theory_instantiation,/s/ | p(X0)//' guarded
reject detached '/inference(theory_instantiation,/s/p(X0)/p(u)/' guarded
reject captured '/^tff(c0,/s/p(X1)/p(X0)/' guarded
reject mixed_step '/inference(theory_instantiation,/s/X0:\$real/X0:$int/' guarded

# When the pivot occurs again, leave the original clause to resolution.
sed 's/p(Y)/p(X)/' "$stage/input" > "$stage/extra"
cp "$stage/extra" "$stage/input"
run extra ,bound_res=2
if grep -Fq 'inference(theory_instantiation,' "$stage/extra.proof"; then
  exit 1
fi
check extra VerifiedGood
reject dropped_predicate '/inference(evaluation,/s/ | p(X0)//' extra
reject lone_as_shared '/inference(evaluation,/s/evaluation/theory_instantiation/' extra
reject false_asymmetry '/inference(arithmetic_tautology,/s/less(c,u)/less(u,c)/' extra

cat > "$stage/input" <<'PROBLEM'
tff(c_type,type,c: $real).
tff(p_type,type,p: $o).
tff(threshold,axiom, ! [X:$real] : (~ $less(0.0,X) | $less($product(47.0,c),$product(93.0,X)) | p)).
tff(side,axiom, ~p).
tff(ordered,conjecture,~ $less(0.0,c)).
PROBLEM
run split ,bound_res=2
erased split.proof erased/real-bounds-split.proof
grep -Fq '~spl0), inference(theory_instantiation,' "$stage/split.proof"
check split VerifiedGood
reject missing_guard '/inference(theory_instantiation,/s/ | ~spl0//' split
reject wrong_guard '/inference(theory_instantiation,/s/~spl0/~spl1/' split
reject broken_split '/inference(avatar_sat_refutation,/s/ssp0, //' split
sed 's/47\.0/-47.0/' "$fixture/input" > "$stage/input"
run negative ,bound_res=2
grep -q '^% SZS status Timeout ' "$stage/negative.out"
