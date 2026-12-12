#!/usr/bin/env bash
# Strict erased TF0 replay of declared, quoted names.
set -euo pipefail
checker=$1
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13
cat > "$stage/base" <<'INPUT'
tff('$frame_type',type,'$frame_world':$tType).
tff(d,type,'$frame_local':'$frame_world').
tff(other,type,o:'$frame_world').
tff(p,type,'$frame_in_$i': '$frame_world' > $o).
tff('$frame_first',hypothesis,'$frame_in_$i'('$frame_local')).
tff(goal,conjecture,'$frame_in_$i'('$frame_local')).
INPUT
cat > "$stage/certificate" <<'PROOF'
% SZS output start Proof for input
fof(a,hypothesis,'$frame_in_$i'('$frame_local'),file('input','$frame_first')).
fof(an,plain,'$frame_in_$i'('$frame_local'),inference(nnf_transformation,[status(thm)],[a])).
cnf(ac,plain,'$frame_in_$i'('$frame_local'),inference(cnf_transformation,[status(esa)],[an])).
fof(b,conjecture,'$frame_in_$i'('$frame_local'),file('input',goal)).
fof(bn,negated_conjecture,~'$frame_in_$i'('$frame_local'),inference(negated_conjecture,[status(cth)],[b])).
fof(bnn,plain,~'$frame_in_$i'('$frame_local'),inference(nnf_transformation,[status(thm)],[bn])).
cnf(bc,plain,~'$frame_in_$i'('$frame_local'),inference(cnf_transformation,[status(esa)],[bnn])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[ac,bc])).
% SZS output end Proof for input
PROOF
check() {
  local name=$1 status=$2
  timeout 18 "$checker" --check --szs "$stage/proof.p" > "$stage/$name.check" 2>&1
  grep -Fxq "% SZS status $status for proof.p" "$stage/$name.check" || { tail -7 "$stage/$name.check"; exit 1; }
  if [[ "$status" == VerifiedGood ]]; then
    grep -Fq "erased TFF verified: $3 records" "$stage/$name.check"
  fi
}
reject() {
  cp "$stage/base" "$stage/input"
  cp "$stage/certificate" "$stage/proof.p"
  local src=base dest=input
  if [[ $# == 3 ]];then src=certificate; dest=proof.p;fi
  sed "$2" "$stage/$src" > "$stage/$dest"
  if cmp -s "$stage/$src" "$stage/$dest"; then echo "$1 edit missed"; exit 1; fi
  check "$1" Unknown
}
cp "$stage/base" "$stage/input"
cp "$stage/certificate" "$stage/proof.p"
check simple VerifiedGood 8
sed "s/'\\\$frame_local'/int_custom/g" "$stage/base" > "$stage/input"
sed "s/'\\\$frame_local'/int_custom/g" "$stage/certificate" > "$stage/proof.p"
check uninterpreted VerifiedGood 8
for reserved in int_sum int_neg int_less int_product int_0 int_m1; do
  sed "s/int_custom/$reserved/g" "$stage/input" > "$stage/r"
  sed "s/int_custom/$reserved/g" "$stage/proof.p" > "$stage/pr"
  cp "$stage/input" "$stage/ordinary"
  cp "$stage/proof.p" "$stage/main"
  mv "$stage/r" "$stage/input"
  mv "$stage/pr" "$stage/proof.p"
  check "collision-$reserved" Unknown
  mv "$stage/ordinary" "$stage/input"
  mv "$stage/main" "$stage/proof.p"
done
for sort in i o tType int rat real; do
  reject "builtin-$sort" "s/frame_world/$sort/g"
done
reject original '/hypothesis/s/frame_local/frame_away/'
reject reference '/^fof(a,/s/frame_first/frame_fake/' proof
reject role '/^fof(a,/s/hypothesis/axiom/' proof
reject unquoted "s/'\\\$frame_local'/\\\$frame_local/g" proof
reject unquoted_sort "s/'\\\$frame_world'/\\\$frame_world/g"
reject collision "/^tff(other,/s/,o:/,'\$frame_local':/"
reject nodecl '/^tff(p,/d'
reject missing_sort '/frame_type/d'
reject missing_origin '/hypothesis/d'
reject wrong_sort '/^tff(d,/s/\$frame_world/$frame_other/'
reject narrows '/^cnf(ac,/s/frame_local/other/' proof
reject unknown '/^cnf(end,/s/resolution/mystery/' proof
if [[ -n ${2:-} ]]; then
  for sample in NLP267_1 PLA053_2 PLA053_4; do
    cp "$2/$sample/"{input,proof.p} "$stage/"
    check "$sample" VerifiedGood "$(grep -Ec '^(fof|cnf)\(' "$stage/proof.p")"
    sed '/ki_accessible_decl/d' "$stage/input" > "$stage/changed"
    if cmp -s "$stage/input" "$stage/changed"; then exit 1; fi
    mv "$stage/changed" "$stage/input"
    check "$sample-bad" Unknown
  done
fi
echo 'strict quoted type replay and controls passed'
