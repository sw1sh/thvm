#!/bin/bash
# In-process completion lanes (bin/tptp_inproc --ueq-lane=NAME runs one step
# of THVMLink's TFindProof["TPTP" -> ...] portfolio alone) report
# Unsatisfiable with a proof that FindProof --check verifies.  Each case
# once lost its proof or its run:
#   encompass GRP752-1: a lane records the trace past the default cap, as
#     FindProof --proof does;
#   unfold-tgt-bd GRP727-1: a lane records each definition's trace id, which
#     the proof's fold steps cite;
#   unfold-tgt-bd GRP729-1: a lane collects its part of the embedded heap
#     instead of stopping at an allocation budget;
#   narrowq COL037-1: the critical-goal queue closes an existential goal
#     whose axioms have no critical pairs, where the other lanes saturate at
#     once, and the proof cites the narrowing steps;
#   lpo-goal RNG130-1: the LPO lane's proof (FindProof's LPO_GOAL below);
#   kws-prec GRP670-1: KBO weights by precedence, the maximal unary symbol at
#     weight 0 (Vampire's kws=precedence:kmz=on).
#   kws-prec-lrs GRP670-1: the same lane with preemptive and weight-only
#     limited-resource deletion.
#   twee-raw REL026-1 (with TPTP set): the named lane inherits the
#     Waldmeister defaults before applying the Twee overrides.
#   ueq-lpo-avatar LAT391-1 (with TPTP set): a clausal AVATAR refutation
#     whose split and component clauses pass strict CheckProof.
# And a lane stops at its wall: twee-raw on LAT086-1 spends seconds of one
# step treating the critical pairs of large overlaps, and ran 4 s past a
# 2 s wall when only the step polled the deadline; the clausal ueq-lpo-arity
# on LAT080-1 ran 25 s on a 1 s wall inside LPO comparisons of large terms;
# lpo-cap on GRP656-10 kept narrowing its existential goal greedily, and the
# occurs checks on the grown goal ran 3 s past an 8 s wall.
# FindProof runs the same engine on one configuration (LPO_GOAL, Vampire's
# lrs+10_32 lpo sp=arity strategy for RNG130-1):
#   RNG131-1: the flatterm normalizer ordered an instance of an unorientable
#     rule by KBO in an LPO run, and each goal check's normalization ran to
#     its step budget instead of joining.
#   RNG130-1: the proof's goal steps, recorded by the Term-side rewriter,
#     reached two normal forms that do not join where the search's flatterm
#     goal check joined, and the proof was withheld.
#
# Usage: tests/atp/atp_inproc_lanes.sh [bin/tptp_inproc [bin/FindProof]]
#   WALL (default 30) is each proof case's --wall.  Run from a built tree
#   (make bin/tptp_inproc bin/FindProof).
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
INPROC=${1:-$ROOT/bin/tptp_inproc}
FP=${2:-$ROOT/bin/FindProof}
WALL=${WALL:-30}
DATA=$ROOT/tests/atp/data/ueq
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
fail=0

szs() {
  sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$1" | head -1
}

# prove LABEL PROB WHY CMD...: CMD --proof on PROB is Unsatisfiable with a
# proof FindProof --check verifies.
prove() {
  local label=$1 prob=$2 why=$3
  shift 3
  "$@" --proof "$DATA/$prob.p" > "$TMP/$prob.out" 2>/dev/null
  local status verdict=
  status=$(szs "$TMP/$prob.out")
  sed -n '/^% SZS output start/,/^% SZS output end/p' "$TMP/$prob.out" > "$TMP/$prob.proof"
  if [ -s "$TMP/$prob.proof" ]; then
    THVM_PROOFCHECK_WALL=60 "$FP" --szs --check "$TMP/$prob.proof" > "$TMP/$prob.check" 2>/dev/null
    verdict=$(szs "$TMP/$prob.check")
  fi
  if [ "$status" = Unsatisfiable ] && [ "$verdict" = VerifiedGood ]; then
    echo "  ok: $label $prob ($why)"
  else
    echo "  FAIL: $label $prob ($why): status ${status:-none}, proof check ${verdict:-none}"
    fail=1
  fi
}

while read -r lane prob why; do
  prove "$lane" "$prob" "$why" "$INPROC" --ueq-lane="$lane" --wall="$WALL"
