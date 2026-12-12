#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

cat >"$stage/input" <<'INPUT'
tff(value_type,type,value:$tType).
tff(a_type,type,a:value).
tff(p_type,type,p:value>$o).
tff('source-case',axiom,p(a)).
tff(source_case,axiom,~p(a)).
tff('goal-case',conjecture,p(a)).
INPUT
cat >"$stage/proof.p" <<'PROOF'
fof(f0,axiom,p(a),file('input','source-case')).
fof(f1,conjecture,p(a),file('input','goal-case')).
fof(f2,negated_conjecture,~p(a),inference(negated_conjecture,[status(cth)],[f1])).
cnf(f3,plain,p(a),inference(cnf_transformation,[status(esa)],[f0])).
cnf(f4,plain,~p(a),inference(cnf_transformation,[status(esa)],[f2])).
cnf(f5,plain,$false,inference(resolution,[status(thm)],[f3,f4])).
PROOF

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
}

check proof VerifiedGood
sed "s/'source-case'/source_case/" "$stage/proof.p" >"$stage/aliased.p"
check aliased Unknown
sed "s/'source-case'/'different-case'/" "$stage/proof.p" >"$stage/missing.p"
check missing Unknown

cp "$stage/input" "$stage/input.original"
sed '/^tff(source_case,/d; s/source-case/source_case/; s/goal-case/goal_case/' "$stage/input.original" >"$stage/input"
sed 's/source-case/source_case/; s/goal-case/goal_case/' "$stage/proof.p" >"$stage/ordinary.p"
check ordinary VerifiedGood

sed "/^tff('source-case',/s/p(a)/~p(a)/" "$stage/input.original" >"$stage/input"
check proof Unknown

echo 'strict TFF source citations with quoted hyphens: ok'
