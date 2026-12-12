#!/usr/bin/env bash
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_TPTP_TRACE=1
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
unset THVM_FOL_IRW
cfg=cfg:select=0,sup=1,avatar=0,der=0,fsr=0,bsr=0,awr=1:0,updr_off=1,age_depth=0,fd_mode=2,discount=1,sp=1,bs_off=1,nwc10=10
check() {
  timeout 14 "$checker" --check --szs "$tmp/$1.proof" > "$tmp/$1.check" 2>&1
  grep -Eq "^% SZS status ($2) " "$tmp/$1.check"
}
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  grep -E '^\[(TG|TN|TP)\]' "$tmp/$name.trace" > "$tmp/$name.search"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  check "$name" VerifiedGood
}
cp "$here/data/inproc_lanes/inner_rewriting.p" "$tmp/input"
run ordinary ''
run disabled ',irw=0'
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
run enabled ',irw=1'
test "$(grep -c 'inference(inner_rewriting,' "$tmp/enabled.proof")" = 2
grep -Fq 'p(f(X0),X0), inference(inner_rewriting, [status(thm)], [c0])' "$tmp/enabled.proof"
grep -Fq 'p(X0,X0), inference(inner_rewriting, [status(thm)], [p1])' "$tmp/enabled.proof"
THVM_FOL_IRW=1 run env ''
cmp "$tmp/enabled.proof" "$tmp/env.proof"
cmp "$tmp/enabled.search" "$tmp/env.search"
if grep -q '^\[TN\].*\[inner_rewriting ' "$tmp/env.check"; then exit 1; fi
run lpo ',irw=1,lpo=1'
test "$(grep -c 'inference(inner_rewriting,' "$tmp/lpo.proof")" = 2
for bad in -1 2 256 on; do
  THVM_TPTP_LANE="$cfg,irw=$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
cp "$here/data/inproc_lanes/inner_rewriting_generated.p" "$tmp/input"
run generated ',irw=1'
grep -Fq 'cnf(p4, plain, p(f(X0)) | f(X0) != X0, inference(resolution, [status(thm)], [c1, c0])' "$tmp/generated.proof"
grep -Fq 'p(X0) | f(X0) != X0, inference(inner_rewriting, [status(thm)], [p4])' "$tmp/generated.proof"

# The guard licenses replacing both f(X) terms. It says nothing about f(Y).
cat > "$tmp/original.p" <<'INPUT'
cnf(seed,axiom,f(X) != X | p(g(f(X),f(X),f(Y)))).
cnf(other,axiom,f(X) != b | p(g(f(X),f(X),f(Y)))).
cnf(bridge,axiom,f(a)=a).
cnf(denial,axiom,~p(g(a,a,f(b)))).
INPUT
{
  awk -v file="$tmp/original.p" -F'[(),]' '
    { printf "%s,file(\047%s\047,%s)).\n", substr($0,1,length($0)-2), file, $2 }
  ' "$tmp/original.p"
  cat <<'STEPS'
cnf(rewritten,plain,f(X) != X | p(g(X,X,f(Y))),inference(inner_rewriting,[status(thm)],[seed])).
cnf(instance,plain,f(a) != a | p(g(a,a,f(b))),inference(instantiate,[status(thm)],[rewritten])).
cnf(positive,plain,p(g(a,a,f(b))),inference(resolution,[status(thm)],[instance,bridge])).
cnf(done,plain,$false,inference(resolution,[status(thm)],[positive,denial])).
STEPS
} > "$tmp/original.proof"

sed '/inference(inner_rewriting,/s/g(X,X,f(Y))/g(X,X,Y)/' "$tmp/original.proof" > "$tmp/wrong-occurrence.proof"
sed '/inference(inner_rewriting,/s/f(X) != X | //' "$tmp/original.proof" > "$tmp/missing-guard.proof"
sed '/inference(inner_rewriting,/s/\[seed\]/[other]/' "$tmp/original.proof" > "$tmp/wrong-parent.proof"
check original VerifiedGood
for arm in wrong-occurrence missing-guard wrong-parent; do
  if cmp -s "$tmp/original.proof" "$tmp/$arm.proof"; then exit 1; fi
  check "$arm" 'VerifiedBad|Unknown'
done
cp "$tmp/original.proof" "$tmp/altered.proof"
sed '/^cnf(seed,/s/p(g(/changed_p(g(/' "$tmp/original.p" > "$tmp/changed"
cp "$tmp/changed" "$tmp/original.p"
check altered 'VerifiedBad|Unknown'
echo 'inproc inner rewriting: ok'
