#!/usr/bin/env bash
# Usage: bash native_txf_projection.sh CHECKER [SAVED_REPLAY_DIRECTORY [ITP210_3]]
set -euo pipefail
checker=$1
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=8 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 12 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -14 "$log" >&2
    return 1
  fi
}

sample() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" VerifiedGood
  grep -Fq "TXF projection checked=$2 cited=$3 locals=$4" "$stage/$1.check"
  grep -Fq "erased TFF verified: $5 records" "$stage/$1.check"
}

reject() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  local src=$stage/original to=$stage/input
  if [[ $# == 3 ]]; then
    src=$stage/base
    to=$stage/$1.p
  fi
  sed "$2" "$src" > "$to"
  if cmp -s "$src" "$to"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}

cat > "$stage/original" <<'INPUT'
tff(s_type,type,s: $tType).
tff(t_type,type,t: $tType).
tff(a_type,type,a: s).
tff(b_type,type,b: t).
tff(p_type,type,p: s > $o).
tff(choice_type,type,choice: ($o * s) > s).
tff(int_unused_type,type,int_unused: t > t).
tff(premise,hypothesis,p(a)).
tff(extra,axiom,(! [B:$o,X:s] : (p(choice((B),$let(c:s,c:=X,$ite((B),c,a)))) <=> (B)))).
tff(inner,axiom,(! [Y:s] : p(choice((p(Y) | $false),Y)))).
tff(proposition,axiom,(! [V:$o] : ((V) = $true | ~ (V)))).
tff(goal,conjecture,p(a)).
INPUT
cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
fof(ax,hypothesis,p(a),file('input',premise)).
fof(ax_nnf,plain,p(a),inference(nnf_transformation,[status(thm)],[ax])).
cnf(ca,plain,p(a),inference(cnf_transformation,[status(esa)],[ax_nnf])).
fof(conj,conjecture,p(a),file('input',goal)).
fof(neg,negated_conjecture,~p(a),inference(negated_conjecture,[status(cth)],[conj])).
fof(nnf,plain,~p(a),inference(nnf_transformation,[status(thm)],[neg])).
cnf(cg,plain,~p(a),inference(cnf_transformation,[status(esa)],[nnf])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[ca,cg])).
% SZS output end Proof for input
PROOF
sample basic 12 2 1 8
reject missing_sort '/^tff(t_type,/d'
reject unused_decl 's/int_unused: t > t/int_unused: t > missing/'
reject duplicate_decl '/^tff(p_type,/p'
reject missing_symbol '/^tff(choice_type,/d'
reject undeclared_formula 's/p(Y)/unknown(Y)/'
reject bad_argument 's/choice((B),/choice(a,/'
reject bad_result 's/choice: (\$o \* s) > s/choice: ($o * s) > t/'
reject wrong_binder 's/Y:s/Y:t/'
reject free 's/p(Y)/p(Z)/'
reject wrong_arity 's/p(Y)/p(Y,Y)/'
reject wrong_side 's/(V) = \$true/(V) = a/'
reject wrong_condition 's/\$ite((B),/$ite(a,/'
reject first_arm 's/(B),c,a/(B),b,a/'
reject second_arm 's/(B),c,a/(B),c,b/'
reject dead_arm 's/\$ite((B),c,a)/$ite($true,c,b)/'
reject bad_local_type 's/c:s,c:=X/c:t,c:=X/'
reject bad_local_value 's/c:=X/c:=b/'
reject recursive_local 's/c:=X/c:=c/'
reject leaked_local 's/p(Y)/p(c)/'
reject simultaneous 's/c:s,c:=X/[c:s,d:s],[c:=X,d:=c]/'
reject higher_order 's/s: \$tType/s: $tType > $tType/'
reject bad_source 's/premise,hypothesis,p(a)/premise,hypothesis,~p(a)/'
reject bad_role 's/premise,hypothesis/premise,axiom/'
reject boolean_citation 's/,premise))/,extra))/' proof
reject changed_literal 's/ax,hypothesis,p(a)/ax,hypothesis,p(b)/' proof
reject changed_negation 's/neg,negated_conjecture,~p(a)/neg,negated_conjecture,p(a)/' proof
reject wrong_parent 's/\[ca,cg\]/[ca,ax_nnf]/' proof
reject unsupported 's/inference(resolution/inference(unsupported/' proof

if [[ $# -ge 2 ]]; then
  cp "$2/ITP207_3/input" "$stage/original"
  cp "$2/ITP207_3/proof.p" "$stage/base"
  sample case207 12354 5 32 25
  reject case207_condition 's/\$ite((C),T,E)/$ite((T),T,E)/'
  reject case207_local 's/d:= aa_int_int(aa_int_fun_int_int(minus_minus_int,Z),Z2)/d:= zero_zero_nat/'
  reject case207_hypothesis 's/aa_a_o(p,x) )\./~ aa_a_o(p,x) )./'
  reject case207_wrong_parent '/^cnf(p13607,/s/p13604/p13595/' proof

  cp "$2/ITP280_3/input" "$stage/original"
  cp "$2/ITP280_3/proof.p" "$stage/base"
  sample case280 11877 6 64 32
  reject case280_bad_local 's/pos: nat,/pos: real,/'
  reject case280_false_source '/^fof(f1308,/s/one_one_nat/va/' proof
  reject case280_unsupported '/^cnf(p6913,/s/resolution/factoring/' proof
fi

if [[ $# == 3 && $3 == ITP210_3 ]]; then
  cp "$2/ITP210_3/input" "$stage/original"
  cp "$2/ITP210_3/proof.p" "$stage/base"
  sample case210 14592 11 35 135
  reject case210_unused 's/m:= numeral_numeral_nat(N)/m:= zero_zero_int/'
  reject case210_tag '/^fof(f11388,/s/tag_assn(x)/tag_assn(y)/' proof
  reject case210_guard '/^fof(f2,/s/ = H =>/ != H =>/' proof
  reject case210_skolem '/^fof(f2_sk,/s/sk0(P,Pr)/sk0(Pr,P)/' proof
fi
echo 'Sorted TXF projection and refusal controls passed'
