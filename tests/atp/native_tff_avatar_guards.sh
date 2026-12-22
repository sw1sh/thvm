#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/uwa
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  timeout 14 "$checker" --check --szs "$stage/$name.p" >"$stage/$name.log" 2>&1
  if ! grep -q "^% SZS status $status " "$stage/$name.log"; then
    tail -10 "$stage/$name.log"
    return 1
  fi
}

verify() {
  check "$1" VerifiedGood
  grep -Fq 'typed proof_formulas=45 proof_declarations=6 proof_unread=0' "$stage/$1.log"
  test "$(grep -c 'typed step=.*verdict=VALID' "$stage/$1.log")" = 45
  grep -Fq 'step=sat_ref rule=avatar_sat_refutation verdict=VALID' "$stage/$1.log"
}

reject() {
  sed "$2" "$fixture/guards.p" >"$stage/$1.p"
  if cmp -s "$fixture/guards.p" "$stage/$1.p"; then
    echo "unchanged mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

cp "$fixture/input" "$stage/input"
cp "$fixture/guards.p" "$stage/original.p"
verify original
sed '/^tff(sat_ref,/s/ssp0, ssp1, ssp2, sct0, sct1, sct2, sct3/sct3, ssp2, sct2, ssp1, sct1, ssp0, sct0/' \
  "$fixture/guards.p" >"$stage/permuted.p"
verify permuted

reject wrong_definition '/^tff(sdef3,/s/0 != f(c)/0 = f(c)/'
reject wrong_name '/^tff(sdef3,/s/\[spl3\]/[spl2]/'
reject wrong_origin '/^tff(sdef3,/s/avatar_definition/other/'
reject wrong_type '/^tff(proof_guard_0,/s/spl3:\$o/spl3:$int/'
reject missing_type '/^tff(proof_guard_0,/d'
reject wrong_role '/^tff(sdef3,/s/, definition,/, plain,/'
reject unknown_role '/^tff(sdef3,/s/, definition,/, hypothesis,/'
reject cycle '/^tff(sdef3,/s/0 != f(c)/~ (spl3)/'
reject negative_name '/^tff(sdef3,/s/spl3 <=>/~ (spl3) <=>/'
reject missing_definition '/^tff(sdef3,/d'
reject wrong_annotation '/^tff(sdef3,/s/naming/skolem/'
reject duplicate_type '/^tff(p19,/s/^/tff(reused,type,spl3:$o). /'
reject pending_type '/^tff(p19,/s/^/tff(unused,type,extra:$o). /'
reject wrong_guard '/^tff(p6,/s/spl1/spl4/'
reject wrong_sign '/^tff(p19,/s/~ (spl3)/spl3/'
reject wrong_component '/^tff(p6,/s/\[sdef1\]/[sdef4]/'
reject missing_resolution_parent '/^tff(p50,/s/p49, p6/p49/'
reject changed_arithmetic '/^tff(p48,/s/\$less(f(c),1)/$less(f(c),0)/'
reject wrong_contradiction '/^tff(sct3,/s/\[p50\]/[p20]/'
reject dropped_guard '/^tff(sct3,/s/ | ~ (spl4)//'
reject invalid_join '/^tff(ssp1,/s/\[p17,/[c4,/'
reject wrong_split_definition '/^tff(ssp1,/s/sdef3/sdef0/'
reject missing_split_definitions '/^tff(ssp1,/s/, sdef2, sdef3//'
reject negative_split '/^tff(ssp1,/s/spl2 | spl3/spl2 | ~ (spl3)/'
reject missing_contradiction '/^tff(sat_ref,/s/, sct3//'
reject missing_split '/^tff(sat_ref,/s/ssp0, //'
for id in ssp1 ssp2 sct0 sct1 sct2; do
  reject "missing_$id" "/^tff(sat_ref,/s/, $id//"
done
reject duplicate_citation '/^tff(sat_ref,/s/sct3/sct2/'
reject uncited_conflict '/^tff(sat_ref,/s/sct3/p50/'
reject nonempty_final '/^tff(sat_ref,/s/\$false/spl5/'
reject wrong_status '/^tff(sat_ref,/s/status(thm)/status(esa)/'
reject trailing_bad_parent '/^tff(sat_ref,/s/sct3/sct3, p19/'

echo 'tff(collision,type,spl3:$o).' >>"$stage/input"
cp "$fixture/guards.p" "$stage/collision.p"
check collision Unknown

sed '/^tff(bound,/s/\$uminus(1)/$uminus(2)/' "$fixture/input" >"$stage/input"
cp "$fixture/guards.p" "$stage/changed_original.p"
check changed_original Unknown
grep -Fq 'step=f4 rule=theory_normalization verdict=UNKNOWN' "$stage/changed_original.log"
echo 'native typed AVATAR guard replay: ok'
