#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
checker=${1:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
fixture=$root/tests/atp/data/tfa/native_replay/sww628
cp "$fixture/input" "$stage/input"
cp "$fixture/growth" "$stage/target.proof"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=10
check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -8 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$fixture/growth" > "$stage/$1.proof"
  ! cmp -s "$fixture/growth" "$stage/$1.proof" || exit 1
  check "$1" Unknown
}
check target VerifiedGood
grep -Fq 'erased TFF verified: 55 records' "$stage/target.check"
grep -Fq 'erased TFF infinite sorts=2' "$stage/target.check"
reject tag '/^fof(f73,/s/tag_elt1(X1) = X1/tag_elt1(X1) = X/'
reject witness '/^fof(f73_sk,/s/sk23 = sk24/sk23 = sk25/'
reject assumption '/^fof(f73,/s/int_less(int_0/int_less(int_1/'
reject inverse '/^fof(f63,/s/t2tb(tb2t(J)) = J/t2tb(tb2t(J)) = tag_uni(J)/'
reject superpose '/^cnf(p393_f0,/s/sk23/sk22/'
reject context '/^cnf(p305_f3,/s/sk13/sk15/'
reject resolution '/^cnf(p4241,/s/p393/p192/'
reject unsupported '/^cnf(p4241,/s/resolution/unsupported/'
reject extra_parent '/^cnf(p4241,/s/p393]/p393, p393]/'
reject wrong_role '/^cnf(p4241,/s/plain/axiom/'
reject wrong_status '/^cnf(p4241,/s/status(thm)/status(esa)/'
reject same_sign '/^cnf(p4241,/s/p393]/p4240]/'
reject nonunit '/^cnf(p4241,/s/p4240,/p4239,/'
reject wrong_pivot '/^cnf(p4241,/s/p393]/c59]/'
reject nonempty '/^cnf(p4241,/s/\$false/permut(elt,X0,X0)/'
cp "$fixture/sine" "$stage/sine.proof"
check sine VerifiedGood
grep -Fq 'erased TFF verified: 55 records' "$stage/sine.check"
grep -Fq 'erased TFF SInE inputs=47 of 74' "$stage/sine.check"
for edit in 's/\$sum(1,length2(A,X1))/\$sum(0,length2(A,X1))/' 's/tb2t(t2tb(I)) = I/tb2t(t2tb(I)) != I/'; do
  sed "$edit" "$fixture/input" > "$stage/input"
  ! cmp -s "$fixture/input" "$stage/input" || exit 1
  check target Unknown
  check sine Unknown
done
