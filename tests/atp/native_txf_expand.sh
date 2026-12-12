#!/usr/bin/env bash
# Usage: bash native_txf_expand.sh [CHECKER [SAVED_CHECKED_DIRECTORY]]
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
    grep -Fq 'typed Boolean arguments verified: 11 records' "$log"
  fi
}

cat > "$stage/original" <<'INPUT'
tff(u_type,type,u: $o).
tff(k_type,type,k: $o > $o).
tff(v_type,type,v: $o).
tff(target,conjecture,((u & v & k(u)) => k(v))).
INPUT

cat > "$stage/base" <<'PROOF'
% SZS output start Proof for input
tff(start,conjecture,((u & (v & ((u & k(tt)) | (~ (u) & k(ff))))) => ((v & k(tt)) | (~ (v) & k(ff)))),file('input',target)).
tff(negative,negated_conjecture,~ (((u & (v & ((u & k(tt)) | (~ (u) & k(ff))))) => ((v & k(tt)) | (~ (v) & k(ff))))),inference(negated_conjecture,[status(cth)],[start])).
tff(normal,plain,((u & (v & ((u & k(tt)) | (~ (u) & k(ff))))) & ((~ (v) | ~ (k(tt))) & (v | ~ (k(ff))))),inference(nnf_transformation,[status(thm)],[negative])).
tff(sk,plain,((u & (v & ((u & k(tt)) | (~ (u) & k(ff))))) & ((~ (v) | ~ (k(tt))) & (v | ~ (k(ff))))),inference(skolemisation,[status(esa)],[normal])).
tff(d,plain,(~ (v) | ~ (k(tt))),inference(cnf_transformation,[status(esa)],[sk])).
tff(e,plain,v,inference(cnf_transformation,[status(esa)],[sk])).
tff(f,plain,~ (k(tt)),inference(resolution,[status(thm)],[d,e])).
tff(g,plain,(k(tt) | ~ (u)),inference(cnf_transformation,[status(esa)],[sk])).
tff(h,plain,u,inference(cnf_transformation,[status(esa)],[sk])).
tff(i,plain,k(tt),inference(resolution,[status(thm)],[h,g])).
tff(end,plain,$false,inference(resolution,[status(thm)],[f,i])).
% SZS output end Proof for input
PROOF
cp "$stage/original" "$stage/input"
cp "$stage/base" "$stage/valid.p"
check valid VerifiedGood

reject() {
  cp "$stage/original" "$stage/input"
  cp "$stage/base" "$stage/$1.p"
  local src=$stage/base dest=$stage/$1.p
  if [[ $# == 3 ]]; then
    src=$stage/original
    dest=$stage/input
  fi
  sed "$2" "$src" > "$dest"
  if cmp -s "$src" "$dest"; then
    echo "Missing proof mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
}
reject wrong_domain 's/k: \$o/k: $i/' input
reject wrong_result 's/> \$o/> $i/' input
reject wrong_type 's/v: \$o/v: $i/' input
reject duplicate 's/v: \$o/u: $o/' input
reject missing '/^tff(k_type,/d' input
reject alias 's/u: \$o/tt: $o/' input
reject reserved 's/v: \$o/ff: $o/' input
reject argument 's/=> k(v)/=> k(u)/' input
reject relation 's/=> k(v)/=> w(v)/' input
reject connective 's/=>/<=>/' input
reject polarity 's/=> k(v)/=> ~ k(v)/' input
reject role 's/conjecture/axiom/' input
reject target_name 's/target/other/' input
reject shadowed_type "s/k: \\\$o/k: '\$o'/" input
reject changed_label 's/,target))/,other))/'
reject changed_source 's/file(/assumption(/'
reject exchanged 's/k(tt)/k(ff)/g'
reject forged 's/k(tt)/k(other)/g'
reject neg_branch '/^tff(start,/s/~ (u)/~ (v)/'
reject selector '/^tff(start,/s/(u & k(tt))/(v \& k(tt))/'
reject missing_neg '/^tff(negative,/s/~ (((/(((/'
reject changed_copy '/^tff(negative,/s/k(ff)/k(tt)/'
reject changed_nnf '/^tff(normal,/s/~ (v)/~ (u)/'
reject skolem '/^tff(sk,/s/k(ff)/k(tt)/'
reject stale_binding '/^tff(sk,/s/status(esa)/status(esa),bind(X,u)/'
reject wrong_cnf '/^tff(g,/s/~ (u)/~ (v)/'
reject weakened_cnf '/^tff(g,/s/k(tt) | ~ (u)/k(tt)/'
reject altered_parent '/^tff(g,/s/\[sk\]/[normal]/'
reject malformed_parent 's/\[d,e\]/[d,e]:detail/'
reject wrong_pivot 's/\[d,e\]/[d,h]/'
reject duplicate_pivot 's/\[d,e\]/[e,e]/'
reject dropped_residual '/^tff(f,/s/~ (k(tt))/$false/'
reject altered_residual '/^tff(i,/s/k(tt)/k(ff)/'
reject duplicate_record 's/tff(i,/tff(h,/'
reject forward '/^tff(f,/s/\[d,e\]/[d,i]/'
reject unknown_rule 's/nnf_transformation/unsupported/'
reject unsupported_step 's/cnf_transformation/simplification/'
reject role_proof 's/negated_conjecture,/axiom,/'
reject status 's/status(cth)/status(thm)/'
reject missing_final '/^tff(end,/d'
reject extra_parent 's/\[f,i\]/[f,i,h]/'
reject wrong_final 's/\[f,i\]/[f,h]/'
reject final 's/\$false/$true/'
reject extra_info '/^tff(end,/s/))\.$/),[status(cth)])./'

if [[ $# -ge 2 ]]; then
  for id in SYO013_8 SYO349_8; do
    cp "$2/$id/input" "$stage/input"
    cp "$2/$id/proof.p" "$stage/$id.p"
    check "$id" VerifiedGood
  done
fi
echo 'Boolean argument expansion and refusal controls passed'
