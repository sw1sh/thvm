#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1
unset THVM_FOL_VGEN THVM_FOL_VQ THVM_FOL_LMA
cfg=cfg:sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,lrs=0,age_depth=1,fd_mode=2,discount=1,sp=1,bs_off=1,nwc10=13,vorder=1,vq=1
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg,select=$2,rev_pol=$rev$3" timeout 9 "$solver" --proof --wall=5 "$tmp/input" > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  sed -nE -e 's/^\[TG\] active: [0-9]+\. (.*) \[.*/A \1/p' -e 's/^\[TN\] new: (.*) \[resolve .*/R \1/p' "$tmp/$name.trace" > "$tmp/$name.events"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 12 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  grep -q 'skipped=0 nprob=5' "$tmp/$name.check"
}
for rev in 0 1; do
  n='~'
  p=''
  if [[ $rev == 1 ]]; then
    n=''
    p='~'
  fi
  cat > "$tmp/input" <<P
fof(rule,axiom,(${p}r(a) | ${p}s(a) | ${n}p(a) | ${n}q(a))).
fof(fact,axiom,${p}p(a)).
fof(req,axiom,${n}r(a)).
fof(last,axiom,${n}s(a)).
fof(goal,conjecture,${n}q(a)).
P
  run ordinary 17 ''
  THVM_FOL_LMA=1 run disabled 17 ,lma=0
  run enabled 17 ,lma=1
  cmp "$tmp/ordinary.events" "$tmp/disabled.events"
  cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
  test "$(wc -l < "$tmp/ordinary.events")" -eq 15
  test "$(wc -l < "$tmp/enabled.events")" -eq 12
  extra="R ${n}q(a) | ${p}r(a) | ${p}s(a)"
  grep -Fxq "$extra" "$tmp/ordinary.events"
  if grep -Fxq "$extra" "$tmp/enabled.events"; then exit 1; fi
  grep -Fxq "R ${n}p(a) | ${p}r(a) | ${p}s(a)" "$tmp/enabled.events"
  run total 27 ,lma=1
  run totaloff 27 ,lma=0
  cmp "$tmp/total.events" "$tmp/totaloff.events"
  sed '/^fof(fact,/s/p(a)/p(b)/' "$tmp/input" > "$tmp/wrong"
  sed "s/file('input', fact)/file('wrong', fact)/" "$tmp/enabled.proof" > "$tmp/wrong.proof"
  timeout 12 "$checker" --check --szs "$tmp/wrong.proof" > "$tmp/wrong.check" 2>&1
  grep -Eq '^% SZS status (Unknown|VerifiedBad) ' "$tmp/wrong.check"
done
for bad in -1 2 on; do
  THVM_TPTP_LANE="$cfg,select=17,lma=$bad" timeout 9 "$solver" --wall=5 "$tmp/input" >"$tmp/bad.out" 2>&1 || true
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
echo 'inproc literal maximality aftercheck: ok'
