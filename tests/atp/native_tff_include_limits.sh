#!/usr/bin/env bash
# Strict original reads share one allowance, before typed record de-duplication.
set -euo pipefail
checker=$1
case "$checker" in /*) ;; *) checker="$PWD/$checker" ;; esac
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cd "$stage"
mkdir problem fallback
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1
export THVM_PROOFCHECK_WALL=8 TPTP="$stage/fallback"

check() {
  timeout 12 "$checker" --check --szs problem/proof.p >"$1.log" 2>&1
  grep -Fxq "% SZS status $2 for proof.p" "$1.log" || { tail -12 "$1.log"; exit 1; }
  grep -Fq "$3" "$1.log" || { tail -12 "$1.log"; exit 1; }
}

cat >problem/proof.p <<'PROOF'
% SZS output start Proof for input
fof(a,axiom,p(x),file('input',seed)).
fof(an,plain,p(x),inference(nnf_transformation,[status(thm)],[a])).
cnf(ac,plain,p(x),inference(cnf_transformation,[status(esa)],[an])).
fof(b,conjecture,p(x),file('input',goal)).
fof(bn,negated_conjecture,~p(x),inference(negated_conjecture,[status(cth)],[b])).
fof(bnn,plain,~p(x),inference(nnf_transformation,[status(thm)],[bn])).
cnf(bc,plain,~p(x),inference(cnf_transformation,[status(esa)],[bnn])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[ac,bc])).
% SZS output end Proof for input
PROOF
cat >problem/shared.ax <<'AX'
tff(sort,type,s:$tType).
tff(x_t,type,x:s).
tff(p_t,type,p:s>$o).
tff(seed,axiom,p(x)).
AX
cat >base <<'INPUT'
include('shared.ax').
include('other.ax').
tff(goal,conjecture,p(x)).
INPUT
cp base problem/input
cp problem/shared.ax fallback/other.ax
check separate VerifiedGood 'erased TFF verified: 8 records'
cp problem/shared.ax problem/other.ax
remaining=$((67108864 - $(wc -c <base) - $(wc -c <problem/shared.ax)))
# Each candidate is individually below the limit. The earlier include and
# original consume part of it. A sparse candidate fails before allocation.
dd if=/dev/zero of=problem/other.ax bs=1 count=1 seek="$remaining" 2>/dev/null
check cumulative Unknown "strict include refused: remaining=$remaining"
# A valid alternate path must never replace a refused first hit.
mv problem/other.ax sparse
mkfifo problem/other.ax
check fifo Unknown 'strict include refused:'
mv problem/other.ax fifo
cp problem/shared.ax problem/other.ax
printf '\0' >>problem/other.ax
check nul Unknown 'strict include refused:'
cp problem/shared.ax problem/other.ax

# The same axiom group may be included repeatedly up to the exact read limit.
awk 'BEGIN {for (i=0;i<510;i++) print "include(\047shared.ax\047)."}' >problem/input
cat base >>problem/input
check exact VerifiedGood 'erased TFF verified: 8 records'
echo "include('other.ax')." >>problem/input
check over Unknown 'strict include refused:'

# A bounded root read cannot fall through to a smaller, different input.
cp base input
dd if=/dev/zero of=problem/input bs=1 count=1 seek=67108864 2>/dev/null
check root Unknown 'strict original read refused'
# An erased certificate can trigger ordinary, recursive expansion before
# the first local typed record is encountered. That read is bounded too.
echo "include('nested.ax')." >problem/input
echo "include('other.ax')." >problem/nested.ax
mv sparse problem/other.ax
# Exceed even an otherwise empty allowance on the nested read.
dd if=/dev/zero of=problem/other.ax bs=1 count=1 seek=67108864 2>/dev/null
check nested Unknown 'strict include refused:'
echo 'strict typed original read limits passed'
