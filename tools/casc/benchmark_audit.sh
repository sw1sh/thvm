#!/bin/bash
# Linux. Audit local benchmark archives in the same environment as the paired run.
set -euo pipefail
export LC_ALL=C
ulimit -v 1048576
ulimit -c 0
: "${TPTP:?TPTP root}"
dest=$(realpath "$1")
jobs=${2:-8}
[[ "$jobs" -ge 1 ]]
sha256sum --quiet -c "$dest/manifest"
stage=$(mktemp -d "$dest/audit.XXXXXXXX")
trap 'rm -r -- "$stage"' EXIT
export dest stage
cd "$dest"
sort -n table.* > "$stage/records"
awk 'NR==FNR {
    if (NF!=4 || $1!=FNR-1 || $2!~/^[A-Za-z0-9._+^-]+$/ || seen[$2]++) exit 1
    n[FNR]=$2; div[FNR]=$3; first[FNR]=$4; size=FNR; next
  }
  NF!=33 || $1!=FNR-1 || $3!=n[FNR] || $4!=div[FNR] || $5!=first[FNR] {exit 1}
  END{if(!size || NR!=2*size)exit 1}' plan "$stage/records"

audit() (
  set -euo pipefail
  i=$1 n=$2
  dir=$stage/$i
  mkdir "$dir"
  cd "$dir"
  tar -xzf "$dest/logs/$n.tgz"
  sha256sum --quiet -c digest
  sha256sum "$TPTP/Problems/${n:0:3}/$n.p" *.out *.err | cmp - digest
  awk -v n="$n" -v i="$i" -v tb="$(stat --format=%s thvm.out)" -v vb="$(stat --format=%s vampire.out)" '
    BEGIN {OFS="\t"}
    FILENAME=="result" {
      if ($1!=n || NF!=31 || FNR!=1)exit 2
      split("thvm.out vampire.out legacy.out strict.out",logs)
      for (j=1;j<=4;j++) {
        f=logs[j]; k=4+(j-1)*7
        st[f]=$k; ex[f]=$(k+4); nb[f]=$(k+5); ne[f]=$(k+6)
      }
      next
    }
    FILENAME=="digest" {
      if(FNR==1)input=$1
      else sha[$2]=$1
      next
    }
    /% SZS status / {
      name=$0; sub(/^.*% SZS status /,"",name); sub(/[^a-zA-Z].*$/,"",name)
      if(!length(name))next
      if(FILENAME in actual && name!=actual[FILENAME])diff[FILENAME]++
      if(!(FILENAME in actual))actual[FILENAME]=name
      last[FILENAME]=name
    }
    /% SZS output start / {b[FILENAME]++}
    /% SZS output end / {e[FILENAME]++}
    FILENAME=="vampire.out" {
      if(/% Detected a higher-order problem, will run a greedy HOL sequence/)hol=1
      if(/% Detected formulas, will run a generic FOF schedule/)fof=1
      if(/% Will run a generic schedule for satisfiability detection/)sat=1
      if(/% Termination reason: Time limit/)tl=1
    }
    /% bad step: / {bad[FILENAME]=$4}
    END {
      for(f in st){
        if(st[f]=="-"||st[f]=="NoProof"){if(f in sha) exit 3;continue}
        if(!(f in sha))exit 4
        ok=(f in actual?actual[f]:"NoStatus")
        if(st[f]~/^Signal[0-9]+$/&&ex[f]==128+substr(st[f],7))ok=st[f]
        if(st[f]=="HardTimeout" && ex[f]==137)ok=st[f]
        # A failed portfolio can emit its child answers before the final
        # timeout. Older workers saved the first status in this case.
        if (diff[f] && ex[f]!=0 && last[f]~/^(Timeout|GaveUp|Error|Unknown)$/ &&
            (f=="thvm.out" || f=="vampire.out") && (st[f]==ok || st[f]==last[f])) {
          print "Earlier status",n,f,actual[f],"final",last[f] > "/dev/stderr"
          ok=st[f];diff[f]=0
        }
        if(st[f]!=ok || nb[f]!=b[f]+0 || ne[f]!=e[f]+0 || diff[f]>0){
          print "Status or output block mismatch",i,n,f,st[f],actual[f] > "/dev/stderr"
          exit 5
        }
      }
      print i,n,input,sha["thvm.out"],sha["vampire.out"],tb,vb,fof+0,sat+0,tl+0,actual["thvm.out"],actual["vampire.out"],bad["legacy.out"],bad["strict.out"],hol+0,last["thvm.out"],last["vampire.out"]
    }' result digest *.out > "$stage/r.$i"
  printf '%s\t' "$i" > "$stage/t.$i"
  cat result >> "$stage/t.$i"
  rm -r -- "$dir"
)
export -f audit
xargs -P "$jobs" -n4 bash -c 'audit "$1" "$2"' _ < plan
sort -n "$stage"/t.* | cmp - <(cut -f1,3- "$stage/records")
printf 'PairOrder\tProblem\tInputSHA256\tFindProofSHA256\tVampireSHA256\tFindProofTextBytes\tVampireTextBytes\tVampireGenericFOF\tVampireGenericSAT\tVampireTimeLimit\tFindProofPrinted\tVampirePrinted\tLegacyFlag\tStrictFlag\tVampireHOL\tFindProofFinal\tVampireFinal\n' > "$stage/header"
sort -n "$stage"/r.* >> "$stage/header"
mv "$stage/header" integrity.tsv
sha256sum integrity.tsv
wc -l integrity.tsv
