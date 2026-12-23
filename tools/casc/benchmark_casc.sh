#!/bin/bash
# benchmark_casc.sh WORKER MANIFEST DEST [PART [JOBS [BLOCK]]]: part PART of the plan in blocks of BLOCK.
# SAMPLE is the number of inputs the manifest must have, 9823 for the published sample on TPTP v10.0.0.
# Linux, per-pair CPU pinning. Reuse an output directory only for the same manifest and binaries.
set -euo pipefail
export LC_ALL=C
ulimit -c 0
ulimit -v 4194304
unset THVM_TPTP_LANE THVM_TPTP_TRACE THVM_FMB_TRACE THVM_ATP_PROOF_SHORTEN
unset THVM_PROOFCHECK_STRICT THVM_PROOFCHECK_ATP
: "${TPTP:?TPTP root}" "${DRIVER:?tptp_inproc binary}" "${CHECKER:?FindProof binary}" "${VAMPIRE:?Vampire binary}"
worker=$(realpath "$1")
input=$(realpath "$2")
mkdir -p "$3"
dest=$(realpath "$3")
part=${4:-0}
jobs=${5:-14}
block=${6:-400}
sample=${SAMPLE:-9823}
export TPTP DRIVER CHECKER VAMPIRE worker dest
for f in "$DRIVER" "$CHECKER" "$VAMPIRE" "$worker"; do
  [[ $f = /* && -x "$f" ]]
done
[[ "$TPTP" = /* && "$jobs" -ge 1 && "$part" -ge 0 && "$block" -ge 1 ]]
manifest() {
  sha256sum "$input" "$DRIVER" "$CHECKER" "$VAMPIRE" "$worker" "$dest/plan" "$0"
}
if [ ! -e "$dest/manifest" ]; then
  awk -F '\t' -v size="$sample" '
    NF != 4 || $1 !~ /^[A-Za-z0-9._+^-]+$/ || $3 !~ /^[A-Z0-9]+$/ || seen[$1]++ {bad=1}
    # Excluded by benchmark_tables.wl.
    $1 ~ /^SWV238(\+1|-10)$/ {bad=1}
    {rows[NR-1]=$1" "$3}
    END {
      if(bad || NR!=size)exit 1
      for(i=0;i<NR;i++) print i,rows[(3691*i)%NR],i%2?"V":"T"
    }' "$input" > "$dest/plan"
  mkdir -p "$dest/rows" "$dest/logs" "$dest/tmp"
  printf '%s\n' "$TPTP" > "$dest/tptp-root"
  manifest > "$dest/manifest"
elif ! manifest | cmp -s - "$dest/manifest" || ! printf '%s\n' "$TPTP" | cmp -s - "$dest/tptp-root"; then
  echo "Benchmark paths or digests changed. Use a new output directory." >&2
  exit 1
fi
awk -v k="$part" -v m="$block" 'int($1/m)==k' "$dest/plan" > "$dest/part.$part"
test -s "$dest/part.$part"
export part
xargs -P "$jobs" -n4 --process-slot-var=CORE bash -c '
 set -euo pipefail
 index=$1 n=$2 div=$3 first=$4
 if [[ -s "$dest/rows/$n" && -s "$dest/logs/$n.tgz" ]];then exit 0;fi
 p=$TPTP/Problems/${n:0:3}/$n.p
 dir=$(mktemp -d "$dest/tmp/$n.XXXXXXXX")
 cd "$dir"
 taskset -c "$CORE" timeout -k 3 145 "$worker" "$DRIVER" "$VAMPIRE" "$CHECKER" "$p" "$div" "$first" "$n" > result
 awk -F "\t" "NF!=31 {exit 1} END{if(NR!=1)exit 1}" result
 sha256sum "$p" *.out *.err > digest
 tar -czf "$dest/logs/$n.tmp" result digest *.out *.err
 mv "$dest/logs/$n.tmp" "$dest/logs/$n.tgz"
 printf "%s\t%s\t" "$index" "$CORE" > row
 cat result >> row
 mv row "$dest/rows/$n"
 cd "$dest"
 rm -f -- "$dir"/{*.out,*.err,input,digest,result}
 rmdir "$dir"
' _ < "$dest/part.$part"
while read -r i n div first;do cat "$dest/rows/$n";done <"$dest/part.$part" > "$dest/table.$part"
test "$(wc -l < "$dest/table.$part")" = "$(wc -l < "$dest/part.$part")"
awk -v part="$part" 'function solved(s){return s~/^(Theorem|Unsatisfiable|ContradictoryAxioms|Satisfiable|CounterSatisfiable)$/}
 {t+=solved($6);v+=solved($13);strict+=$27=="VerifiedGood";bad+=$27=="VerifiedBad"||$20=="VerifiedBad";hard+=$6~/^Hard|^Signal/||$13~/^Hard|^Signal/}
 END{print "part",part,NR,"inproc",t,"Vampire",v,"strict",strict,"flagged",bad,"external",hard}' "$dest/table.$part"
df -h "$dest"|tail -1
