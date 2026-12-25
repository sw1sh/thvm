#!/usr/bin/env bash
# Pass a saved proof as the third argument to replay without searching.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
fixture=$root/tests/atp/data/tfa/native_replay/hwv051
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
cp "$fixture/input" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=20
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=60000 THVM_ATP_RSS_ABORT_MB=1400
if [[ -n ${3:-} ]]; then
  cp "$3" "$stage/target.proof"
else
  export THVM_TPTP_LANE=cfg:sorts=1,select=22,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,s2a_formula=1,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,lcm=0,drc=3,doe=0,bs_off=1,vavatar=1,aac_none=1,amm_off=1,tha=1,norm_ineq=2,awr=1:1,s2at=3.0,vq=1,acc=0,s2a_source=1
  timeout 129 "$solver" --proof --wall=120 "$stage/input" > "$stage/target.out" 2> "$stage/target.trace"
  grep -q '^% SZS status Theorem ' "$stage/target.out"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/target.out" > "$stage/target.proof"
fi
check() {
  timeout 27 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -7 "$stage/$1.check"; exit 1; }
  tail -3 "$stage/$1.check"
}
reject() {
  local source="$stage/${3:-target}.proof"
  sed "$2" "$source" > "$stage/$1.proof"
  if cmp -s "$source" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF checked inputs=1055 nodes=4651' "$stage/target.check"
grep -Fq 'named CNF parent=f402_sk name=def32 arity=1 clauses=34' "$stage/target.check"
grep -Eq 'AVATAR final conflict checked: [0-9]{4} clauses over [0-9]{4} names \(CDCL\)' "$stage/target.check"
# As in HWV051_5, c406 comes before c405 and both its names are fresh. A
# search that uses c405 first has it the other way round.
cp "$stage/target.proof" "$stage/joint.proof"
if ! grep -Fq 'new_symbols(definition, [def2,def3])' "$stage/joint.proof"; then
  awk '/^cnf\(c406,/ {print; exit}' "$stage/target.proof" > "$stage/early"
  awk 'NR == 1 {early=$0; sub(/\[def3\]/,"[def2,def3]",early); next}
    /^cnf\(c406,/ {next}
    /^cnf\(c405,/ {print early; sub(/, new_symbols\(definition, \[def2\]\)/,"")}
    {print}' "$stage/early" "$stage/target.proof" > "$stage/joint.proof"
fi
grep -Fq 'new_symbols(definition, [def2,def3])' "$stage/joint.proof"
check joint VerifiedGood
reject omitted '/^cnf(c406,/s/def2,def3/def2/' joint
reject duplicate_name '/^cnf(c406,/s/def2,def3/def2,def2/' joint
reject extra_name '/^cnf(c406,/s/def2,def3/def2,def3,def34/' joint
reject nested '/^cnf(c406,/s/def2,def3/def2,def3(x)/' joint
reject alias_arg '/^cnf(c406,/s/def3(X0)/def3(X1)/' joint
reject late '/^cnf(c406,/s/def2,def3/def3/; /^cnf(c405,/s/status(esa)/status(esa), new_symbols(definition, [def2])/' joint
reject alias '/^cnf(c404,/s/\[def1\]/[def0]/'
reject chain '/^cnf(c404,/s/~def0(/~def2(/'
reject attribution '/^cnf(c404,/s/f402_sk/f402_nnf/'
# A quantifier over a short range is read as its values: none may change.
ranged=$(awk -F'[(,]' '/inference\(theory_normalization,/ && /int_1/ { print $2; exit }' "$stage/target.proof")
reject range "/^fof($ranged,/s/int_1/int_7/"
reject lost_value "/^fof($ranged,/s/int_1/int_0/g"
step=$(awk -F'[(,]' '/^cnf\(p[0-9]+,.*inference\(resolution,/ { print $2; exit }' "$stage/target.proof")
reject unknown "/^cnf($step,/s/inference(resolution/inference(mystery/"
reject ownership '/^fof(sdef4,/s/\[spl4\]/[def0]/'
last=$(sed -n 's/^fof(sdef\([0-9]*\),.*/\1/p' "$stage/target.proof" | tail -1)
[[ -n $last && $last != 4 ]]
reject duplicate "/^fof(sdef$last,/s/\[spl$last\]/[spl4]/"
reject alias_owner "/^fof(sdef4,/s/spl4/spl$last/g"
for case_name in duplicate alias_owner; do
  grep -Fq 'AVATAR definition refused: sdef4' "$stage/$case_name.check"
  grep -Fq "AVATAR definition refused: sdef$last" "$stage/$case_name.check"
done
reject citation '/^cnf(sat_ref,/s/\[ssp[0-9]*, /[c403, /'
reject last '/^cnf(sat_ref,/s/, sct[0-9]*\]/, c403]/'
awk '/^cnf\(sat_ref,/ {
  sub(/\]\)\)\.$/,"")
  printf "%s",$0
  for (i=0;i<8192;i++) printf ", ssp1"
  print "]))."
  next
} {print}' "$stage/target.proof" > "$stage/over.proof"
check over Unknown
reject satisfied '/^cnf(sat_ref,/s/\[\(ssp[0-9]*\), .*/[\1]))./'
grep -Fq 'Boolean CDCL clauses=1' "$stage/satisfied.check"
sed 's/( constB199 = VarState )/( constB198 = VarState )/' "$fixture/input" > "$stage/input"
if cmp -s "$fixture/input" "$stage/input"; then
  exit 1
fi
check target Unknown
grep -Eq 'source refused: f[0-9]+$' "$stage/target.check"
