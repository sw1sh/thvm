#!/usr/bin/env bash
# A Boolean refutation can cite more clauses than one first-order step.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=12 THVM_PROOFCHECK_DBG=1
check() {
  timeout -k 2 17 "$checker" --check --szs proof > status 2> log
  grep -Eq "^% SZS status ($1) " status || { tail -7 log >&2; cat status >&2; exit 1; }
}
cat > input <<'EOF'
cnf(seed,axiom,p(a)).
cnf(deny,negated_conjecture,~p(a)).
EOF
cat > prefix <<'EOF'
cnf(a,axiom,p(a),file('input',seed)).
cnf(b,negated_conjecture,~p(a),file('input',deny)).
fof(sd,definition,(s <=> p(a)),introduced(definition,[new_symbols(naming,[s])],[avatar_definition])).
cnf(sc,plain,(p(a) | ~s),inference(avatar_component_clause,[status(thm)],[sd])).
cnf(branch,plain,~s,inference(resolution,[status(thm)],[b,sc])).
cnf(neg,plain,~s,inference(avatar_contradiction_clause,[status(thm)],[branch])).
EOF
build() {
  cat prefix
  awk -v n="$1" 'BEGIN{
    for(i=1;i<n;i++) printf "cnf(sp%d,plain,s,inference(avatar_split_clause,[status(thm)],[a,sd])).\n",i
    printf "cnf(end,plain,$false,inference(avatar_sat_refutation,[status(thm)],["
    for(i=1;i<n;i++) printf "sp%d,",i
    print "neg]))."
  }'
}
for size in 1024 1025 1405; do
  build "$size" > proof
  check VerifiedGood
  if [[ $size -gt 1024 ]];then
    grep -q 'large Boolean conflict' log
  fi
done
cp proof good
THVM_PROOFCHECK_STRICT=1 check VerifiedGood
# The derivation still contains the contradiction. Only its citation changes.
sed '$s/,neg]/,sp1]/' good > proof
check 'Unknown|VerifiedBad'
sed '$s/,neg]/,absent]/' good > proof
check 'Unknown|VerifiedBad'
sed '$s/],\[sp1/],[a/' good > proof
check 'Unknown|VerifiedBad'
sed '$s/status(thm)/status(esa)/' good > proof
check 'Unknown|VerifiedBad'
sed '$s/avatar_sat_refutation/resolution/' good > proof
check 'Unknown|VerifiedBad'
sed 's/sp8,plain,s,/sp8,plain,~s,/' good > proof
check 'Unknown|VerifiedBad'
build 8193 > proof
check 'Unknown|VerifiedBad'
echo 'Large untyped AVATAR closure and corrupted citations passed'
