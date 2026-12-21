#!/usr/bin/env bash
# An injective successor missing zero needs an infinite model.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
cli=${2:-bin/FindProof}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_TPTP_TRACE=1 THVM_FMB_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
cat > "$tmp/infinite.p" <<'EOF'
cnf(cond,axiom,check(A,A,B,C)=B).
cnf(missing,axiom,zero!=next(X)).
cnf(injective,axiom,check(next(X),next(Y),X,Y)=Y).
cnf(identity,axiom,sum(zero,Y)=Y).
cnf(step,axiom,sum(next(X),Y)=next(sum(X,Y))).
cnf(commute,negated_conjecture,sum(X,Y)=sum(Y,X)).
EOF
cp "$tmp/infinite.p" "$tmp/conflict.p"
echo 'cnf(conflict,axiom,next(next(sum(a,b)))!=next(next(sum(b,a)))).' >> "$tmp/conflict.p"
for name in infinite conflict; do
  "$solver" --ueq-lane=ueq-guarded --proof --wall=3 "$tmp/$name.p" > "$tmp/$name.out" 2> "$tmp/$name.log"
  grep -q '^tptp lane ueq-guarded ' "$tmp/$name.log"
done
grep -q '^% SZS status Satisfiable ' "$tmp/infinite.out"
grep -q '^% SZS status Unsatisfiable ' "$tmp/conflict.out"
cp "$tmp/conflict.p" "$tmp/input"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' \
  "$tmp/conflict.out" > "$tmp/conflict.proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 \
  "$cli" --check --szs "$tmp/conflict.proof" > "$tmp/replay" 2>&1
grep -q '^% SZS status VerifiedGood ' "$tmp/replay"
# The conditional LRS lane must work independently of the earlier
# saturation search. Replay against the same inputs as the first proof.
"$solver" --ueq-lane=ueq-v25-34 --proof --wall=3 "$tmp/conflict.p" > "$tmp/lrs" 2> "$tmp/lrs.log"
grep -Eq '^tptp lane ueq-v25-34 .* r=1$' "$tmp/lrs.log"
grep -q '^% SZS status Unsatisfiable ' "$tmp/lrs"
sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' \
  "$tmp/lrs" > "$tmp/lrs.proof"
THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 \
  "$cli" --check --szs "$tmp/lrs.proof" > "$tmp/lrs.replay" 2>&1
grep -q '^% SZS status VerifiedGood ' "$tmp/lrs.replay"
"$cli" --schedule --szs --proof --wall=5 "$tmp/infinite.p" > "$tmp/out" 2> "$tmp/log"
grep -q '^% SZS status Satisfiable ' "$tmp/out"
grep -q '^% FindProof schedule winner: ueq-guarded$' "$tmp/log"
grep -q '^% SZS output start Saturation ' "$tmp/out"
grep -q '^% SZS output end Saturation ' "$tmp/out"
test "$(grep -c '^fmb setup ' "$tmp/log")" -eq 1
grep '^cnf(' "$tmp/out" > "$tmp/saturated.p"
grep -q 'zero' "$tmp/saturated.p"
grep -q 'sum(' "$tmp/saturated.p"
grep -q 'check(' "$tmp/saturated.p"
"$solver" --ueq-lane=ueq-guarded --wall=3 "$tmp/saturated.p" > "$tmp/reload" 2> "$tmp/reload.log"
grep -q '^% SZS status Satisfiable ' "$tmp/reload"
echo 'Congruence and guarded saturation checks passed'
