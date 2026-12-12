#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_VQ
cat > "$tmp/input" <<'P'
fof(rule, axiom, ![X]: (p(X) => q(X))).
fof(fact, axiom, p(a)).
fof(long1, axiom, p(f(f(f(f(f(a))))))).
fof(long2, axiom, p(g(g(g(g(g(a))))))).
fof(goal, conjecture, q(a)).
P
run() {
  local name=$1
  THVM_TPTP_LANE="$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
}
cfg=cfg:select=0,sup=1,avatar=1,der=0,fsr=0,bsr=0,awr=1:1,updr_off=1,age_depth=1,lrs=1,nwc10=10
THVM_FOL_VQ=2 run ordinary "$cfg"
run enabled "$cfg,lrs_joint=2,lrs_weight_only=1,lrs_admission=1,lrs_retroactive=1"
cmp "$tmp/ordinary.proof" "$tmp/enabled.proof"
cmp "$tmp/ordinary.search" "$tmp/enabled.search"
for name in both weight retire; do
  case $name in
    both) opts=lwlo=on:lrd=on; flags='weight_only=1 retroactive=1' ;;
    weight) opts=lwlo=on; flags='weight_only=1 retroactive=0' ;;
    retire) opts=lrd=on; flags='weight_only=0 retroactive=1' ;;
  esac
  spec=$(uv run --offline --no-project python -B "$here/../../tools/casc/vstrat.py" spec "lrs+10_1_$opts")
  run "$name" "$spec"
  grep -Fq "$flags admission=1 vq=1 guards=0" "$tmp/$name.trace"
done
for bad in lrs_joint=2 lrs=1,lrs_joint=3 lrs=1,lrs_weight_only=1 lrs=1,lrs_joint=2,lrs_weight_only=256 \
           lftc=0 lrs=0,lftc=50 lrs=1,lftc=-1 lrs=1,lftc=101 lrs=1,lftc=256 lrs=1,lftc=on; do
  THVM_TPTP_LANE="cfg:$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
# Keep the three proof inputs behind enough units to cross one LRS tick.
awk 'BEGIN {for (i=0;i<270;i++) printf "fof(decoy%d,axiom,p(b%d)).\n",i,i;
print "fof(rule,axiom,![X]:(p(X) => q(X))).\nfof(fact,axiom,p(a)).\nfof(goal,conjecture,q(a))."}' > "$tmp/input"
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,lrs=1,age_depth=0,fd_mode=2,discount=1,sp=1,bs_off=1,nwc10=10
run baseline "$cfg"
for pct in 0 50 100; do
  run "gate$pct" "$cfg,lftc=$pct"
  first=0
  if [[ $pct == 0 ]]; then first=256; fi
  grep -Fq "lftc=$pct first_update=$first " "$tmp/gate$pct.trace"
  cmp "$tmp/baseline.proof" "$tmp/gate$pct.proof"
  cmp "$tmp/baseline.search" "$tmp/gate$pct.search"
done
echo 'inproc limited-resource controls: ok'
