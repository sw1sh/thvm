#!/usr/bin/env bash
# Legacy checking cannot authenticate a translation of a typed file leaf.
set -euo pipefail
stage=$(mktemp -d)
trap 'rm -r -- "$stage"' EXIT
checker=${1:-bin/FindProof}
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8

cat > "$stage/base.p" <<'PROOF'
fof(ax,axiom,p(a),file('input',ax)).
fof(goal,conjecture,p(a),inference(theory_normalization,[status(thm)],[file('input',goal)])).
fof(neg,negated_conjecture,~p(a),inference(negated_conjecture,[status(cth)],[goal])).
cnf(a,plain,p(a),inference(cnf_transformation,[status(thm)],[ax])).
cnf(b,plain,~p(a),inference(cnf_transformation,[status(thm)],[neg])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[a,b])).
PROOF
check() {
  local name=$1 expected=$2
  THVM_PROOFCHECK_STRICT=0 timeout 12 "$checker" --check --szs "$stage/$name.p" > "$stage/$name.log"
  grep -q "^% SZS status $expected " "$stage/$name.log" || { cat "$stage/$name.log";exit 1; }
}
check base Unknown
sed 's/status(cth)/status(thm)/' "$stage/base.p" > "$stage/status.p"
check status VerifiedBad
sed 's/fof(neg,negated_conjecture/fof(neg,plain/' "$stage/base.p" > "$stage/role.p"
check role VerifiedBad
sed "s/file('input',goal)/file('input',goal),ax/" "$stage/base.p" > "$stage/extra.p"
check extra VerifiedBad
sed 's/theory_normalization/other_inference/' "$stage/base.p" > "$stage/other.p"
check other VerifiedBad
sed 's/inference(negated_conjecture,\[status(cth)\]/inference(nnf_transformation,[status(thm)]/' \
  "$stage/base.p" > "$stage/positive.p"
check positive VerifiedBad
sed 's/^fof(neg,negated_conjecture,~p(a)/fof(neg,negated_conjecture,p(a)/' \
  "$stage/base.p" > "$stage/wrong.p"
check wrong VerifiedBad
sed "s/^fof(goal,.*/fof(goal,conjecture,p(a),file('input',goal))./" "$stage/base.p" > "$stage/direct.p"
check direct VerifiedGood
echo 'typed conjecture and proof-text checks passed'
