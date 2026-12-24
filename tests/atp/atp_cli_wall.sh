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
#   the same with THVM_ATP_RSS_ABORT_MB=400: after the memory guard stopped
#     the search before the wall, the census ran the run to 2x the wall;
#   the same under ulimit -v 6000000: the arenas fit the address-space
#     limit, so the run starts and prints a status by the same bound
#     (the engine's arena map failed, after the front end's session kept
#     its own arenas mapped);
#   the CASC command line (--schedule --proof, --wall=6, by 7.5 s);
#   FindProof --wall=30 sent SIGINT 2 s in: gone 1 s later;
#   tptp_inproc --ueq-lane=kws-prec --wall=3 (a limited resource strategy lane): ends by 4.5 s;
#   tptp_inproc running decoded Vampire strategies (THVM_TPTP_LANE):
#     LAT086-1 under entry 23 of the 2025 unit equality schedule (sos=on,
#     nwc=0.5) at --wall=5, by 6.5 s: its occurs check walked shared
#     bindings once per path, and past 3 s ran to the 40 s alarm; TOP053-1
#     under a clausal strategy with congruence closure on AVATAR models
#     (acc=on) at --wall=3, by 4.5 s: its loop of solves and conflicts
#     never polled the wall.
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
wall_case "FindProof default --proof, memory guard at 400 MB" 4500 \
  env THVM_ATP_RSS_ABORT_MB=400 "$FP" --proof --szs --wall=3 "$PROB"
wall_case "FindProof ulimit -v 6000000" 4500 \
  bash -c 'ulimit -v 6000000 && exec "$0" "$@"' "$FP" --proof --szs --wall=3 "$PROB"
wall_case "FindProof --schedule --proof" 7500 "$FP" --schedule --proof --szs --wall=6 "$PROB"
wall_case "tptp_inproc kws-prec lane" 4500 "$INPROC" --ueq-lane=kws-prec --wall=3 "$PROB"
V23="cfg:select=9,avatar=1,sac=0,lrs=1,sp=1,spb=0,s2a=0,slsq=0,sup=1,discount=0,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=3,der=1,cond=0,bce=0,no_br=1,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,ep=4,nwc10=5,input_eq_resolution=1,sos=2,unfold_defs=1,tgt=0,vorder=1,hyp_assume=1,otter_fd=2,otter_fsr=1,lcm=0,drc=1,doe=0,bs_off=1,vpp.gsp=1,vpp.ss=2,vpp.sd=0,vpp.sgt=16,awr=1:1,vpp.st=1"
ACC="cfg:select=14,avatar=1,sac=0,lrs=0,sp=1,spb=3,s2a=0,slsq=0,sup=1,discount=1,goal_tier=-1,sine=-1,lpo=1,fsr=1,bsr=0,bsd=1,urr=0,der=1,cond=0,bce=0,no_br=0,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=1,fgj=0,nwc10=0,input_eq_resolution=0,sos=0,unfold_defs=1,tgt=0,vorder=1,hyp_assume=1,lcm=0,drc=1,doe=0,bs_off=0,bs_unit=1,vavatar=1,aac_none=1,amm_off=1,acc=1,vpp.tgt=1,awr=1:32,avsq=on"
wall_case "tptp_inproc Vampire entry 23 on LAT086-1" 6500 \
  env THVM_TPTP_LANE="$V23" "$INPROC" --wall=5 "$ROOT/tests/atp/data/ueq/LAT086-1.p"
wall_case "tptp_inproc acc=on on TOP053-1" 4500 \
  env THVM_TPTP_LANE="$ACC" "$INPROC" --wall=3 "$ROOT/tests/atp/data/ueq/TOP053-1.p"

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
