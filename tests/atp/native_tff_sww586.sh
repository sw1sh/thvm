#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww586
cp "$fixture/input" "$stage/input"
cp "$fixture/proof" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 295 records' "$stage/target.check"
grep -Fq 'final conflict checked: 17 clauses over 16 names' "$stage/target.check"
grep -Fq 'step=f77_ennf rule=ennf_transformation verdict=VALID' "$stage/target.check"
grep -Fq 'step=f77_nm rule=definition_folding verdict=VALID' "$stage/target.check"
test "$(grep -c 'rule=definition_half verdict=VALID' "$stage/target.check")" = 5
sed '/^fof(f142,/s/W/Other/g' "$stage/target.proof" > "$stage/rename.proof"
if cmp -s "$stage/target.proof" "$stage/rename.proof"; then
  exit 1
fi
check rename VerifiedGood

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/target.proof" > "$stage/$1.proof"
  if cmp -s "$stage/target.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject kind f142 's/new_symbols(naming/new_symbols(definition/'
reject owner f142 's/\[def2\]/[def1]/'
reject body f142 's/mem2(W,R1)/mem2(W,R2)/'
reject recursive f142 's/mem2(W,R1)/def2(W,R1)/'
reject future f142 's/mem2(W,R1)/def3(W,R1)/'
reject capture f142 's/? \[W,R1,R2\]/? [Z,R1,R2]/'
reject repeated f142 's/def2(Z,Z1)/def2(Z,Z)/'
reject scope f142 's/! \[Z,Z1\]/! [Z,Z1,Extra]/'
reject witness f142_sk 's/sk10(Z,Z1)/sk10(Z1,Z)/'
reject half f142_pd 's/mem2(W,R1)/mem2(W,R2)/'
reject source f142_pd 's/\[f142\]/[f141]/'
reject status f142_pd 's/status(thm)/status(esa)/'
reject ennf f77_ennf 's/~(mem2(Z,Z1))/mem2(Z,Z1)/'
reject wrong_rule f77_ennf 's/ennf_transformation/other_rule/'
reject fold f77_nm 's/def3(Z,Z1)/def2(Z,Z1)/'
reject order f77_nm 's/def0(Z,Z1)/def0(Z1,Z)/'
for id in f140 f141 f142 f143 f144; do
  reject "drop-$id" f77_nm "s/, $id//"
done
reject duplicate f77_nm 's/f142, f143/f143, f143/'
reject premise f77_nm 's/f77_ennf/f77/'
reject equality p1656 's/= sF9/= sF8/'
reject missing sat_ref 's/, sct23//'
sed '/^tff(mem_inversion,axiom,/,/^$/s/mem2(W,R1)/mem2(W,R2)/' "$fixture/input" > "$stage/input"
if cmp -s "$stage/input" "$fixture/input"; then
  exit 1
fi
check target Unknown
cat "$fixture/input" > "$stage/input"
echo 'tff(collision,type,def2:(list_char * regexp1)>$o).' >> "$stage/input"
check target Unknown
echo 'SWW586_2 quantified predicate naming and fold controls passed'
