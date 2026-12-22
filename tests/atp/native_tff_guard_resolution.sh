#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/uwa/assumed
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1

cp "$fixture/input" "$stage/input"
# SWW662_2 step 1878: resolve the base case under spl0 with 1 != c
# under ~spl4. Only the remaining disequality needs a new split citation.
awk '
  /^tff\(ssp2,/ {
    print "tff(p481, plain, (1 != c | spl4), inference(avatar_component_clause, [status(thm)], [sdef4]))."
    print "tff(p1878, plain, (0 != f(c) | spl4 | ~ (spl0)), inference(resolution, [status(thm)], [p19, p481]))."
    sub(/p19, sdef4, sdef5/, "p1878, sdef5")
  }
  { print }
' "$fixture/proof.p" > "$stage/base.p"

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  if ! grep -q "^% SZS status $2 " "$stage/$1.log" ||
     ! grep -Fq "typed step=$3 rule=$4 verdict=$5" "$stage/$1.log"; then
    tail -10 "$stage/$1.log"
    return 1
  fi
}

verify() {
  check "$1" VerifiedGood sat_ref avatar_sat_refutation VALID
  grep -Fq 'typed step=p481 rule=avatar_component_clause verdict=VALID' "$stage/$1.log"
  grep -Fq 'typed step=p1878 rule=resolution verdict=VALID' "$stage/$1.log"
  grep -Fq 'typed step=ssp2 rule=avatar_split_clause verdict=VALID' "$stage/$1.log"
}

reject() {
  sed "$4" "$stage/base.p" > "$stage/$1.p"
  if cmp -s "$stage/base.p" "$stage/$1.p"; then
    echo "unchanged mutation $1" >&2
    return 1
  fi
  check "$1" Unknown "$2" "$3" UNKNOWN
}

verify base
sed -e '/^tff(p481,/s/1 != c | spl4/spl4 | 1 != c/' \
    -e '/^tff(p1878,/s/p19, p481/p481, p19/' \
    -e '/^tff(ssp2,/s/spl4 | spl5/spl5 | spl4/' "$stage/base.p" > "$stage/reversed.p"
verify reversed

reject component_sign p481 avatar_component_clause '/^tff(p481,/s/ | spl4/ | ~ (spl4)/'
reject body_sign p481 avatar_component_clause '/^tff(p481,/s/1 != c/1 = c/'
reject wrong_definition p481 avatar_component_clause '/^tff(p481,/s/sdef4/sdef5/'
reject missing_definition p481 avatar_component_clause '/^tff(p481,/s/\[sdef4\]/[]/'
reject lost_positive p1878 resolution '/^tff(p1878,/s/ | spl4//'
reject lost_negative p1878 resolution '/^tff(p1878,/s/ | ~ (spl0)//'
reject flipped_positive p1878 resolution '/^tff(p1878,/s/spl4/~ (spl4)/'
reject flipped_negative p1878 resolution '/^tff(p1878,/s/~ (spl0)/spl0/'
reject repeated_guard p1878 resolution '/^tff(p1878,/s/spl4/~ (spl0)/'
reject changed_residual p1878 resolution '/^tff(p1878,/s/0 !=/1 !=/'
reject wrong_pivot p1878 resolution '/^tff(p1878,/s/p481/p20/'
reject missing_parent p1878 resolution '/^tff(p1878,/s/, p481//'
reject lost_assumption ssp2 avatar_split_clause '/^tff(ssp2,/s/spl4 | //'
reject inverted_assumption ssp2 avatar_split_clause '/^tff(ssp2,/s/spl4/~ (spl4)/'
reject changed_assumption ssp2 avatar_split_clause '/^tff(ssp2,/s/spl4/spl1/'
reject missing_split_definition ssp2 avatar_split_clause '/^tff(ssp2,/s/, sdef5//'
reject wrong_split_definition ssp2 avatar_split_clause '/^tff(ssp2,/s/sdef5/sdef4/'
reject extra_split_definition ssp2 avatar_split_clause '/^tff(ssp2,/s/sdef5/sdef4, sdef5/'
reject missing_original_definition ssp2 avatar_split_clause '/^tff(ssp2,/s/p1878/p19/'
reject uncited_split sat_ref avatar_sat_refutation '/^tff(sat_ref,/s/, ssp2//'
echo 'native typed AVATAR signed guard resolution: ok'
