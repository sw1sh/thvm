#!/usr/bin/env bash
# A full function space is essential. For two individuals there are
# four unary predicates, including both singleton sets.
set -euo pipefail
solver=${1:-bin/tptp_inproc}
checker=${2:-bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
export TPTP="$stage" THVM_TPTP_TRACE=1 THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_RSS_ABORT_MB=1400
export THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10
call() {
  timeout -k 2 10 "$solver" --proof --wall=2 "$stage/input" > "$stage/model" 2> "$stage/log"
}
check() {
  local data=$1 expected=$2
  for mode in native 1 0; do
    THVM_PROOFCHECK_STRICT=$mode timeout -k 2 14 "$checker" --check --szs "$stage/$data" > "$stage/out"
    grep -Eq "^% SZS status $expected " "$stage/out"
  done
}
accept() {
  call
  grep -q "^% SZS status $1 " "$stage/model"
  grep -q '^% SZS output start FiniteModel ' "$stage/model"
  grep -q 'tptp THF finite model' "$stage/log"
  check model VerifiedGood
}
reject() {
  call
  if grep -q 'tptp THF finite model' "$stage/log" ||
     grep -Eq '^% SZS status (CounterSatisfiable|Satisfiable) ' "$stage/model";then
    cat "$stage/model"
    exit 1
  fi
}
cat > "$stage/base.ax" <<'PROBLEM'
thf(a_t,type,a:$i).
thf(b_t,type,b:$i).
thf(p_t,type,p:$i>$o).
thf(some_t,type,some:($i>$o)>$o).
thf(some_d,definition,some = (^ [F:$i>$o] : ? [X:$i] : (F @ X))).
thf(pos,axiom,p @ a).
thf(neg,axiom,~ (p @ b)).
PROBLEM
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
thf(goal,conjecture,! [F:$i>$o] : ((some @ F) => ! [X:$i] : (F @ X))).
PROBLEM
accept CounterSatisfiable
grep -Fq 'sizes([2])' "$stage/model"
cp "$stage/input" "$stage/saved"
cp "$stage/model" "$stage/original"
for edit in 's/sizes(\[2\])/sizes([1])/' \
            's/values(\[/values([6,/' \
            '/interpretation-domains/d' '/interpretation-mappings/d' \
            's/creator(findproof/creator(other/' \
            's/\$true/\$false/g' ; do
  sed "$edit" "$stage/original" > "$stage/bad"
  if cmp -s "$stage/original" "$stage/bad"; then echo "unchanged $edit";exit 1;fi
  check bad Unknown
done
# This change leaves every domain, table and definition intact. A checker
# must evaluate the conjecture, including the universal predicate variable.
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
thf(goal,conjecture,! [F:$i>$o] : ((F @ a) => (some @ F))).
PROBLEM
check original Unknown
reject
cat > "$stage/input" <<'PROBLEM'
include('base.ax').
thf(extra,axiom,! [F:$i>$o] : ((F @ a) <=> (F @ b))).
PROBLEM
check original Unknown
reject
# Even on one line the formula after an include must not be dropped.
echo "include('base.ax'). thf(extra,axiom,~ (p @ a))." > "$stage/input"
reject
cat "$stage/base.ax" > "$stage/input"
accept Satisfiable
echo 'thf(more,axiom,~ (p @ a)).' >> "$stage/input"
check model Unknown
reject
# Extensional equality of higher-order arguments and a non-Boolean sort.
cat > "$stage/input" <<'PROBLEM'
thf(t,type,t:$tType).
thf(c_t,type,c:t).
thf(f_t,type,f:t>t).
thf(no_fixed,axiom,! [X:t] : ((f @ X) != X)).
thf(goal,conjecture, ! [G:(t>$o)>$o] :
  ((G @ (^ [V:t] : (V = c))) = (G @ (^ [V:t] : (V != c))))).
PROBLEM
accept CounterSatisfiable
sed 's/V != c/V = c/' "$stage/input" > "$stage/tmp"
mv "$stage/tmp" "$stage/input"
check model Unknown
reject
# Separating one predicate by a binary relation takes two worlds.
cat > "$stage/input" <<'PROBLEM'
thf(box_t,type,box:($i>$i>$o)>($i>$o)>$i>$o).
thf(box_d,definition,box = (^ [R:$i>$i>$o,P:$i>$o,X:$i] :
   ! [Y:$i] : ((R @ X @ Y) => (P @ Y)))).
thf(goal,conjecture,! [R:$i>$i>$o,A:$i>$o,W:$i] :
   ((~ (box @ R @ (^ [V:$i] : ~ (A @ V)) @ W)) => (box @ R @ A @ W))).
PROBLEM
accept CounterSatisfiable
grep -Fq 'sizes([2])' "$stage/model"
THVM_TPTP_LANE=vamp-lrg call
if grep -q 'tptp THF finite model' "$stage/log"; then exit 1;fi
# All twelve cells are needed. A 2048-assignment prefix cannot find
# the single model with all the nullary predicates true.
{
  for i in {0..11};do echo "thf(tp$i,type,p$i:\$o).";done
  echo 'thf(full,axiom,(p0 & p1 & p2 & p3 & p4 & p5 & p6 & p7 & p8 & p9 & p10 & p11)).'
  echo 'thf(goal,conjecture,(p0 => ~ p1)).'
} > "$stage/input"
accept CounterSatisfiable
grep -Fq 'values([1,1,1,1,1,1,1,1,1,1,1,1])' "$stage/model"
echo 'thf(clash,axiom,~ p10).' >> "$stage/input"
check model Unknown
reject
# Removing all constraints still leaves well-typed definitions.
cat > "$stage/defs.ax" <<'PROBLEM'
thf(ident_t,type,ident:$i>$i).
thf(ident_d,definition,ident = (^ [X:$i] : X)).
PROBLEM
echo "include('defs.ax')." > "$stage/input"
accept Satisfiable
echo 'thf(no,axiom,$false).' >> "$stage/defs.ax"
check model Unknown
reject
# A syntactically consistent forged table must fail on the original axiom.
cat > "$stage/input" <<'PROBLEM'
thf(p_t,type,p:$o).
thf(require,axiom,p).
PROBLEM
accept Satisfiable
sed 's/values(\[1\])/values([0])/;s/p = \$true/p = $false/' "$stage/model" > "$stage/bad"
grep -Fq 'values([0])' "$stage/bad"
grep -Fq '(p = $false)' "$stage/bad"
check bad Unknown
# Two elements suffice for a fixed point free permutation. The extra
# constraint rules out every permutation of order two.
cat > "$stage/input" <<'PROBLEM'
thf(f_t,type,f:$i>$i).
thf(cycle,axiom,! [X:$i] : ((f @ (f @ X)) != X)).
thf(onto,axiom,! [X:$i] : ? [Y:$i] : ((f @ Y) = X)).
PROBLEM
accept Satisfiable
grep -Fq 'sizes([3])' "$stage/model"
# The value of h must change with its argument. Both prefix and suffix
# conventions for naming records can occur in legal source identifiers.
cat > "$stage/input" <<'PROBLEM'
thf(a,type,predicate_h:$i).
thf(b,type,h_definition:($i>$o)>$o).
thf(c,type,constant_a:$o).
thf(h,axiom,! [F:$i>$o] : ((h_definition @ F) <=> (F @ predicate_h))).
thf(g,conjecture,constant_a).
PROBLEM
accept CounterSatisfiable
grep -Fq 'sizes([1])' "$stage/model"
grep -Fq 'thf(thfm_predicate_h_definition,interpretation-mappings,' "$stage/model"
grep -Fq 'thf(thfm_constant_predicate_h,interpretation-mappings,' "$stage/model"
grep -Fq 'thf(thfm_predicate_constant_a,interpretation-mappings,' "$stage/model"
if cut -d, -f1 "$stage/model" | grep '^thf(' | sort | uniq -d | grep -q .;then exit 1;fi
sed '0,/thfm_v/s//thfm_edited/' "$stage/model" > "$stage/bad"
if cmp -s "$stage/model" "$stage/bad";then exit 1;fi
check bad Unknown
# The next table takes a function on predicates as its argument.
cat > "$stage/input" <<'PROBLEM'
thf(k,type,k:(($i>$o)>$o)>$o).
thf(rule,axiom,! [P:($i>$o)>$o] : ((k @ P) <=> (P @ (^ [X:$i] : $true)))).
PROBLEM
accept Satisfiable
grep -Fq 'sizes([1])' "$stage/model"
echo 'thf(clash,axiom,! [Q:($i>$o)>$o] : ~ (k @ Q)).' >> "$stage/input"
check model Unknown
reject
# No unsupported sort, recursive equation or oversized universal range
# may be mistaken for an exhausted search.
cat > "$stage/input" <<'PROBLEM'
thf(a_t,type,a:$i>$o).
thf(rec,definition,a = (^ [X:$i] : ~ (a @ X))).
thf(goal,conjecture,$false).
PROBLEM
reject
cat > "$stage/input" <<'PROBLEM'
thf(g,conjecture,? [F:(((($o>$o)>$o)>$o)>$o)] :
   (F @ (^ [P:($o>$o)>$o] : $true))).
PROBLEM
reject
echo 'Direct finite THF models, original semantics and negative controls passed'
