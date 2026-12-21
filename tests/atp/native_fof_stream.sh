#!/usr/bin/env bash
# Large flat untyped includes can be scanned with bounded retained text.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
mkdir fallback
export TPTP=$PWD/fallback
cat > input <<'EOF'
include('facts.ax').
fof(goal,conjecture,p(a)).
EOF
cp input original
cat > proof <<'EOF'
% SZS output start Proof for input
fof(a,axiom,p(a),file('input',fact)).
fof(g,conjecture,p(a),file('input',goal)).
fof(n,negated_conjecture,~p(a),inference(negated_conjecture,[status(cth)],[g])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[a,n])).
% SZS output end Proof for input
EOF
check() {
  (ulimit -f 131072; timeout -k 2 14 "$checker" --check --szs "$PWD/proof") > log 2>&1
  grep -Eq "^% SZS status ($1) " log || { tail -15 log >&2; exit 1; }
}
ok() {
  check VerifiedGood
  grep -q 'PCDBG streamed FOF' log
}
deny() {
  check 'Unknown|VerifiedBad'
}
# Force a quote and escaped quote to cross a read boundary.
head -c 131051 /dev/zero | tr '\000' ' ' > facts.ax
cat >> facts.ax <<'EOF'
fof(other,axiom,q('a\'%.(b)')).
% fof(fact,axiom,p(b)).
/* fof(fact,axiom,p(c)). */
fof(start,axiom,q("one.%",b)).
EOF
head -c 67108864 /dev/zero | tr '\000' ' ' >> facts.ax
end=$(wc -c < facts.ax)
tail_record() {
  # Replace a short suffix without rewriting the long prefix.
  truncate -s "$end" facts.ax
  printf '%s\n' "$1" >> facts.ax
}
tail_record 'fof(fact,axiom,p(a)).'
ok
THVM_PROOFCHECK_STRICT=1 ok
# Local premises share the citation table with the streamed axioms.
mv proof only_include
cat > proof <<'EOF'
% SZS output start Proof for input
fof(a,axiom,p(a),file('input',fact)).
fof(r,axiom,![X] : (p(X) => q(X)),file('input',local)).
fof(rn,plain,![X] : (~p(X) | q(X)),inference(nnf_transformation,[status(thm)],[r])).
cnf(c,plain,(~p(X) | q(X)),inference(cnf_transformation,[status(esa)],[rn])).
fof(g,conjecture,q(a),file('input',goal)).
fof(n,negated_conjecture,~q(a),inference(negated_conjecture,[status(cth)],[g])).
cnf(b,plain,q(a),inference(resolution,[status(thm)],[a,c])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[b,n])).
% SZS output end Proof for input
EOF
cat > local <<'EOF'
include('facts.ax').
fof(unused,axiom,other(b)).
fof(local,axiom,![X] : (p(X) => q(X))).
fof(goal,conjecture,q(a)).
EOF
cp local input
ok
THVM_PROOFCHECK_STRICT=1 ok
for edit in 's/=> q/=> s/' 's/local,axiom/local,conjecture/' 's/unused,axiom/fact,axiom/' \
            's/unused,axiom/local,axiom/' 's/fof(unused/tff(unused/' 's/goal,conjecture/goal,axiom/'; do
  sed "$edit" local > input
  ! cmp -s local input || exit 1
  deny
done
cp local input
tail_record 'fof(fact,axiom,p(a)). fof(local,axiom,other(c)).'
deny
tail_record 'fof(fact,axiom,p(a)).'
echo "include('other.ax')." >> input
deny
cp original input
mv only_include proof
# A distinct object named in a retained record is a valid term.
mv proof plain
sed 's/p(a)/p("obj")/g' plain > proof
sed 's/p(a)/p("obj")/g' original > input
tail_record 'fof(fact,axiom,p("obj")).'
ok
cp original input
mv plain proof
tail_record 'fof(fact,axiom,p(b)).'
deny
tail_record 'fof(fact,axiom,p(a)). fof(fact,axiom,p(b)).'
deny
tail_record 'fof(fact,axiom,p(a)). fof(goal,axiom,p(a)).'
deny
tail_record 'fof(another,axiom,p(a)).'
deny
tail_record 'fof(fact,conjecture,p(a)).'
deny
tail_record "include('other.ax'). fof(fact,axiom,p(a))."
deny
tail_record 'fof(fact,axiom,p(a)). tff(t,type,a:$i).'
deny
tail_record 'fof(fact,axiom,p(a)). fof(incomplete,axiom,p(b))'
deny
tail_record 'fof(fact,axiom,p(a)). /*'
deny
tail_record 'fof(fact,axiom,p(a)).'
printf '\0' >> facts.ax
deny
tail_record 'fof(fact,axiom,p(a)).'
# A name in a skipped formula cannot silently become a new symbol.
sed '/^fof(a,/a fof(d,definition,(spl1 <=> p(a)),introduced(definition,[new_symbols(naming,[spl1])],[avatar_definition])).' proof > avatar
mv proof base
mv avatar proof
ok
echo 'fof(hidden,axiom,spl1).' >> facts.ax
deny
mv base proof
tail_record 'fof(fact,axiom,p(a)).'
sed "s/facts.ax')/facts.ax',[fact])/" original > input
deny
sed 's/^fof(/tff(/' original > input
deny
cp original input
mv facts.ax fallback/facts.ax
ok
mkfifo facts.ax
deny
mv facts.ax fifo
# Reject a file over the streaming allowance without consuming it.
(ulimit -f 524290; truncate -s 536870913 facts.ax)
deny
# Large libraries split into many direct files share the ordinary byte cap.
echo 'fof(fact,axiom,p(a)).' > facts.ax
echo '% empty group' > empty.ax
many() {
  awk -v n="$1" 'BEGIN {for (i=1;i<n;i++) print "include(\047empty.ax\047)."}' > input
  head -1 original >> input
  echo 'fof(local,axiom,q(a)).' >> input
  tail -1 original >> input
}
for n in 512 513 1024; do
  many "$n"
  check VerifiedGood
  THVM_PROOFCHECK_STRICT=1 check VerifiedGood
done
many 1025
deny
many 513
sed "1s/empty.ax')/empty.ax',[other])/" input > changed
mv changed input
deny
many 513
sed "1s/empty.ax/nested.ax/" input > changed
mv changed input
echo "include('empty.ax')." > nested.ax
deny
many 513
echo 'tff(x,type,x:$i).' > empty.ax
deny
echo '% empty group' > empty.ax
echo 'fof(fact,axiom,p(b)).' > facts.ax
deny
(ulimit -f 131074; truncate -s 67108864 facts.ax)
deny
echo 'Strict first-order streaming and direct include checks passed'
