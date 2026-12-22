#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
export THVM_PROOFCHECK_DBG=1 THVM_FOL_TRACE_NEW=1 THVM_ATP_SCHED_MAX_PAR=1
cfg='cfg:select=0,sup=1,avatar=0,tha=1,awr=0:1,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=0,fd_mode=0,bs_off=1,lrs=0,discount=1'

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.log" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.log"
  grep -Fq "$3" "$stage/$1.log"
}

run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=5 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input/,/^% SZS output end/p' "$stage/$1.out" > "$stage/$1.proof"
}

cat > "$stage/schema" <<'P'
tff(k_type,type,k:$int).
tff(p_type,type,p:$o).
tff(diagonal,axiom, ![X:$int] : ~ $less(X,X)).
tff(bound,axiom,$less(1,k)).
tff(left,axiom,(1=k | p)).
tff(right,axiom,(1=k | ~p)).
tff(r_type,type,r:$o).
tff(goal,conjecture,r).
P
for arg in k c; do
  if [[ $arg == k ]]; then
    cp "$stage/schema" "$stage/input"
  else
    echo 'tff(c_type,type,c:$int).' > "$stage/input"
    sed 's/!\[X:\$int\] : ~ \$less(X,X)/~ $less(c,k)/;s/1=k/1=c/g' "$stage/schema" >> "$stage/input"
  fi
  run ordinary ''
  run disabled ,uwa_unit=0
  cmp "$stage/ordinary.proof" "$stage/disabled.proof"
  if grep -Fq constrained_resolution "$stage/ordinary.trace"; then exit 1; fi
  check ordinary VerifiedGood 'rule=factoring verdict=VALID'
  grep -Fq "(1 = $arg | 1 = $arg), inference(resolution," "$stage/ordinary.proof"
  sed "s/(1 = $arg | 1 = $arg), inference(resolution,/1 = $arg, inference(resolution,/" \
    "$stage/ordinary.proof" > "$stage/compressed.proof"
  check compressed Unknown 'rule=resolution verdict=UNKNOWN'
  sed "/inference(factoring,/s/1 = $arg/2 = $arg/" "$stage/ordinary.proof" > "$stage/bad_factor.proof"
  check bad_factor Unknown 'rule=factoring verdict=UNKNOWN'
  run enabled ,uwa_unit=1
  grep -Fq "1 != $arg, inference(constrained_resolution," "$stage/enabled.proof"
  check enabled VerifiedGood 'rule=constrained_resolution verdict=VALID'
  sed '/inference(constrained_resolution,/s/1 !=/2 !=/' "$stage/enabled.proof" > "$stage/wrong.proof"
  check wrong Unknown 'rule=constrained_resolution verdict=UNKNOWN'
  sed '/inference(constrained_resolution,/s/ != / = /' "$stage/enabled.proof" > "$stage/equality.proof"
  check equality Unknown 'rule=constrained_resolution verdict=UNKNOWN'
  sed '/inference(constrained_resolution,/s/\[c1, c0\]/[c1]/' "$stage/enabled.proof" > "$stage/missing.proof"
  check missing Unknown 'rule=constrained_resolution verdict=UNKNOWN'
  sed '/inference(constrained_resolution,/s/\[c1, c0\]/[c0, c1]/' "$stage/enabled.proof" > "$stage/reverse.proof"
  check reverse VerifiedGood 'rule=constrained_resolution verdict=VALID'
  sed "/inference(constrained_resolution,/s/1 != $arg/$arg != 1/" "$stage/enabled.proof" > "$stage/swapped.proof"
  check swapped VerifiedGood 'rule=constrained_resolution verdict=VALID'
  run vgen ,uwa_unit=1,vorder=1,vq=1
  check vgen VerifiedGood 'rule=constrained_resolution verdict=VALID'
  sed 's/\$less(1,k)/$less(2,k)/' "$stage/input" > "$stage/other"
  mv "$stage/other" "$stage/input"
  check enabled Unknown 'rule=file verdict=UNKNOWN'
done
echo 'inproc constrained unit resolution: ok'
