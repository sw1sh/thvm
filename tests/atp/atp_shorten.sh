#!/usr/bin/env bash
# Run from the repository root with bin/FindProof built.
set -euo pipefail
fp="$PWD/bin/FindProof"
tool="$PWD/wl/THVMLink/Assets/shorten_proof.py"
temp=$(mktemp -d)
trap 'rm -r "$temp"' EXIT
cd "$temp"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0
cat > input.p <<'EOF'
cnf(involution,axiom,neg(neg(X)) = X).
cnf(goal,negated_conjecture,pair(neg(neg(a)),b) != pair(a,b)).
EOF
"$fp" --preset=waldmeister --fof-sat=0 --proof --wall=5 input.p > proof
grep -q 'inference(orient,' proof
shorten() {
  uv run --no-project python "$tool" --checker "$fp" "$@"
}
shorten proof -o reduced
if grep -q 'inference(orient,' reduced; then exit 1; fi
"$fp" --check --szs reduced | grep -q 'VerifiedGood'
awk '/^cnf\(g0_0,/ {
  print "cnf(extra, plain, pair(neg(neg(neg(neg(a)))),b) != pair(a,b), inference(rw, [status(thm)], [goal_0, t0]))."
  print "cnf(back, plain, pair(neg(neg(a)),b) != pair(a,b), inference(rw, [status(thm)], [extra, t0]))."
  sub("goal_0", "back")
} {print}' proof > detour
shorten detour proof -o direct | grep -q '"Before": 3, "After": 1'
cmp direct reduced
shorten reduced -o fixed
cmp fixed reduced
if shorten proof -o fixed; then exit 1; fi
cmp fixed reduced
sed 's/^cnf(g0_0, plain, .* != /cnf(g0_0, plain, bad != /' proof > corrupt
if shorten corrupt -o bad; then exit 1; fi
test ! -e bad
if shorten proof corrupt -o bad; then exit 1; fi
test ! -e bad
mkdir other
sed 's/neg/rev/g;s/revated_conjecture/negated_conjecture/' input.p > other/input.p
(cd other; "$fp" --preset=waldmeister --fof-sat=0 --proof --wall=5 input.p > proof)
if shorten proof other/proof -o bad; then exit 1; fi
test ! -e bad
echo 'shortener checks passed'
