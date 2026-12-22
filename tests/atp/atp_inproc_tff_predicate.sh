#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
sed 's/c:label>box/c:box/;s/c(d)/c/g' "$root/tests/atp/data/tfa/int-bijection.p" > "$stage/original"
cp "$stage/original" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:sorts=1,avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0,der=1,updr_off=1,fsr=0,bs_off=1

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -6 "$stage/$1.check"; exit 1; }
  echo "$1 $2"
}

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  check "$1" VerifiedGood
  test "$(grep -c 'typed step=.*verdict=VALID' "$stage/$1.check")" = "$3"
  grep -q 'rule=superposition verdict=VALID' "$stage/$1.check"
}

run direct ',int_bijection=1' 26
run tagged '' 36
sed 's/X0/Y/g' "$stage/tagged.proof" > "$stage/renamed.proof"
check renamed VerifiedGood

reject() {
  local src="$stage/$2.proof" dst="$stage/$1.proof"
  if [ "$2" = original ]; then
    src="$stage/original"
    dst="$stage/input"
    cp "$stage/direct.proof" "$stage/$1.proof"
  fi
  sed "$3" "$src" > "$dst"
  if cmp -s "$src" "$dst"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
  cp "$stage/original" "$stage/input"
}
reject wrong_goal original '/^tff(goal,/s/marked(c)/marked(pack(0))/'
reject changed_inverse original '/^tff(right,/s/= X/= c/'
reject changed_rule original '/^tff(rule,/s/pack(I)/pack(0)/'
reject domain original 's/marked:box/marked:label/'
reject codomain original 's/pack:\$int>box/pack:\$int>label/'
reject unused_type original '/^tff(label,/s/X = d/X = c/'
reject binding direct '/^tff(f2,/s/right/left/'
reject existential direct '/^tff(f4,/s/! /? /'
reject flipped direct '/^tff(c4,/s/~ //'
reject binder direct '/^tff(p20,/s/X0:box/X0:label/'
reject projection direct '/^tff(p20,/s/marked(X0)/marked(c)/'
reject threshold direct '/^tff(p20,/s/,0)/,1)/'
reject attribution direct 's/\[c2, c4\]/[c3, c4]/'
reject unsupported direct 's/superposition/arithmetic_tautology/'
reject pivot direct '/^tff(p21,/s/unpack(c)/unpack(pack(0))/'
reject component direct '/^tff(p21,/s/p10/p4/'
reject missing_guard direct '/^tff(p21,/s/ | ~ (spl2)//'
reject truth tagged '/^tff(f9,/s/\$true/\$false/'
reject definition tagged '/^tff(sdef8,/s/\$true/marked(c)/'
reject false_link tagged '/^tff(p23,/s/sdef8/sdef0/'
reject tag_parent tagged '/^tff(p31,/s/p23/c9/'
reject wrong_tag tagged '/^tff(p31,/s/spl8/spl2/'
reject unstable tagged '/^tff(p31,/s/marked(c)/marked(pack(0))/'
reject split tagged '/^tff(ssp10,/s/sdef3/sdef2/'
reject list_parent tagged '/^tff(p23,/s/\[sdef8\]/[[]]/'
reject early_close direct '/^tff(sat_ref,/a\
tff(extra, plain, $true, introduced(tautology, [])).'
for mode in direct tagged; do
  reject "${mode}_ssp0" "$mode" '/^tff(sat_ref,/s/ssp0, //'
  for ref in ssp2 ssp8 sct0; do
    reject "${mode}_$ref" "$mode" "/^tff(sat_ref,/s/, $ref//"
  done
done
reject tagged_ssp10 tagged '/^tff(sat_ref,/s/, ssp10//'
reject tagged_sct1 tagged '/^tff(sat_ref,/s/, sct1//'
