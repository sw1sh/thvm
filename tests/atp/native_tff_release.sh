#!/usr/bin/env bash
# The embedded equality proof must cite the released Horn unit, even when
# the uncanonicalized proof prints that unit under a new variable name.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
cli=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$root/tests/atp/data/tff/release_leaf.p" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
export THVM_ATP_SCHED_MAX_PAR=1
check() {
  timeout 14 "$cli" --szs --check "$stage/$1.proof" > "$stage/$1.log" 2>&1
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.log" || { tail -9 "$stage/$1.log"; exit 1; }
}
for mode in 0 1; do
  timeout 12 "$cli" --proof --szs --wall=6 --fof-sat=0 --canon-input="$mode" "$stage/input" > "$stage/$mode.out" 2> "$stage/$mode.trace"
  grep -q '^% SZS status Theorem ' "$stage/$mode.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$stage/$mode.out" > "$stage/$mode.proof"
  grep -Fq 'inference(hyper_resolution, [status(thm)], [hi1, hi2, hi0])' "$stage/$mode.proof"
  if grep -Eq '^cnf\(.*file\(' "$stage/$mode.proof"; then exit 1; fi
  check "$mode" VerifiedGood
done
reject() {
  sed "$2" "$stage/0.proof" > "$stage/$1.proof"
  if cmp -s "$stage/0.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject helper '/^cnf(hi0,/s/= X1/= X2/'
reject helper_input '/^cnf(hi0,/s/ifeq(X0,X0/ifeq(X0,X1/'
reject helper_arity '/^cnf(hi0,/s/,X2)/)/'
reject helper_info '/^cnf(hi0,/s/introduced(definition)/introduced(definition,[])/'
reject helper_role '/^cnf(hi0,/s/, axiom,/, plain,/'
reject alias '/^cnf(hi1,/s/m(X1,X2)/m(X1,X0)/'
reject surplus_skolem '/^fof(f0_nnf,/s/status(thm)/status(thm),new_symbols(skolem,[bogus])/'
reject wrong_fact '/^cnf(hi2,/s/r(sk0,sk1)/r(sk1,sk0)/'
reject wrong_goal '/^cnf(goal_0,/s/m(sk1,sk2)/m(sk0,sk2)/'
reject wrong_role '/^cnf(hi2,/s/negated_conjecture/axiom/'
reject wrong_status '/^cnf(hi1,/s/status(esa)/status(thm)/'
reject no_helper '/inference(hyper_resolution,/s/, hi0//'
reject unknown '/inference(hyper_resolution,/s/hyper_resolution/something/'
reject hyper_fact '/inference(hyper_resolution,/s/hi2/hi1/'
reject inconsistent_var '/inference(hyper_resolution,/s/m(sk1,X0)/m(sk1,X1)/'
reject specialized '/inference(hyper_resolution,/s/X0/sk2/g'
reject oriented '/inference(orient,/s/m(sk0,X0)/m(sk1,X0)/'
reject rewrite '/inference(rw,/s/true != true/true != sk0/'
reject close '/inference(trivial_inequality_removal,/s/g0_0/goal_0/'
reject reused '/^cnf(hi2,/s/(hi2,/(hi1,/'
reject witness '/^fof(f1_sk,/s/\[sk0,sk1,sk2\]/[sk1,sk0,sk2]/'
sed '/^tff(compat,/s/m(Y,Z)/m(Z,Y)/' "$root/tests/atp/data/tff/release_leaf.p" > "$stage/input"
cp "$stage/0.proof" "$stage/changed.proof"
check changed Unknown
for reserved in true ifeq; do
  cp "$root/tests/atp/data/tff/release_leaf.p" "$stage/input"
  printf 'tff(extra,type,%s: s).\n' "$reserved" >> "$stage/input"
  cp "$stage/0.proof" "$stage/$reserved.proof"
  check "$reserved" Unknown
done
