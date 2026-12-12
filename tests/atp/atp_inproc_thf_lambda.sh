#!/usr/bin/env bash
# Authenticate lifted predicates against their typed source and check every split.
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
source_file="$root/tests/atp/data/inproc_lanes/NUM705^1.p"
cp "$source_file" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_DBG=1 THVM_PROOFCHECK_WALL=13
export THVM_FOL_TRACE_GIVEN=1 THVM_TPTP_LANE=vamp-lrg THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=400
timeout 15 "$solver" --proof --wall=7 "$stage/input" > "$stage/solver.out" 2> "$stage/solver.trace"
grep -q '^% SZS status Theorem ' "$stage/solver.out"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/solver.out" > "$stage/original.proof"
grep -Fq 'inference(lambda_instance, [status(thm)], [lam2_def, lam1_def])' "$stage/original.proof"
check() {
  timeout 18 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  if grep -q '^\[TG\] active:' "$stage/$1.check"; then
    echo "Internal proof search during replay of $1" >&2
    exit 1
  fi
  grep -Fx "% SZS status $2 for $1.proof" "$stage/$1.check" || { tail -12 "$stage/$1.check"; exit 1; }
}
reject() {
  sed "$2" "$stage/original.proof" > "$stage/$1.proof"
  if cmp -s "$stage/original.proof" "$stage/$1.proof"; then
    echo "Missing proof mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
source_change() {
  sed "$2" "$source_file" > "$stage/input"
  if cmp -s "$source_file" "$stage/input"; then
    echo "Missing source mutation $1" >&2
    exit 1
  fi
  cp "$stage/original.proof" "$stage/$1.proof"
  check "$1" "$3"
}
check original VerifiedGood
grep -q 'THF lambda preflight matched:' "$stage/original.check"
grep -q 'THF AVATAR final conflict checked:' "$stage/original.check"
grep -q 'skipped=0 ' "$stage/original.check"
reject wrong_instance '/^fof(f7,/s/lam1(p)/lam1(lam2)/'
reject wrong_parent '/^fof(f7,/s/lam1_def/lam3_def/'
reject no_parent '/^fof(f7,/s/, lam1_def//'
reject swapped '/^fof(f7,/s/lam2_def, lam1_def/lam1_def, lam2_def/'
reject shadow 's/(f7,/(lam1_def,/;s/\[f7\]/[lam1_def]/'
reject cnf_instance '/^fof(f7,/s/^fof(/cnf(/'
reject cnf_leaf '/^fof(f0,/s/^fof(/cnf(/'
reject cnf_definition '/^fof(f6,/s/^fof(/cnf(/'
reject quoted_shadow "s/(f7,/('lam2_def',/;s/\[f7\]/['lam2_def']/"
reject wrong_role '/^fof(f7,/s/axiom/plain/'
reject wrong_status '/^fof(f7,/s/status(thm)/status(esa)/'
reject unknown '/^fof(f7,/s/lambda_instance/lambda_assume/'
reject forged_definition '/^fof(f6,/s/\[lam2\]/[lam1]/'
reject wrong_body '/^fof(f6,/s/lessis(Xx4,Xx_03)/lessis(Xx_03,Xx4)/'
reject wrong_owner '/^fof(f3,/s/lam1(Xp)/lam1(p)/'
reject capture '/^fof(f6,/s/Xx_03/Xx4/g'
reject bad_guard '/^fof(f4,/s/= Xx2/!= Xx2/'
reject witness '/^fof(f6_sk,/s/sk3(Xx4)/sk3(p)/g'
reject split_body '/^fof(sdef3,/s/lessis(sk0,X0)/lessis(sk1,X0)/'
reject direction '/^fof(sdef1,/s/sk0 = tag_nat/sk0 != tag_nat/'
reject attribution '/^cnf(ssp2,/s/sdef3/sdef5/'
reject closure '/^cnf(sat_ref,/s/, sct0,/,/'
source_change open_lambda '/^thf(satz27,/,/^thf(satz27a,/s/lessis @ Xx @ Xx_0/more @ Xx @ Xx_0/' Unknown
source_change closed_lambda '/^thf(satz27a,/,$ { /@ \^ \[Xx: nat\] :/,$s/lessis @ Xx @ Xx_0/lessis @ Xx_0 @ Xx/; }' Unknown
source_change bad_type 's/Xp: nat > \$o/Xp: nat/' Unknown
source_change bound_variable '/^thf(satz27,/,/^thf(satz27a,/s/Xp @ Xx_0/Xp @ Xx/' Unknown
source_change result_sort 's/p: nat > \$o/p: nat > nat/' Unknown
for reserved in 'ap2:' 'wide:s/9'; do
  cp "$source_file" "$stage/input"
  printf "\nthf(hidden_type,type,('%s' : nat > nat > nat)).\n" "$reserved" >> "$stage/input"
  cp "$stage/original.proof" "$stage/reserved.proof"
  check reserved Unknown
done
source_change alpha 's/Xp/Predicate/g' VerifiedGood
