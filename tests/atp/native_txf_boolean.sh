#!/usr/bin/env bash
# Usage: bash native_txf_boolean.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
set -euo pipefail
checker=${1:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=5 THVM_PROOFCHECK_DBG=1

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -10 "$log" >&2
    return 1
  fi
  if [[ $status == VerifiedGood ]]; then
    grep -Fq 'typed Boolean quantifiers verified: 6 records' "$log"
  fi
}

cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start,conjecture,$true,file('input',goal)).
tff(neg,negated_conjecture,$false,inference(negated_conjecture,[status(cth)],[start])).
tff(normal,plain,$false,inference(nnf_transformation,[status(thm)],[neg])).
tff(sk,plain,$false,inference(skolemisation,[status(esa)],[normal])).
tff(cl,plain,$false,inference(cnf_transformation,[status(esa)],[sk])).
tff(end,plain,$false,inference(evaluation,[status(thm)],[cl])).
% SZS output end Proof for input
PROOF

formula() {
  printf 'tff(goal,conjecture,(%s)).\n' "$3" > "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  check "$1" "$2"
}

formula exists VerifiedGood '? [A:$o,B:$o] : ! [C:$o] : ((B) => (C))'
formula symmetric VerifiedGood '! [A:$o,B:$o] : (((A) = (B)) = ((B) = (A)))'
formula alternation VerifiedGood '! [A:$o] : ? [B:$o] : ((A) = (B))'
formula diseq VerifiedGood '! [A:$o] : ? [B:$o] : ((A) != (B))'
formula connectives VerifiedGood '! [A:$o] : (((A) & $true) <=> (~ (~ (A) | $false)))'
formula limit VerifiedGood '! [A:$o,B:$o,C:$o,D:$o,E:$o,F:$o,G:$o,H:$o] : ((A) => (A))'

formula changed_quantifier Unknown '! [A:$o,B:$o] : ! [C:$o] : ((B) => (C))'
formula changed_sign Unknown '! [A:$o,B:$o] : (((A) = (B)) != ((B) = (A)))'
formula changed_operand Unknown '! [A:$o,B:$o] : (((A) = (B)) = ((B) = (B)))'
formula inverted_scope Unknown '? [A:$o] : ! [B:$o] : ((A) = (B))'
formula shortcut_exists Unknown '? [A:$o] : ((A) & ~ (A))'
formula shortcut_universal Unknown '! [A:$o] : (A)'
formula free Unknown '? [A:$o] : ((A) => (U))'
formula shadow Unknown '! [A:$o] : ? [A:$o] : ((A) = (A))'
formula duplicate Unknown '! [A:$o,A:$o] : ((A) = (A))'
formula non_boolean Unknown '! [A:$i] : ((A) = (A))'
formula hidden_sort Unknown '? [A:$o,B:$i] : ((A) | ((B) = (B)))'
formula quoted_sort Unknown "! [A:'\$o'] : ((A) = (A))"
formula polymorphic Unknown '!>[S:$tType] : ! [A:S] : ((A) = (A))'
formula unknown_symbol Unknown '! [A:$o] : ((A) | u)'
formula unsupported_even_if_true Unknown '? [A:$o] : ((A) | unsupported(A))'
formula ite Unknown '! [A:$o] : ($ite(A,$true,$false) = (A))'
formula mixed Unknown '! [A:$o] : ((A) | (1 = 1))'
formula overlimit Unknown '! [A:$o,B:$o,C:$o,D:$o,E:$o,F:$o,G:$o,H:$o,I:$o] : ((A) => (A))'
nested='(A)'
for _ in {1..34}; do
  nested="~ ($nested)"
done
formula deep Unknown "? [A:\$o] : ($nested)"
long='((A) => (A))'
for _ in {1..20}; do
  long="~ ($long)"
done
formula too_many_visits Unknown "! [A:\$o,B:\$o,C:\$o,D:\$o,E:\$o,F:\$o,G:\$o,H:\$o] : (($long) & ($long) & ($long) & ($long))"

printf 'tff(goal,conjecture,(? [A:$o] : (A))).\n' > "$stage/input"
reject() {
  sed "$2" "$stage/base" > "$stage/$1.p"
  if cmp -s "$stage/base" "$stage/$1.p"; then
    echo "Missing proof mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}
reject attribution 's/,goal))/,bad))/'
reject changed_source "s/file('input',goal)/inference(theory_normalization,[status(thm)],[file('input',goal)])/"
reject role 's/,conjecture,/,axiom,/'
reject bad_leaf 's/\$true/$false/'
reject negation '/^tff(neg,/s/\$false/$true/'
reject wrong_status 's/status(cth)/status(thm)/'
reject unknown_rule 's/nnf_transformation/unsupported/'
reject witness '/^tff(sk,/s/status(esa)/status(esa),new_symbols(skolem,[s])/'
reject forward 's/\[normal\]/[cl]/'
reject bad_parent 's/\[cl\]/[normal]/'
reject duplicate_name 's/tff(end,/tff(cl,/'
reject close_rule 's/evaluation/unsupported/'
reject final '/^tff(end,/s/\$false/$true/'
reject extra_info '/^tff(end,/s/))\.$/),[status(cth)])./'
cp "$stage/base" "$stage/context.p"
printf 'tff(goal,axiom,(? [A:$o] : (A))).\n' > "$stage/input"
check context Unknown
printf 'tff(goal,conjecture,(? [A:$o] : (A))).\ntff(extra,axiom,$false).\n' > "$stage/input"
check context Unknown

if [[ $# -ge 2 ]]; then
  for id in SYO204_8 SYO207_8; do
    cp "$2/$id/input" "$stage/input"
    cp "$2/$id/proof.p" "$stage/$id.p"
    check "$id" VerifiedGood
  done
fi
echo 'Boolean quantifiers, nested formula terms and refusal controls passed'
