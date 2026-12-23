#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww631/input
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=500 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,select=14,avatar=1,sac=0,lrs=1,sp=6,spb=1,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=4,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=0,tgt=0,lcm=0,drc=1,doe=0,bs_off=1,vpp.tgt=1,vpp.fde=2,smt=1,tha=1,gve=1,theory_flattening=1,awr=1:1

run() {
  THVM_TPTP_LANE="$cfg,vavatar=1,acc=0,tfa_fsine=1/2/0/0,vq=1,smt_fun=$2" \
    timeout 16 "$solver" --proof --wall=10 "$stage/input" > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
}
run prior 7
grep -q '^% SZS status Timeout ' "$stage/prior.out"
grep -q ' steps 500 ' "$stage/prior.trace"
run enabled 8
grep -q '^% SZS status Theorem ' "$stage/enabled.out"
grep -q 'model congruence chain: .*apps=.*apps=.*apps=.*successor=.*distinct=' "$stage/enabled.search"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/enabled.out" > "$stage/enabled.proof"

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
check enabled VerifiedGood
# A saved proof of this search holds the steps the edits below need.
cp "$root/tests/atp/data/tfa/native_replay/sww631/proof" "$stage/enabled.proof"
check enabled VerifiedGood
grep -Fq 'erased TFF verified: 379 records' "$stage/enabled.check"
grep -Fq 'final conflict checked: 54 clauses over 53 names' "$stage/enabled.check"
for id in p3072 p3087; do
  grep -Fq "step=$id rule=arithmetic_tautology verdict=VALID" "$stage/enabled.check"
done
for id in p3075 p3079 p3083; do
  grep -Fq "step=$id rule=theory_tautology_sat_conflict verdict=VALID" "$stage/enabled.check"
done
grep -Fq 'step=p3090 rule=resolution verdict=VALID' "$stage/enabled.check"
grep -Fq 'step=sct371 rule=avatar_contradiction_clause verdict=VALID' "$stage/enabled.check"

reject() {
  sed -e "/^cnf($2,/!b" -e "$3" "$stage/enabled.proof" > "$stage/$1.proof"
  if cmp -s "$stage/enabled.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
  grep -Fq "native replay refused: $2 " "$stage/$1.check"
}
reject offset p3072 's/int_1/int_0/'
reject reverse p3072 's/int_less(sF32,sF35)/int_less(sF35,sF32)/'
reject sign p3072 's/sF35 != sF24/sF35 = sF24/'
reject attribution p3072 's/theory(arithmetic)/theory(equality)/'
reject successor p3073 's/p2791/p239/'
reject bound p3074 's/ | ~spl116//'
reject unpack p3075 's/tb2t(sF34)/tb2t(sF23)/'
reject read p3079 's/sF9,sF33/sF9,sF22/'
reject pack p3083 's/t2tb(sk12)/t2tb(sk8)/'
reject chain p3086 's/ | ~spl643//'
reject order p3087 's/int_less(sk12,sk8)/int_less(sk8,sk12)/'
reject resolution p3090 's/p3086/p3085/'
reject guard sct371 's/ | ~spl116//'
reject conflict sat_ref 's/sct371, //'
reject last sat_ref 's/, sct376//'

original() {
  sed "$2" "$fixture" > "$stage/input"
  if cmp -s "$fixture" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    exit 1
  fi
  cp "$stage/enabled.proof" "$stage/$1.proof"
  check "$1" Unknown
  # The checker prints a separate full-input mismatch only when the
  # selected subset first disagrees on a different source.
  if grep -Fq ' (full input)' "$stage/$1.check"; then
    grep -Fxq "PCDBG erased TFF source refused: $3 (full input)" "$stage/$1.check"
  else
    grep -Fxq "PCDBG erased TFF source refused: $3" "$stage/$1.check"
  fi
}
original bridge '/^tff(bridgeL,axiom,/,/^$/s/tb2t(t2tb(I)) = I/tb2t(t2tb(I)) = 0/' f10
original property '/^tff(f_prop,axiom,/,/^$/s/\$lesseq(0,f(K))/$lesseq(1,f(K))/' f13
cp "$fixture" "$stage/input"
echo 'SWW631_2 successor, congruence and AVATAR conflict replay passed'
