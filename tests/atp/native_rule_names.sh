#!/usr/bin/env bash
# The ProoVer profile verifies semantic claims even with foreign rule names.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=8
cat > "$d/input" <<'EOF'
cnf(left,axiom,p(a)).
cnf(right,axiom,~p(a)).
EOF
cat > "$d/ok.p" <<'EOF'
cnf(l,axiom,p(a),file('input',left)).
cnf(r,axiom,~p(a),file('input',right)).
cnf(close,plain,$false,inference(resolution,[status(thm)],[l,r])).
EOF
check() {
  THVM_PROOFCHECK_STRICT=$1 timeout 13 "$checker" --check --szs "$d/$2.p" > "$d/$1-$2.log" 2>&1
  grep -Eq "^% SZS status ($3) " "$d/$1-$2.log" || { tail -7 "$d/$1-$2.log"; exit 1; }
}
check 1 ok VerifiedGood
check native ok VerifiedGood
sed 's/status(thm)/status(esa)/' "$d/ok.p" > "$d/esa.p"
check native esa Unknown
sed 's/status(thm)/status(thm),status(cth)/' "$d/ok.p" > "$d/mixed.p"
check native mixed Unknown
sed 's/close,plain/close,axiom/' "$d/ok.p" > "$d/role.p"
check native role Unknown
sed 's/resolution/orient/' "$d/ok.p" > "$d/shape.p"
check native shape Unknown
cp "$d/ok.p" "$d/early.p"
printf "cnf(again,axiom,p(a),file('input',left)).\n" >> "$d/early.p"
check native early Unknown
sed 's/resolution/foreign_step/' "$d/ok.p" > "$d/name.p"
check 1 name VerifiedGood
check native name Unknown
grep -Fq 'unsupported native inference' "$d/native-name.log"
sed 's/resolution/resolution(extra)/' "$d/ok.p" > "$d/compound.p"
check native compound Unknown
sed 's/resolution/"resolution"/' "$d/ok.p" > "$d/string.p"
cp "$d/input" "$d/orig"
check native string Unknown
cat > "$d/input" <<'EOF'
fof(ax,axiom,~p(a)).
fof(query,conjecture,p(a)).
EOF
cat > "$d/positive.p" <<'EOF'
fof(a,axiom,~p(a),file('input',ax)).
fof(g,conjecture,p(a),file('input',query)).
fof(n,negated_conjecture,p(a),inference(nnf_transformation,[status(thm)],[g])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[a,n])).
EOF
check 1 positive 'Unknown|VerifiedBad'
sed '/^fof(n,/s/negated_conjecture/plain/; /^fof(n,/s/status(thm)/status(cth),status(thm)/' \
  "$d/positive.p" > "$d/positive-two.p"
check 1 positive-two 'Unknown|VerifiedBad'
sed '/^fof(n,/s/nnf_transformation/instantiate/; /^fof(n,/s/status(thm)/status(cth)/' \
  "$d/positive.p" > "$d/positive-instance.p"
check 1 positive-instance 'Unknown|VerifiedBad'
sed 's/g,conjecture,p(a),file(.input.,query)/g,conjecture,~p(a),inference(nnf_transformation,[status(thm)],[a])/; /^fof(n,/s/nnf_transformation/negated_conjecture/; /^fof(n,/s/status(thm)/status(cth)/' \
  "$d/positive.p" > "$d/derived.p"
check 1 derived 'Unknown|VerifiedBad'

# A foreign cth claim still goes through explicit negation equivalence.
printf 'fof(ax,axiom,~p(a)).\nfof(query,conjecture,~p(a)).\n' > "$d/input"
sed 's/g,conjecture,p/g,conjecture,~p/; /^fof(n,/s/nnf_transformation/other_prover/; /^fof(n,/s/status(thm)/status(cth)/' \
  "$d/positive.p" > "$d/foreign-neg.p"
check 1 foreign-neg VerifiedGood
cp "$d/orig" "$d/input"
sed "s/resolution/'resolution'/" "$d/ok.p" > "$d/quote.p"
check native quote Unknown
sed 's/\[l,r\]/[l,l]/' "$d/ok.p" > "$d/parent.p"
check native parent 'Unknown|VerifiedBad'
sed 's/\[l,r\]/[l,gone]/' "$d/ok.p" > "$d/dangling.p"
check native dangling 'Unknown|VerifiedBad'
sed 's/\[l,r\]/[l,r],extra/' "$d/ok.p" > "$d/info.p"
check native info Unknown
sed 's/status(thm)/status(thm),status(thm)/' "$d/ok.p" > "$d/twice.p"
check native twice Unknown
sed 's/status(thm)/status(thm(extra))/' "$d/ok.p" > "$d/tags.p"
check native tags Unknown
sed "s/status(thm)/status('thm')/" "$d/ok.p" > "$d/literal.p"
check native literal Unknown
sed 's/\[l,r\]))\./[l,r]),[])./' "$d/ok.p" > "$d/extra-info.p"
check native extra-info Unknown
sed 's/,left))\./,left(other)))./' "$d/ok.p" > "$d/compound-leaf.p"
check native compound-leaf Unknown
sed 's/,left))\./,left,other))./' "$d/ok.p" > "$d/extra-leaf.p"
check native extra-leaf Unknown
cp "$d/ok.p" "$d/tail.p"
printf '\0cnf(extra,plain,$false,inference(missing,[status(thm)],[l])).\n' >> "$d/tail.p"
check native tail Unknown
printf 'cnf(left,axiom,p(b)).\ncnf(right,axiom,~p(a)).\n' > "$d/input"
check native ok 'Unknown|VerifiedBad'
# Neither a role annotation nor mixed status makes a positive copy a negation.
cat > "$d/input" <<'EOF'
fof(ax,axiom,~p(a)).
fof(query,conjecture,p(a)).
EOF
cat > "$d/rolecopy.p" <<'EOF'
fof(a,axiom,~p(a),file('input',ax)).
fof(g,conjecture,p(a),file('input',query)).
fof(n,negated_conjecture,p(a),inference(nnf_transformation,[status(thm)],[g])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[a,n])).
EOF
check native rolecopy 'Unknown|VerifiedBad'
sed '/^fof(n,/s/negated_conjecture/plain/; /^fof(n,/s/status(thm)/status(cth),status(thm)/' \
  "$d/rolecopy.p" > "$d/statuscopy.p"
check native statuscopy 'Unknown|VerifiedBad'
cat > "$d/promote.p" <<'EOF'
fof(a,axiom,~p(a),file('input',ax)).
fof(g,conjecture,~p(a),inference(nnf_transformation,[status(thm)],[a])).
fof(n,negated_conjecture,p(a),inference(negated_conjecture,[status(cth)],[g])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[a,n])).
EOF
check native promote 'Unknown|VerifiedBad'
sed 's/query,conjecture,p/query,conjecture,~p/' "$d/input" > "$d/positive"
mv "$d/positive" "$d/input"
sed "s/inference(nnf_transformation,\[status(thm)\],\[a\])/file('input',query)/" \
  "$d/promote.p" > "$d/real.p"
check native real VerifiedGood
sed 's/status(cth)/status(thm)/' "$d/real.p" > "$d/wrong-status.p"
check native wrong-status 'Unknown|VerifiedBad'
sed 's/\[g\]/[g,a]/' "$d/real.p" > "$d/extra.p"
check native extra 'Unknown|VerifiedBad'
echo 'Strict native rule vocabulary and semantic compatibility passed'
