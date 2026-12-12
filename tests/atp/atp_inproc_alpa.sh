#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_VAVATAR
cfg=cfg:select=0,sup=1,avatar=1,vavatar=1,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,discount=1,sp=0,bs_off=0,nwc10=10
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Unsatisfiable ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  test "$(sed -n 's/^\[TG\] proved: //p' "$tmp/$name.trace" | paste -sd ',' -)" = "$3"
}
for fixture in polarity vampire_names; do
  cp "$here/data/avatar/$fixture.p" "$tmp/input"
  default='~2,3,1'
  yes='1,~2,3'
  no='~2,3,1'
  if [[ $fixture == vampire_names ]]; then
    default='~1,~2,~3'
    yes=$default
    no='~2,~3,~1'
  fi
  run ordinary '' "$default"
  run none ',alpa=0' "$default"
  run positive ',alpa=1' "$yes"
  run negative ',alpa=2' "$no"
  THVM_FOL_VAVATAR=1:alpa=true run env_yes '' "$yes"
  THVM_FOL_VAVATAR=1:alpa=false run env_no '' "$no"
  for ext in proof search; do
    cmp "$tmp/ordinary.$ext" "$tmp/none.$ext"
    cmp "$tmp/positive.$ext" "$tmp/env_yes.$ext"
    cmp "$tmp/negative.$ext" "$tmp/env_no.$ext"
  done
done
for bad in -1 3 256 true 1,avatar=0 2,vavatar=0; do
  THVM_TPTP_LANE="$cfg,alpa=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc AVATAR polarity advice: ok'
