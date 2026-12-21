#!/usr/bin/env bash
# Reconstruct a single Skolemization step with a long list of witnesses.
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

write_group() {
  local vs="" ns="" parent="" child=""
  for ((i=0; i<$1; i++)); do
    vs="${vs:+$vs,}Y$i"
    ns="${ns:+$ns,}w$i"
    parent="${parent:+$parent & }p$i(X,Y$i)"
    child="${child:+$child & }p$i(X,w$i(X))"
  done
  local axiom="![X]: ?[$vs] : ($parent)"
  cat > input <<EOF
fof(ax,axiom,($axiom)).
cnf(deny,axiom,~p0(a,T)).
EOF
  cat > base <<EOF
% SZS output start Proof for input
fof(f,axiom,($axiom),file('input',ax)).
cnf(n,axiom,~p0(a,T),file('input',deny)).
fof(w,plain,(![X]: ($child)),inference(skolemisation,[status(esa),new_symbols(skolem,[$ns])],[f])).
cnf(c,plain,p0(U,w0(U)),inference(cnf_transformation,[status(esa)],[w])).
cnf(done,plain,\$false,inference(resolution,[status(thm)],[c,n])).
% SZS output end Proof for input
EOF
  cp base proof.p
}

for count in 16 17 32 33 64 65 128 129 256 512; do
  write_group "$count"
  check VerifiedGood
  grep -q '^PCDBG step=w .*why=scope-preserving Skolemization' log
done
for edit in 's/w511(X)/w511(a)/' 's/w511(X)/w510(X)/' 's/p511(X,w511/p510(X,w511/' \
            's/w510,w511/w510,w510/' 's/w510,w511/w510/' 's/skolem,/definition,/' \
            's/status(esa)/status(thm)/' 's/w510,w511/w510,[w511]/'; do
  sed "/^fof(w,/$edit" base > proof.p
  ! cmp -s base proof.p || exit 1
  check 'Unknown|VerifiedBad'
done
cp base proof.p
echo 'fof(collision,axiom,a = w511(a)).' >> input
check 'Unknown|VerifiedBad'
write_group 513
check 'Unknown|VerifiedBad'
echo 'Wide FOF Skolemization and witness mutation checks passed'
