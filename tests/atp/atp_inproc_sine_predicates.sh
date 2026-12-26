#!/usr/bin/env bash
set -euo pipefail

solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ln -s "$here/data/inproc_lanes/sine_predicates.p" "$tmp/input"
export THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
cfg=cfg:select=0,sup=1,avatar=0,fsr=0,bsr=0,s2at=-1,awr=1:1
run() {
  local name=$1
  THVM_TPTP_LANE="$cfg$2" timeout 10 "$solver" --proof --wall=5 "$tmp/input" \
    > "$tmp/$name.out" 2> "$tmp/$name.trace"
  grep -q '^% SZS status Theorem ' "$tmp/$name.out"
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$tmp/$name.out" > "$tmp/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/$name.proof" > "$tmp/$name.check" 2>&1
  grep -q '^% SZS status VerifiedGood ' "$tmp/$name.check"
  grep -E '^\[(TG|TP|TN)\]' "$tmp/$name.trace" > "$tmp/$name.search"
}
run ordinary ''
run disabled ',s2pl=0'
cmp "$tmp/ordinary.search" "$tmp/disabled.search"
cmp "$tmp/ordinary.proof" "$tmp/disabled.proof"
run near ',s2pl=1'
run far ',s2pl=2'
run both ',s2pl=1,s2a_formula=1,slsq=on'
for name in near far both; do
  grep -F '[TG] predicate SInE bound=5' "$tmp/$name.trace" > "$tmp/$name.levels"
  for pair in goal:1 middle:2 leaf:3 unused:5; do
    grep -Fwq "$pair" "$tmp/$name.levels"
  done
done
# A lane that follows Vampire takes the level of the symbol its numbering confuses with the predicate.
run follow ',vorder=2,s2pl=1'
for pair in goal:2 middle:5 leaf:5 unused:5; do
  grep -F '[TG] predicate SInE bound=5' "$tmp/follow.trace" | grep -Fwq "$pair"
done
# A predicate introduced by general splitting has the next number. Both signs of p keep the wide clause.
cat > "$tmp/split" <<'P'
cnf(wide, axiom, p(X,Y) | p(Y,Z)).
cnf(fact, axiom, q(a)).
cnf(goal, negated_conjecture, ~ q(a) | ~ p(a,a)).
P
THVM_TPTP_LANE="$cfg,cnf=4,nm=8,vorder=2,s2pl=2,vpp.gsp=1" timeout 10 "$solver" --wall=5 "$tmp/split" \
  > /dev/null 2> "$tmp/split.trace"
grep '^\[TG\] predicate SInE bound=' "$tmp/split.trace" > "$tmp/split.levels"
grep -Eq ' (sP|def)0:1( |$)' "$tmp/split.levels"
grep -Eq ' q:[2-9]' "$tmp/split.levels"
grep -Fq '[TG] active: 3. middle | ~leaf [input]' "$tmp/near.trace"
grep -Fq '[TG] active: 3. ~leaf | middle [input]' "$tmp/far.trace"
grep -Fq '[TN] new: ~middle [resolve' "$tmp/near.trace"
grep -Fq '[TN] new: middle [resolve' "$tmp/far.trace"
grep -Fq 'leaf {goal:0,age:3,sine:3}' "$tmp/both.trace"
if grep -Fq ',age:' "$tmp/near.trace"; then
  exit 1
fi
for bad in s2pl=-1 s2pl=3 s2pl=256 s2pl=on s2pl=1,lcm=2 lcm=1,s2pl=2; do
  THVM_TPTP_LANE="$cfg,$bad" timeout 10 "$solver" --wall=5 "$tmp/input" > "$tmp/bad.out" 2>&1
  grep -q '^% SZS status Error ' "$tmp/bad.out"
done
mkdir "$tmp/altered"
sed 's/axiom, leaf)/axiom, other)/' "$tmp/input" > "$tmp/altered/input"
for name in near far; do
  cp "$tmp/$name.proof" "$tmp/altered/$name.proof"
  timeout 14 "$checker" --check --szs "$tmp/altered/$name.proof" > "$tmp/altered/$name.check" 2>&1
  grep -q '^% SZS status VerifiedBad ' "$tmp/altered/$name.check"
  grep -q 'formula differs from every problem formula' "$tmp/altered/$name.check"
done
for atom in 'extra(leaf)' 'leaf(a)'; do
  echo "fof(extra, axiom, $atom)." > "$tmp/clash.p"
  cat "$tmp/input" >> "$tmp/clash.p"
  THVM_TPTP_LANE="$cfg,s2pl=1" timeout 10 "$solver" --wall=5 "$tmp/clash.p" \
    > "$tmp/clash.out" 2> "$tmp/clash.trace"
  grep -Fq '[TG] predicate SInE skipped: unsupported signature' "$tmp/clash.trace"
  if grep -Fq '[TG] active:' "$tmp/clash.trace"; then
    exit 1
  fi
done
echo 'inproc SInE predicate levels: ok'
