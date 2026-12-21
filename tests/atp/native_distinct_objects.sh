#!/usr/bin/env bash
# The two objects must occur in the loaded problem, with distinct spelling.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout 14 "$checker" --check --szs proof.p > log 2>&1
    grep -Eq "^% SZS status ($1) " log || { cat proof.p >&2; tail -15 log >&2; exit 1; }
  done
}
deny() {
  check 'Unknown|VerifiedBad'
}
write() {
  echo "fof(eq,axiom,($1 = $2))." > input
  cat > proof.p <<EOF
% SZS output start Proof for input
fof(a,axiom,($1 = $2),file('input',eq)).
fof(d,axiom,($2 != $1),introduced(theory,[distinctness_axiom],[])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[a,d])).
% SZS output end Proof for input
EOF
}
write '"red"' '"blue"'
check VerifiedGood
grep -q 'why=distinct objects from the problem' log
cp proof.p base
for edit in 's/distinctness_axiom/another_rule/' 's/theory,/other,/' \
  's/distinctness_axiom]/distinctness_axiom,another]/' 's/,\[\]))/,[a]))/' \
  's/d,axiom/d,plain/' 's/fof(d,/cnf(d,/' 's/ != / = /' \
  's/,\[\]))/,[]),[foo])/' 's/"blue" !=/"other" !=/' ; do
  sed "$edit" base > proof.p
  ! cmp -s base proof.p || exit 1
  deny
done
write '""' '"a,.)%[b]/*a*/"'
check VerifiedGood
write '"alpha\"b"' '"alpha\\b"'
check VerifiedGood
write '"a"' '"a"'
deny
write 'a' 'b'
deny
write "'a'" "'b'"
deny
write '"a"' '"b"'
sed 's/"a" =/"c" =/' input > changed
mv changed input
deny
write "'\"a\"'" '"b"'
deny
write '"alpha\q"' '"beta"'
deny
write '"a"(x)' '"b"'
deny

cat > input <<'EOF'
cnf(eq,axiom,X=Y).
fof(single,axiom,holds("a")).
EOF
cat > proof.p <<'EOF'
% SZS output start Proof for input
cnf(a,axiom,X=Y,file('input',eq)).
fof(d,axiom,("a" != "b"),introduced(theory,[distinctness_axiom],[])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[a,d])).
% SZS output end Proof for input
EOF
deny
echo 'fof(double,axiom,holds("b")).' >> input
check VerifiedGood
echo 'Distinct-object replay and mutation checks passed'
