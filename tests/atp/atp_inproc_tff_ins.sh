#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=128 THVM_ATP_RSS_ABORT_MB=1400
cfg=cfg:select=0,sup=1,avatar=1,tha=1,awr=1:0,der=0,updr_off=1,fsr=1,bsr=0,bd_mode=2,fd_mode=2,bs_off=1,lrs=0,discount=1,smt=1,uwa_sup=1,uwa_unit=1,smt_pred=1,bound_res=1,vpp.ins=3

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" >"$stage/$1.check" 2>&1
  grep -q "^% SZS status $2 " "$stage/$1.check"
  if [[ -n ${3:-} ]]; then
    grep -Fq "$3" "$stage/$1.check"
  fi
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" >"$stage/$1.out"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end/p' "$stage/$1.out" >"$stage/$1.proof"
  grep -Fq 'sP0:$int>$o' "$stage/$1.proof"
  check "$1" VerifiedGood 'step=vppi0 rule=introduced verdict=VALID'
  for rule in theory_tautology_sat_conflict inequality_splitting inequality_splitting_name_introduction avatar_sat_refutation; do
    grep -Fq "rule=$rule verdict=VALID" "$stage/$1.check"
  done
}
reject() {
  sed "$2" "$stage/split.proof" >"$stage/$1.proof"
  if cmp -s "$stage/split.proof" "$stage/$1.proof"; then
    echo "ineffective mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown "${3:-}"
}

cp "$root/tests/atp/data/tfa/native_replay/sww-power/input" "$stage/input"
run split ''
sed 's/sP0/another_name/g' "$stage/split.proof" >"$stage/renamed.proof"
check renamed VerifiedGood
reject no_decl '/^tff(proof_ins_/d'
reject wrong_sort '/^tff(proof_ins_/s/\$int/\$real/'
reject duplicate_decl '/^tff(proof_ins_/{p;s/proof_ins_/other_ins_/;}'
reject unowned '/^tff(proof_ins_/{p;s/proof_ins_/other_ins_/;s/sP0/unused/;}'
reject reused '/^tff(vppi0,/{p;s/vppi0/vppi1/;}'
reject collision 's/sP0/is_power_of_21/g'
reject no_definition '/^tff(vppi0,/d'
reject wrong_role '/^tff(vppi0,/s/, definition,/, plain,/'
reject wrong_new '/^tff(vppi0,/s/\[sP0\]/[sP1]/'
reject wrong_kind '/^tff(vppi0,/s/new_symbols(definition/new_symbols(naming/'
reject wrong_sign '/^tff(vppi0,/s/ != / = /'
reject wrong_head '/^tff(vppi0,/s/sP0(X0)/sP0(0)/'
reject capture '/^tff(vppi0,/s/div1(sk1/div1(X0/'
reject self_reference '/^tff(vppi0,/s/div1(sk1,2)/sP0(sk1)/'
reject premature_use '/^tff(p142,/s/theory_tautology_sat_conflict/resolution/' 'step=p142 verdict=UNKNOWN reason=clause or type'
reject wrong_term '/^tff(vppi0,/s/div1(sk1,2)/div1(sk1,1)/' 'step=p13 rule=inequality_splitting verdict=UNKNOWN'
reject early_lemma '/^tff(p142,/s/theory(equality)/theory(arithmetic)/'
reject false_congruence '/^tff(p142,/s/sP0(sk1)/sP0(0)/'
reject wrong_target '/^tff(p13,/s/sP0(sk1)/sP0(1)/'
reject missing_unit '/^tff(p13,/s/c9, //'
reject other_unit '/^tff(p13,/s/c9,/c8,/'
reject other_definition '/^tff(p13,/s/vppi0/f4_sk/'
reject status '/^tff(p13,/s/status(thm)/status(esa)/'
reject negative '/^tff(p13,/s/sP0/~ sP0/'
reject wrong_name_parent '/^tff(p12,/s/vppi0/c9/'
reject wrong_name_value '/^tff(p12,/s/div1(sk1,2)/div1(sk1,1)/'
reject positive '/^tff(p12,/s/~ (sP0/(sP0/'
reject missing_resolution '/^tff(p144,/s/, p12//'
sed 's/div1(X0,2)) = X0/div1(X0,2)) = 1/' "$stage/input" >"$stage/changed"
mv "$stage/changed" "$stage/input"
cp "$stage/split.proof" "$stage/original.proof"
check original Unknown 'step=f4 rule=file verdict=UNKNOWN'
if [[ -n ${3:-} ]]; then
  cp "$3" "$stage/input"
  run full ',tfa_fsine=1/2/0/0'
  grep -Fq 'problem_formulas=67 problem_declarations=41 problem_unread=0' "$stage/full.check"
  sed '/^tff(p29,/s/c22,/c21,/' "$stage/full.proof" >"$stage/full_wrong_unit.proof"
  check full_wrong_unit Unknown 'step=p29 rule=inequality_splitting verdict=UNKNOWN'
  sed '/^tff(is_power_of_2_1,conjecture,/,$s/div1(X,2)/div1(X,3)/' "$3" >"$stage/input"
  cp "$stage/full.proof" "$stage/full_changed.proof"
  check full_changed Unknown 'step=f16 rule=file verdict=UNKNOWN'
  printf '%s\n' 'tff(extra,type,sP0:$int>$o).' >"$stage/input"
  cat "$3" >>"$stage/input"
  cp "$stage/full.proof" "$stage/full_collision.proof"
  check full_collision Unknown 'step=vppi0 rule=introduced verdict=UNKNOWN'
fi
echo 'typed integer inequality splitting passed'
