#!/usr/bin/env bash
# Check a whole group of renamed definitions with explicit false disjuncts.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    THVM_PROOFCHECK_STRICT=$profile timeout -k 2 14 "$checker" --check --szs "$PWD/proof.p" > log 2>&1
    grep -Eq "^% SZS status ($1) " log || { cat proof.p >&2; tail -15 log >&2; exit 1; }
  done
}

cat > input <<'EOF'
fof(ax,axiom,![X] : (p(X) | q | r | ((t(X) | $false) & (s(X) | ~$true) & a1 & a2 & a3 & a4 & a5 & a6 & a7))).
cnf(np,axiom,~p(a)).
cnf(nq,axiom,~q).
cnf(nr,axiom,~r).
cnf(nt,axiom,~t(a)).
EOF
cat > base <<'EOF'
% SZS output start Proof for input
fof(f,axiom,![X] : (p(X) | q | r | ((t(X) | $false) & (s(X) | ~$true) & a1 & a2 & a3 & a4 & a5 & a6 & a7)),file('input',ax)).
cnf(l,axiom,~p(a),file('input',np)).
cnf(m,axiom,~q,file('input',nq)).
cnf(h,axiom,~r,file('input',nr)).
cnf(n,axiom,~t(a),file('input',nt)).
cnf(d,plain,(def8(X) | p(X) | q | r),inference(cnf_transformation,[status(esa),new_symbols(definition,[def8])],[f])).
cnf(e,plain,(t(Y) | $false | ~def8(Y)),inference(cnf_transformation,[status(esa)],[f])).
cnf(g,plain,(~def8(Z) | s(Z) | ~$true),inference(cnf_transformation,[status(esa)],[f])).
cnf(one,plain,(def8(a) | q | r),inference(resolution,[status(thm)],[d,l])).
cnf(two,plain,(def8(a) | r),inference(resolution,[status(thm)],[one,m])).
cnf(three,plain,def8(a),inference(resolution,[status(thm)],[two,h])).
cnf(four,plain,t(a),inference(resolution,[status(thm)],[three,e])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[four,n])).
% SZS output end Proof for input
EOF
cp base proof.p
check VerifiedGood
for id in d e g;do
  grep -q "step=$id .*why=a clause of the parent's definitional CNF" log
done
for edit in '/^cnf(e,/s/t(Y)/t(X)/' '/^cnf(g,/s/s(Z)/p(Z)/' \
            '/^cnf(d,/s/p(X)/p(Y)/' '/^cnf(e,/s/~def8(Y)/def8(Y)/'; do
  sed "$edit" base > proof.p
  ! cmp -s base proof.p || exit 1
  check 'Unknown|VerifiedBad'
done
# More names than the semantic substitution table fits. Keep the
# declarations and split name even when an independent unit closes first.
matrix=
symbols=
lits=
for ((i=0;i<64;i++)); do
  matrix="${matrix:+$matrix | }(p$i & q$i & a & b & c & d & e & f & g)"
  symbols="${symbols:+$symbols,}def$i"
  lits="${lits:+$lits | }def$i"
done
cat > input <<EOF
fof(ax,axiom,(z & ($matrix))).
cnf(deny,axiom,~z).
EOF
cat > base <<EOF
% SZS output start Proof for input
fof(root,axiom,(z & ($matrix)),file('input',ax)).
cnf(deny,axiom,~z,file('input',deny)).
cnf(intro,plain,($lits),inference(cnf_transformation,[status(esa),new_symbols(definition,[$symbols])],[root])).
cnf(last,plain,(~def63 | p63),inference(cnf_transformation,[status(esa)],[root])).
fof(split,definition,(spl1 <=> def63),introduced(definition,[new_symbols(naming,[spl1])],[avatar_definition])).
cnf(unit,plain,z,inference(cnf_transformation,[status(esa)],[root])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[unit,deny])).
% SZS output end Proof for input
EOF
cp base proof.p
check VerifiedGood
grep -q "step=intro .*why=a clause of the parent's definitional CNF" log
for edit in '/^cnf(last,/s/p63/p62/' '/^cnf(intro,/s/def62,def63/def62,def62/' \
            '/^cnf(intro,/s/def62,def63/def62/' '/^cnf(intro,/s/def62 | def63/def62 | def61/' \
            '/^cnf(intro,/s/def62,def63/def62,[def63]/'; do
  sed "$edit" base > proof.p
  ! cmp -s base proof.p || exit 1
  check 'Unknown|VerifiedBad'
done
echo 'Definition replay with Boolean constants and wide groups passed'