done <<'EOF'
encompass GRP752-1 trace past the default cap
unfold-tgt-bd GRP727-1 definition trace ids
unfold-tgt-bd GRP729-1 lane heap collection
narrowq COL037-1 critical-goal queue
lpo-goal RNG130-1 LPO lane
kws-prec GRP670-1 precedence weights with kmz
kws-prec-lrs GRP670-1 preemptive and weight-only LRS deletion
EOF

strict_lane() {
  local lane=$1 name=$2 wall=$3 marker=$4 dir=$TMP/$2
  local problem status verdict=
  problem=$(cd "$TPTP" && pwd)/Problems/${name:0:3}/$name.p
  mkdir "$dir"
  ln -s "$problem" "$dir/input"
  "$INPROC" --ueq-lane="$lane" --wall="$wall" --proof "$problem" > "$dir/out" 2>/dev/null
  status=$(szs "$dir/out")
  sed '1,2d;$d' "$dir/out" > "$dir/proof.p"
  if [ "$status" = Unsatisfiable ] && grep -Fq "$marker" "$dir/proof.p"; then
    THVM_PROOFCHECK_STRICT=1 THVM_PROOFCHECK_ATP=0 THVM_PROOFCHECK_WALL=20 \
      "$FP" --szs --check "$dir/proof.p" > "$dir/check" 2>/dev/null
    verdict=$(szs "$dir/check")
  fi
  if [ "$verdict" = VerifiedGood ]; then
    echo "  ok: $lane $name (strict proof replay)"
  else
    echo "  FAIL: $lane $name: status ${status:-none}, proof check ${verdict:-none}"
    fail=1
  fi
}

if [ -n "${TPTP:-}" ]; then
  strict_lane ueq-lpo-avatar LAT391-1 15 'inference(avatar_sat_refutation,'
  strict_lane twee-raw REL026-1 3 'inference(equality_encoding,'
fi

LPO_GOAL="--preset=none --horn=0 --fof-sat=0 --ord=lpo --sym-prec=arity --spb-goal
          --cp-weight=0 --awr=1:32 --backward-demod --forward-subsume --lrs --def-unfold=1"
while read -r prob why; do
  prove "FindProof LPO_GOAL" "$prob" "$why" "$FP" $LPO_GOAL --wall="$WALL" --szs
done <<'EOF'
RNG131-1 unorientable instances ordered by LPO
RNG130-1 goal steps replayed in the search's order
EOF

# The lane's own time (THVM_ATP_VERBOSE), so the process start-up is not
# counted.
secs=$(THVM_ATP_VERBOSE=1 "$INPROC" --ueq-lane=twee-raw --wall=2 "$DATA/LAT086-1.p" 2>&1 >/dev/null |
       sed -n 's/^TPTP: ueq lane twee-raw [A-Za-z]* \([0-9.]*\)s$/\1/p')
if awk -v t="${secs:-99}" 'BEGIN { exit !(t < 3.0) }'; then
  echo "  ok: twee-raw LAT086-1 stops at its 2 s wall (${secs} s)"
else
  echo "  FAIL: twee-raw LAT086-1 ran ${secs:-?} s on a 2 s wall"
  fail=1
fi

# The whole process, in whole seconds (SECONDS), so a stop at the wall reads
# 1 or 2.
start=$SECONDS
"$INPROC" --ueq-lane=ueq-lpo-arity --wall=1 "$DATA/LAT080-1.p" > /dev/null 2>&1
secs=$((SECONDS - start))
if [ "$secs" -le 3 ]; then
  echo "  ok: ueq-lpo-arity LAT080-1 stops at its 1 s wall (${secs} s)"
else
  echo "  FAIL: ueq-lpo-arity LAT080-1 ran ${secs} s on a 1 s wall"
  fail=1
fi

start=$SECONDS
"$INPROC" --ueq-lane=lpo-cap --wall=8 "$DATA/GRP656-10.p" > /dev/null 2>&1
secs=$((SECONDS - start))
if [ "$secs" -le 9 ]; then
  echo "  ok: lpo-cap GRP656-10 stops at its 8 s wall (${secs} s)"
else
  echo "  FAIL: lpo-cap GRP656-10 ran ${secs} s on an 8 s wall"
  fail=1
fi
exit $fail
