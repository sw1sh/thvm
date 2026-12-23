#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/../.." && pwd)
solver=${1:-$root/bin/tptp_inproc}
checker=${2:-$root/bin/FindProof}
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

source "$root/tests/atp/erased_proof.sh"
fixture=$root/tests/atp/data/tfa/int-bijection.p
cp "$fixture" "$stage/input"
export THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=10 THVM_PROOFCHECK_DBG=1
export THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=120 THVM_ATP_RSS_ABORT_MB=1400
export THVM_TPTP_TRACE=1 THVM_FOL_TRACE_GIVEN=1 THVM_FOL_TRACE_NEW=1
cfg=cfg:sorts=1,avatar=1,acc=0,vavatar=1,smt=1,tha=1,sup=1,discount=1,unfold_defs=0,der=1,updr_off=1,fsr=0,bs_off=1,vpp.tgt=1,cnf=2,nm=0

check() {
  timeout 14 "$checker" --check --szs "$stage/$1.proof" > "$stage/$1.check" 2>&1
  grep -Fxq "% SZS status $2 for $1.proof" "$stage/$1.check"
}
run() {
  THVM_TPTP_LANE="$cfg$2" timeout 9 "$solver" --proof --wall=4 "$stage/input" \
    > "$stage/$1.out" 2> "$stage/$1.trace"
  grep -q '^% SZS status Theorem ' "$stage/$1.out"
  grep -E '^\[(TG|TN|TP)\]' "$stage/$1.trace" > "$stage/$1.search"
  grep -Fq 'tag_label(X0) = d' "$stage/$1.search"
  sed -n '/^% SZS output start Proof for input$/,/^% SZS output end Proof for input$/p' "$stage/$1.out" > "$stage/$1.proof"
  if [ -n "${3:-}" ]; then
    erased "$1.proof" "erased/bijection-$3.proof"
  fi
  check "$1" VerifiedGood
}

run ordinary ''
run disabled ',int_bijection=0'
cmp "$stage/ordinary.search" "$stage/disabled.search"
grep -Fq 'pack(unpack(X0)) = tag_box(X0)' "$stage/ordinary.search"
grep -Fq 'erased TFF verified: 52 records' "$stage/ordinary.check"
run enabled ',int_bijection=1' plain
grep -Fq 'pack(unpack(X0)) = X0' "$stage/enabled.search"
if grep -Fq 'tag_box' "$stage/enabled.search"; then
  exit 1
fi
grep -Fq 'erased TFF integer bijections=1' "$stage/enabled.check"
grep -Fq 'step=p25 rule=superposition verdict=VALID' "$stage/enabled.check"
grep -Fq 'erased TFF verified: 36 records' "$stage/enabled.check"
grep -Fq 'final conflict checked: 4 clauses over 3 names' "$stage/enabled.check"

# The integer-side inverse is needed to justify erasure, even when
# the search uses only the box-side inverse for superposition.
original() {
  sed "$2" "$fixture" > "$stage/input"
  if cmp -s "$fixture" "$stage/input"; then
    echo "Missing input mutation $1" >&2
    exit 1
  fi
  cp "$stage/enabled.proof" "$stage/$1.proof"
  check "$1" Unknown
}
original noleft '/^tff(left,/d'
original noright '/^tff(right,/d'
original exists '/^tff(left,/s/! /? /'
original negative '/^tff(left,/s/ = / != /'
original constant '/^tff(left,/s/= I/= 0/'
original guarded '/^tff(left,/s/: unpack(pack(I)) = I/: ($less(I,0) => unpack(pack(I)) = I)/'
original codomain '/^tff(pack_t,/s/>box/>label/'
original swapped '/^tff(left,/s/pack(I)/pack(0)/'
original altered_goal '/^tff(goal,/s/marked(c(d))/~marked(c(d))/'
original different '/^tff(pack_t,/a\
tff(other_t,type,other:$int>box).
/^tff(left,/s/pack(I)/other(I)/'
cp "$fixture" "$stage/input"

reject() {
  sed -e "/^[a-z]*($2,/!b" -e "$3" "$stage/enabled.proof" > "$stage/$1.proof"
  if cmp -s "$stage/enabled.proof" "$stage/$1.proof"; then
    echo "Missing mutation $1" >&2
    exit 1
  fi
  check "$1" Unknown
}
reject source f2 's/right/left/'
reject binder f2 's/= X)/= c(d))/'
reject changed p25 's/marked(X0)/marked(c(d))/'
reject role p25 's/superposition/unsupported/'
reject guard p32 's/ | ~spl6//'
reject conclusion sat_ref 's/, sct6//'
fixture=$root/tests/atp/data/tfa/int-bijection-chain.p
cp "$fixture" "$stage/input"
run direct ',int_bijection=1'
grep -Fq 'wrap(unwrap(X0)) = tag_crate(X0)' "$stage/direct.search"
grep -Fq 'erased TFF verified: 52 records' "$stage/direct.check"
run enabled ',int_bijection=2' chain-plain
grep -Fq 'wrap(unwrap(X0)) = X0' "$stage/enabled.search"
if grep -Eq 'tag_box|tag_crate' "$stage/enabled.search"; then
  exit 1
fi
grep -Fq 'erased TFF integer bijections=2' "$stage/enabled.check"
grep -Fq 'erased TFF verified: 36 records' "$stage/enabled.check"
grep -Fq 'rule=superposition verdict=VALID' "$stage/enabled.check"

run ground_off ',int_bijection=2,gusq=off' chain-plain
cmp "$stage/enabled.search" "$stage/ground_off.search"
run ground ',int_bijection=2,gusq=on' chain-plain
grep -Fq 'erased TFF verified: 36 records' "$stage/ground.check"
grep '^\[TSQ\] pick' "$stage/ground.trace" | sed -n '1,4p' > "$stage/picks"
cat > "$stage/expected" <<'PICKS'
[TSQ] pick id=24 gusq=0:0
[TSQ] pick id=0 gusq=1:1
[TSQ] pick id=12 gusq=0:0
[TSQ] pick id=1 gusq=1:1
PICKS
cmp "$stage/expected" "$stage/picks"
grep -Fq 'active: 2. tag_label(X0) = d' "$stage/ground.search"
grep -Fq 'active: 3. tag_label(X0) = d' "$stage/ground_off.search"

# All four laws are required even though only outer_right is cited.
for law in left right outer_left outer_right; do
  original "missing_$law" "/^tff($law,/d"
done
original different_pair '/^tff(wrap_t,/a\
tff(other_t,type,other:box>crate).
/^tff(outer_left,/s/wrap(B)/other(B)/'
original exists_bridge '/^tff(outer_left,/s/! /? /'
original conditional '/^tff(outer_left,/s/: unwrap(wrap(B)) = B/: (marked(wrap(B)) => unwrap(wrap(B)) = B)/'
original wrong_endpoint '/^tff(outer_left,/s/= B/= pack(0)/'
original disconnected '/^tff(left,/d
/^tff(right,/d'
cp "$fixture" "$stage/input"
reject altered_instance p27 's/marked(X0)/marked(c(d))/'
reject dropped_clause sat_ref 's/, sct6//'
echo 'Integer bijection erasure and strict replay passed'
