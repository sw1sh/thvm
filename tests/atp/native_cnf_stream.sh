#!/usr/bin/env bash
# Large flat CNF may be scanned by name, but a successful check needs
# the whole file, a unique cited role and no hidden proof symbol.
set -euo pipefail
checker=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
tmp=$(mktemp -d)
trap 'rm -r -- "$tmp"' EXIT
cd "$tmp"
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1

check() {
  for profile in 1 native; do
    (ulimit -f 131072; THVM_PROOFCHECK_STRICT=$profile timeout -k 2 14 "$checker" --check --szs proof) > status 2> log
    grep -Eq "^% SZS status ($1) " status || { tail -12 log; cat status; exit 1; }
    if [[ "$1" == VerifiedGood ]]; then
      grep -q "PCDBG $2" log || { echo "expected $2"; tail -12 log; exit 1; }
    fi
  done
}
ok() {
  check VerifiedGood 'streamed CNF'
}
deny() {
  check 'Unknown|VerifiedBad'
}
tail_record() {
  # Replace a short suffix without rewriting the long prefix.
  truncate -s "$end" input
  printf '%s\n' "$1" >> input
}
reject() {
  tail_record "$1"
  deny
}
# Change one record of the good proof. The edit must do something.
edit() {
  sed "$1" good > proof
  ! cmp -s good proof || { echo "no edit: $1"; exit 1; }
}

cat > good <<'EOF'
cnf(q,hypothesis,p(a),file('input',premise)).
cnf(n,negated_conjecture,~p(a),file('input',deny)).
cnf(e,plain,$false,inference(resolution,[status(thm)],[q,n])).
EOF
cp good proof
deny_record='cnf(deny,negated_conjecture,~p(a)).'
# The ordinary reader accepts the same proof from a small original.
printf '%s\n' 'cnf(premise,hypothesis,p(a)).' "$deny_record" > input
check VerifiedGood 'loaded steps=3 skipped=0 nprob=2'

# The first read ends between a backslash and the quote it escapes.
head -c 131052 /dev/zero | tr '\000' ' ' > input
cat >> input <<'EOF'
cnf(note,axiom,r('z\'%.)')).
cnf(premise,hypothesis,p(a)).
/* cnf(deny,axiom,$false). */
% cnf(premise,axiom,$true).
cnf(object,axiom,r("one.%")).
EOF
head -c 67108864 /dev/zero | tr '\000' ' ' >> input
end=$(wc -c < input)
tail_record "$deny_record"
ok

# Every cited name identifies one record with the same role and body.
reject "$deny_record cnf('premise',hypothesis,p(a))."
reject "$deny_record $deny_record"
reject 'cnf(deny,axiom,~p(a)).'
reject 'cnf(deny,hypothesis,~p(a)).'
reject 'cnf(deny,negated_conjecture,~p(b)).'
reject 'cnf(other,negated_conjecture,~p(a)).'
# The whole file must be flat, complete CNF.
reject "$deny_record fof(x,axiom,p(b))."
reject "$deny_record tff(x,type,a:\$i)."
reject "$deny_record cnf(x,conjecture,p(a))."
reject "$deny_record cnf(x,plain,p(b))."
reject "$deny_record include('other.ax')."
reject "$deny_record cnf(x,axiom,p(b))"
reject "$deny_record cnf(x,axiom,(p(b))."
reject "$deny_record cnf(x,axiom,p(b),file('input',x))."
reject "$deny_record /*"
tail_record "$deny_record"
printf '\0' >> input
deny

# Only an exact CNF file leaf can cite the subset.
tail_record "$deny_record"
for change in '1s/^cnf/fof/' '1s/,premise)/,unknown)/' '1s/,premise)/)/' '1s/hypothesis/axiom/' \
              '1s/hypothesis/plain/' "1s/'input'/'other'/" '1s/premise))/premise),[note])/'; do
  edit "$change"
  deny
done
# The subset can support a refutation, never a claim about the full set.
edit '3d'
deny
cp good proof
ok

# A name in a skipped clause cannot silently become a new symbol.
edit '1a\
fof(d,definition,(spl1 <=> p(a)),introduced(definition,[new_symbols(naming,[spl1])],[avatar_definition])).'
ok
reject "$deny_record cnf(hidden,axiom,(spl1 | p(b)))."
reject "$deny_record cnf(hidden,axiom,p('spl1'))."

# A literal empty clause closes the proof by itself.
cat > proof <<'EOF'
cnf(f,negated_conjecture,$false,file('input',empty)).
fof(nn,plain,$false,inference(nnf_transformation,[status(thm)],[f])).
cnf(e,plain,$false,inference(cnf_transformation,[status(esa)],[nn])).
EOF
tail_record 'cnf(empty,negated_conjecture,$false).'
ok
reject 'cnf(empty,negated_conjecture,$true).'

# Read the regular file that was opened, within the streaming allowance.
cp good proof
mv input large
mkfifo input
deny
mv input fifo
mv large input
tail_record "$deny_record"
ok
truncate -s 536870913 input
deny
echo 'Streamed CNF roles, input integrity, exact citations and empty clauses passed'
