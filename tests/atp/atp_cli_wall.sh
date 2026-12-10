#!/bin/bash
# A run ends at its wall, prints its SZS status, and stops on SIGINT.
#
# LAT392-1 (tests/atp/data/ueq) is one large lattice axiom: a search step
# that generates one rule's critical pairs, each normalized as it is
# pushed, takes seconds.  Each case runs it where no configuration proves it
# within the wall:
#   FindProof single configurations under KBO, LPO and the Otter loop
#     (--wall=3): the run must print an SZS status and end by the wall plus
#     1.5 s.  A KBO run polled the wall only between steps and ran to the
#     30 s alarm grace;
#   the default configuration with --proof: after the search stopped at
#     the wall, a census of the 248k queued pairs ran the run to 2x the wall;
#   the same under ulimit -v 6000000: the arenas fit the address-space
#     limit, so the run starts and prints a status by the same bound
#     (the engine's arena map failed, after the front end's session kept
#     its own arenas mapped);
#   the CASC command line (--schedule --proof, --wall=6, by 7.5 s);
#   FindProof --wall=30 sent SIGINT 2 s in: gone 1 s later;
#   tptp_inproc --ueq-lane=kws-prec --wall=3 (a limited resource strategy lane): ends by 4.5 s.
#
# Usage: tests/atp/atp_cli_wall.sh [bin/FindProof [bin/tptp_inproc]]
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FP=${1:-$ROOT/bin/FindProof}
INPROC=${2:-$ROOT/bin/tptp_inproc}
PROB=$ROOT/tests/atp/data/ueq/LAT392-1.p
FAIL=0

now_ms() { echo $(( $(date +%s%N) / 1000000 )); }

# wall_case LABEL LIMIT_MS CMD...: CMD prints an SZS status and ends by LIMIT_MS.
wall_case() {
  local label=$1 limit=$2
  shift 2
  local t0 out ms
  t0=$(now_ms)
  out=$(timeout 40 "$@" 2>/dev/null)
  ms=$(( $(now_ms) - t0 ))
  if ! grep -q "SZS status" <<<"$out"; then
    echo "FAIL: $label printed no SZS status (${ms} ms)"
    FAIL=1
  elif [ "$ms" -gt "$limit" ]; then
    echo "FAIL: $label ended at ${ms} ms, past ${limit} ms"
    FAIL=1
  else
    echo "  ok: $label: $(grep -o 'SZS status [A-Za-z]*' <<<"$out" | head -1) in ${ms} ms"
  fi
}

BASE="--preset=none --horn=0 --fof-sat=0 --cp-weight=0 --szs"
wall_case "FindProof KBO" 4500 "$FP" $BASE --awr=1024:1 --wall=3 "$PROB"
wall_case "FindProof LPO" 4500 "$FP" $BASE --ord=lpo --sym-prec=arity --wall=3 "$PROB"
wall_case "FindProof Otter" 4500 "$FP" $BASE --ord=lpo --sym-prec=const-frequency --spb-prec \
  --otter --otter-raw --ir-run-order --pop-rules-only --forward-subsume --lrs --awr=2 --wall=3 "$PROB"
wall_case "FindProof default --proof" 4500 "$FP" --proof --szs --wall=3 "$PROB"
wall_case "FindProof ulimit -v 6000000" 4500 \
  bash -c 'ulimit -v 6000000 && exec "$0" "$@"' "$FP" --proof --szs --wall=3 "$PROB"
wall_case "FindProof --schedule --proof" 7500 "$FP" --schedule --proof --szs --wall=6 "$PROB"
wall_case "tptp_inproc kws-prec lane" 4500 "$INPROC" --ueq-lane=kws-prec --wall=3 "$PROB"

# Job control on, so that the background run does not inherit an ignored SIGINT.
set -m
"$FP" $BASE --awr=1024:1 --wall=30 "$PROB" >/dev/null 2>&1 &
pid=$!
set +m
sleep 2
kill -INT "$pid" 2>/dev/null
sleep 1
st=$(ps -o stat= -p "$pid" 2>/dev/null)
if [ -n "$st" ] && [ "${st:0:1}" != "Z" ]; then
  echo "FAIL: FindProof still runs 1 s after SIGINT"
  kill -9 "$pid" 2>/dev/null
  FAIL=1
else
  echo "  ok: FindProof ends on SIGINT"
fi
wait "$pid" 2>/dev/null

if [ "$FAIL" -ne 0 ]; then
  echo "atp_cli_wall: FAIL"
  exit 1
fi
echo "atp_cli_wall: ok"
