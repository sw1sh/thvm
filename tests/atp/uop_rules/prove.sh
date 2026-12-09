#!/bin/bash
# prove.sh RUNDIR WALL [RULES]: run FindProof's in-process portfolio (bin/tptp_inproc,
# what TFindProof["TPTP" -> text] calls) and Vampire on every TPTP file of
# RUNDIR/manifest.tsv (only the rule IDs listed one per line in the file RULES, if
# given), WALL seconds each; writes RUNDIR/provers.tsv (path, prover, status, seconds).
# Build bin/tptp_inproc first (make bin/tptp_inproc); VAMPIRE names the Vampire binary
# (default: vampire on PATH), JOBS the parallelism (default: cores - 2).
set -u
run=$(cd "$1" && pwd) wall=${2:-10} rules=${3:-}
repo=$(cd "$(dirname "$0")/../../.." && pwd)
vampire=${VAMPIRE:-vampire}
jobs=${JOBS:-$(( $(getconf _NPROCESSORS_ONLN) - 2 ))}
one() {  # one PATH
    local f=$1 t0 st
    t0=$(date +%s.%N)
    st=$(cd "$repo" && timeout --kill-after=5 $((wall + 20)) bin/tptp_inproc --wall=$wall "$run/$f" 2>/dev/null \
        | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -n 1)
    printf '%s\tfindproof\t%s\t%.2f\n' "$f" "${st:-Crash}" "$(echo "$(date +%s.%N) - $t0" | bc)"
    t0=$(date +%s.%N)
    st=$(timeout --kill-after=5 $((wall + 20)) "$vampire" --mode casc -t $wall "$run/$f" 2>/dev/null \
        | sed -n 's/^% SZS status \([A-Za-z]*\).*/\1/p' | head -n 1)
    printf '%s\tvampire\t%s\t%.2f\n' "$f" "${st:-Crash}" "$(echo "$(date +%s.%N) - $t0" | bc)"
}
export -f one
export run wall repo vampire
if [ -n "$rules" ]; then
    awk -F'\t' 'NR==FNR{w[$1]=1; next} FNR>1 && w[$2]{print $4}' "$rules" "$run/manifest.tsv"
else
    tail -n +2 "$run/manifest.tsv" | cut -f4
fi | xargs -P "$jobs" -I{} bash -c 'one "$@"' _ {} > "$run/provers.tsv"
echo "provers: $(wc -l < "$run/provers.tsv") lines"
cut -f2,3 "$run/provers.tsv" | sort | uniq -c
