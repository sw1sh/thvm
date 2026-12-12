#!/usr/bin/env bash
set -euo pipefail
checker=${1:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1
cat > "$tmp/original.p" <<'INPUT'
cnf(target,axiom,~p(a) | q(f(a))).
cnf(side,axiom,~p(X) | f(X)=X).
cnf(unrelated,axiom,~p(X) | f(X)=b).
cnf(p_true,axiom,p(a)).
cnf(q_false,axiom,~q(a)).
INPUT
awk -v path="$tmp/original.p" -F'[(),]' '
  { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), path, $2 }
' "$tmp/original.p" > "$tmp/leaves"
{
  cat "$tmp/leaves"
  cat <<'PROOF'
cnf(rewritten,plain,~p(a) | q(a),inference(subsumption_demodulation,[status(thm)],[target,side])).
cnf(derived,plain,q(a),inference(resolution,[status(thm)],[rewritten,p_true])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[derived,q_false])).
PROOF
} > "$tmp/ok.proof"
sed 's/\[target,side\]/[side,target]/' "$tmp/ok.proof" > "$tmp/reversed.proof"
sed 's/\[target,side\]/[target,unrelated]/' "$tmp/ok.proof" > "$tmp/wrong-parent.proof"
sed 's/\[target,side\]/[target]/' "$tmp/ok.proof" > "$tmp/no-side.proof"
sed 's/rewritten,plain,~p(a) | q(a)/rewritten,plain,q(a)/' "$tmp/ok.proof" > "$tmp/lost-guard.proof"

check() {
  local name=$1
  timeout 12 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
}
for name in ok reversed; do
  check "$name"
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  grep -Eq '^PCDBG step=rewritten rule=[0-9]+ verdict=VALID why=entailment confirmed$' "$tmp/$name.check"
done
for name in wrong-parent no-side lost-guard; do
  check "$name"
  grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/$name.check"
done

cp "$tmp/wrong-parent.proof" "$tmp/bounded.proof"
THVM_PROOFCHECK_CAP=1 check bounded
grep -q '^% SZS status Unknown ' "$tmp/bounded.check"
grep -Eq '^PCDBG step=rewritten rule=[0-9]+ verdict=UNKNOWN why=entailment could not be established$' "$tmp/bounded.check"

echo 'strict subsumption demodulation: ok'
