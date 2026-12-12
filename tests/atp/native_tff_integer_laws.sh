#!/usr/bin/env bash
# Optional second argument is a directory of saved sample captures.
set -euo pipefail
checker=${1:-bin/FindProof}
captures=${2:-}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=native THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13
check() {
  timeout 18 "$checker" --check --szs "$stage/$1.p" > "$stage/$1.log" 2>&1
  grep -Eq "^% SZS status ($2) " "$stage/$1.log" || { tail -7 "$stage/$1.log"; exit 1; }
}
reject() {
  sed "$2" "$stage/base.p" > "$stage/$1.p"
  if cmp -s "$stage/base.p" "$stage/$1.p"; then exit 1; fi
  check "$1" 'Unknown|VerifiedBad'
}
cat > "$stage/input" <<'INPUT'
tff(pt,type,p:$int>$o).
tff(a,axiom,p(1)).
tff(b,axiom,~p(1)).
INPUT
cat > "$stage/base.p" <<'PROOF'
% SZS output start Proof for input
fof(law1,axiom,! [X] : int_sum(X,int_0) = X,introduced(theory_axiom,[])).
fof(law2,axiom,! [X,Y] : (int_less(X,Y) | int_less(Y,X) | X = Y),introduced(theory_axiom,[])).
fof(law3,axiom,! [X,Y] : ~ (int_less(X,Y) & int_less(Y,X)),introduced(theory_axiom,[])).
fof(a,axiom,p(int_1),file('input',a)).
fof(b,axiom,~p(int_1),file('input',b)).
cnf(c,plain,p(int_1),inference(cnf_transformation,[status(esa)],[a])).
cnf(d,plain,~p(int_1),inference(cnf_transformation,[status(esa)],[b])).
cnf(end,plain,$false,inference(resolution,[status(thm)],[c,d])).
% SZS output end Proof for input
PROOF
check base VerifiedGood
reject bad_zero '/^fof(law1,/s/int_0/int_1/'
reject bad_result '/^fof(law1,/s/= X/= int_0/'
reject bad_op '/^fof(law1,/s/int_sum/int_product/'
reject bad_equal '/^fof(law2,/s/X = Y/X != Y/'
reject no_equal '/^fof(law2,/s/ | X = Y//'
reject bad_order '/^fof(law2,/s/int_less(Y,X)/int_less(X,Y)/'
reject bad_polarity '/^fof(law3,/s/~ //'
reject bad_binder '/^fof(law3,/s/X,Y\]/X,Z]/'
reject bad_theory '/^fof(law3,/s/theory_axiom/definition/'
reject missing_rule '/^cnf(end,/s/resolution/missing/'
if [[ -n $captures ]]; then
  for p in DAT088_1 SWW643_2 SWW678_1 SEV422_1;do
    cp "$captures/$p/input" "$stage/input"
    cp "$captures/$p/proof.p" "$stage/base.p"
    check base VerifiedGood
    grep -Fq 'erased TFF verified:' "$stage/base.log"
    case "$p" in
      DAT088_1) reject bad_zero '/^fof(f21,/s/int_0/int_1/' ;;
      SWW643_2) reject bad_order '/^fof(f47,/s/int_less(Y,X)/int_less(X,Y)/' ;;
      SWW678_1)
        reject bad_less '/^fof(f9,/s/~ //'
        reject wrong_component '/^cnf(ssp1,/s/sdef3/sdef10/'
        reject lost_component '/^cnf(ssp1,/s/spl3 | //'
        reject flipped_guard '/^cnf(ssp1,/s/spl3/~spl3/'
        ;;
      SEV422_1)
        reject changed_term '/^cnf(p17700,/s/!= int_sum(int_1/!= int_sum(int_2/'
        reject changed_sign '/^cnf(p17700,/s/ != / = /'
        reject missing_support '/^cnf(p17701,/s/p17700/p17700_f0/'
        reject changed_survivor '/^cnf(p17701,/s/sk2/sk1/'
        ;;
    esac
  done
fi
echo 'Erased integer addition, order and reflexive disequality checks passed'
