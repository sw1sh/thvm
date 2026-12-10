#!/bin/bash
# A FOF problem the in-process portfolio (bin/tptp_inproc) does not prove
# runs to the end of its schedule, where the reload phase loads the problem
# again under a fresh allocator (tptp_load_phase_nm resets it).  A table of
# tp_fof_load that outlived the first load in that allocator's memory was
# written again by the reload: the unused definition pass's variable tables
# (fof_drop_unused_defs_ueq) did so, and five AGT problems of the prep gap
# list ended in a segmentation fault at the wall instead of SZS Timeout,
# twelve solves at a time under the 4 GB address-space cap the benchmarks
# run with.  Whether the stale write hits live data depends on the phases
# the wall lets run first, so the five run twice over, all at once: each run
# must exit 0 with an SZS status.
#
# The typed translation of THF and TFF input kept the declared symbol order
# for the finite model builder (g_fmb_decl) past the reset, and the reload
# copied the names into freed memory: PUZ140^1 and SYO257^5, proved in a
# tenth of a second after the reload, ended in a segmentation fault there.
#
# Usage: tests/atp/inproc_reload.sh TPTP_ROOT [bin/tptp_inproc]
#   Build the binary with
#   make bin/tptp_inproc WL_INCLUDE=<directory holding WolframLibrary.h>.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
TPTP_ROOT=${1:?usage: $0 TPTP_ROOT [bin/tptp_inproc]}
BIN=${2:-$ROOT/bin/tptp_inproc}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
PROBS="AGT/AGT008+1 AGT/AGT011+1 AGT/AGT013+2 AGT/AGT024+1 AGT/AGT025+1 PUZ/PUZ140^1 SYO/SYO257^5"
for k in 1 2; do
  for q in $PROBS; do
    p=${q#*/}
    (
      ulimit -v 4194304
      TPTP=$TPTP_ROOT "$BIN" --wall=15 "$TPTP_ROOT/Problems/$q.p" > "$TMP/$p.$k" 2> /dev/null
      echo $? > "$TMP/$p.$k.rc"
    ) &
  done
done
wait
fail=0
for k in 1 2; do
  for q in $PROBS; do
    p=${q#*/}
    rc=$(cat "$TMP/$p.$k.rc")
    st=$(sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' "$TMP/$p.$k" | head -1)
    if [ "$rc" != 0 ] || [ -z "$st" ]; then
      echo "  FAIL $p (run $k): exit $rc, status '${st}'"
      fail=1
    fi
  done
done
if [ $fail -ne 0 ]; then
  echo "INPROC RELOAD FAILED"
  exit 1
fi
echo "inproc_reload: ok"
