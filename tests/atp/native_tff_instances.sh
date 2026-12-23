#!/usr/bin/env bash
# Usage: bash native_tff_instances.sh CHECKER [NEW_PROOF_DIR] [TPTP_ROOT] [PRIOR_PROOF_DIR]
set -euo pipefail
checker=$1
data=$(cd "$(dirname "$0")" && pwd)/data/replay
saved=${2:-$data/DAT033_1}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_STEPS=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=5

check() {
  local name=$1 status=$2
  local log=$stage/$name.check
  if ! timeout 9 "$checker" --check --szs "$stage/$name.p" > "$log" 2>&1 ||
     ! grep -Fxq "% SZS status $status for $name.p" "$log"; then
    tail -14 "$log" >&2
    return 1
  fi
}


corpus=${3:-${TPTP:?supply the TPTP root as argument 3 or set TPTP}}
prior=${4:-$data/DAT033_1.prior}
export TPTP="$stage"
mkdir "$stage/Axioms" "$stage/original"
cp "$corpus/Axioms/DAT002_0.ax" "$stage/original/"
# TPTP v10.0.1 renamed this file; the saved proof includes the old name.
cp "$corpus/Axioms/DAT002_1.ax" "$stage/original/DAT002=1.ax"
cp "$stage/original/"* "$stage/Axioms/"
cp "$saved/input" "$stage/input"
cp "$saved/proof.p" "$stage/valid.p"
check valid VerifiedGood
grep -Fq 'typed arithmetic instances verified: 68 records' "$stage/valid.check"

# A different axiom of the same name is a real input, but cannot justify
# these clauses. Check the stale proof and each unrelated source separately.
cmp "$prior/input" "$saved/input"
cp "$prior/proof.p" "$stage/stale.p"
check stale Unknown
for step in tv10 tv13 tv16; do
  awk -v prefix="tff($step," '
    NR==FNR { if (index($0, prefix)==1) old=$0; next }
    index($0, prefix)==1 { if (!old || old==$0) exit 1; $0=old }
    {print}' "$prior/proof.p" "$saved/proof.p" > "$stage/stale_$step.p"
  check "stale_$step" Unknown
done

reject() {
  local src=$saved/proof.p dst=$stage/$1.p
  if [[ $# == 3 ]]; then
    cp "$saved/proof.p" "$dst"
    src=$stage/original/$3
    dst=$stage/Axioms/$3
  fi
  sed "$2" "$src" > "$dst"
  if cmp -s "$src" "$dst"; then
    echo "Missing mutation $1" >&2
    return 1
  fi
  check "$1" Unknown
  if [[ $# == 3 ]]; then
    cp "$src" "$dst"
  fi
}
reject undeclared 's/empty: collection/empty: missing/' DAT002_0.ax
reject broken_uncited 's/~ in(U,empty)/~ in(empty,U)/' DAT002_0.ax
reject changed_original 's/count(add(X8,X9))/count(remove(X8,X9))/' DAT002=1.ax
reject changed_definition 's/count(add(X10,X11))/count(remove(X10,X11))/' DAT002=1.ax
reject changed_offset 's/\$difference(count(X13),1)/$difference(count(X13),2)/' DAT002=1.ax
reject bad_goal '/^tff(tv0,/s/add(5,/add(3,/'
reject bad_witness '/^tff(tv2,/s/bind(U, sk_U)/bind(U, empty)/'
reject bad_sort '/^tff(sk_U_type,/s/collection/$int/'
reject missing_type '/^tff(sk_U_type,/d'
reject wrong_role '/^tff(tv10,/s/axiom/plain/'
reject wrong_file '/^tff(tv10,/s/input/other/'
reject changed_source '/^tff(tv10,/s/ax3/ax4/'
reject wrong_clausify '/^tff(tv11,/s/in(X8/~ in(X8/'
reject wrong_instance '/^tff(tv12,/s/bind(X8, 3)/bind(X8, 5)/'
reject wrong_instance_type '/^tff(tv12,/s/bind(X9, sk_U)/bind(X9, 3)/'
reject wrong_value '/^tff(tv12,/s/add(3,/add(5,/'
reject missing_bind '/^tff(tv12,/s/, bind(X9, sk_U)//'
reject wrong_definition '/^tff(tv14,/s/tv12, tv13/tv12, tv10/'
reject wrong_polarity '/^tff(tv19,/s/!=/=/'
reject changed_residual '/^tff(tv19,/s/remove(3,/remove(5,/'
reject changed_normalized '/^tff(tv16,/s/)), 1)/)), 2)/'
reject fallback_decision '/^tff(tv16,/s/inference(theory_normalization,/inference(arithmetic_decision,/'
reject borrowed_normalization '/^tff(tv10,/s/file([^)]*)/inference(theory_normalization, [status(thm)], [&])/'
reject lost_normalization '/^tff(tv16,/s/inference(theory_normalization, .* \[\(file([^)]*)\)\])/\1/'
reject wrong_reverse '/^tff(tv21,/s/!=/=/'
reject wrong_guard '/^tff(tv3,/s/add(5,/add(3,/'
reject changed_coefficient '/^tff(tv4,/s/h1:1/h1:-1/'
reject wrong_divisor '/^tff(tv4,/s/h4:1\], 1/h4:1], 0/'
reject changed_sum '/^tff(tv4,/s/c1:1\], -1/c1:1], -2/'
reject forward '/^tff(tv4,/s/h4:1/c1:1/'
reject wrong_cut '/^tff(tv26,/s/h2:-1/h2:1/'
reject false_resolvent '/^tff(tv5,/s/add(5,/add(3,/'
reject wrong_factor '/^tff(tv6,/s/add(5,/add(3,/'
reject unsupported '/^tff(tv44,/s/instantiation/unsupported/'
reject extra_info '/^tff(tv60,/s/status(thm)/status(thm), unsupported/'
reject invalid_refutation '/^tff(tv66,/s/tv65, tv60/tv65, tv53/'
reject missing_refutation '/^tff(tv66,/d'
echo 'Mixed typed arithmetic instance and refusal controls passed'
