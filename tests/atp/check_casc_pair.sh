#!/usr/bin/env bash
# Linux smoke test for the paired process timer, proof gating and resume checks.
set -euo pipefail
cd "$(dirname "$0")/../.."
d=$(mktemp -d)
trap 'rm -r -- "$d"' EXIT
export TPTP=$d DRIVER=$d/driver VAMPIRE=$d/vampire CHECKER=$d/checker
${CC:-cc} -O2 -Wall -Wextra -Werror -std=c11 tools/casc/benchmark_pair.c -o "$d/worker"
cat > "$d/stub" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
case ${0##*/} in
  driver)
    test "$*" = "--wall=15 --proof $TPTP/example"
    test "$THVM_ATP_SCHED_MAX_PAR" = 1
    test "$THVM_ATP_RSS_ABORT_MB" = 2048
    echo T >> order
    case $TEST in
      sat) echo '% SZS status Satisfiable'; exit 0 ;;
      signal) echo '% SZS status Theorem'; kill -TERM $$ ;;
      error) echo 'unable to solve' >&2; exit 1 ;;
    esac
    echo '% SZS status Theorem'
    echo '% SZS output start Proof'
    if [[ $TEST != partial ]]; then echo '% SZS output end Proof'; fi ;;
  vampire)
    mode=casc
    if [[ $TEST = sat || $TEST = nested ]]; then mode="portfolio --schedule casc_sat"; fi
    test "$*" = "--mode $mode --cores 1 -t 15 --memory_limit 2048 --proof tptp $TPTP/example"
    echo V >> order
    if [[ $TEST = nested ]]; then
      echo '% SZS status Satisfiable'
      echo '% SZS status Satisfiable'
      echo '% SZS status Timeout'
      exit 1
    fi
    echo '% SZS status Timeout' ;;
  checker)
    test "$*" = "--check --szs thvm.out"
    test "$THVM_PROOFCHECK_ATP" = 0
    test "$THVM_PROOFCHECK_WALL" = 20
    cmp input "$TPTP/example"
    echo "$THVM_PROOFCHECK_STRICT" >> order
    if [[ $THVM_PROOFCHECK_STRICT = 1 ]]; then
      echo '% SZS status Unknown'
    else
      echo '% SZS status VerifiedGood'
    fi ;;
esac
STUB
chmod +x "$d/stub"
for f in "$DRIVER" "$VAMPIRE" "$CHECKER"; do ln -s stub "$f"; done
echo '% example' > "$d/example"

pair() (
  export TEST=$1
  mkdir "$d/$1"
  cd "$d/$1"
  "$d/worker" "$DRIVER" "$VAMPIRE" "$CHECKER" "$d/example" "$2" "$3" test > row
  test "$(tr -d '\n' < order)" = "$4"
  awk -F '\t' -v status="$5" -v legacy="$6" -v strict="$7" -v code="$8" '
    NF != 31 || $4 != status || $5 <= 0 || $8 != code || $11 != "Timeout" ||
    $18 != legacy || $25 != strict { exit 1 }
    END { if (NR != 1) exit 1 }' row
)
pair proof FOF T TV01 Theorem VerifiedGood Unknown 0
pair partial MIX V VT Theorem NoProof NoProof 0
pair sat THN V VT Satisfiable - - 0
pair signal UEQ T TV Signal15 - - 143
pair error EPR T TV NoStatus - - 1
pair nested THN T TV01 Theorem VerifiedGood Unknown 0
awk -F '\t' '$9!=1 || $10!=1 || $19<=0 || $26<=0 {exit 1}' "$d/proof/row"
awk -F '\t' '$9!=1 || $10!=0 || $19!=0 || $26!=0 {exit 1}' "$d/partial/row"

# A partial set or repeated problem must never produce a resumable manifest.
for n in 2 9823; do
  awk -v n="$n" 'BEGIN{for(i=0;i<n;i++)print "ABC000-1\tCNF\tUEQ\tUnsatisfiable"}' > "$d/bad"
  if bash tools/casc/benchmark_casc.sh "$d/worker" "$d/bad" "$d/run"; then
    echo "accepted invalid benchmark list" >&2
    exit 1
  fi
  test ! -e "$d/run/manifest"
done
# An excluded input invalidates the list even when the count is right.
for n in SWV238+1 SWV238-10; do
  awk -v n="$n" 'BEGIN{for(i=1;i<9823;i++) print "ABC"i"-1\tCNF\tUEQ\tUnsatisfiable"; print n"\tCNF\tUEQ\tUnsatisfiable"}' > "$d/bad"
  if bash tools/casc/benchmark_casc.sh "$d/worker" "$d/bad" "$d/run"; then
    echo "accepted excluded input" >&2
    exit 1
  fi
  test ! -e "$d/run/manifest"
done
# Part 25 has no jobs. It creates a valid manifest without launching a solver.
awk 'BEGIN{for(i=0;i<9823;i++) print "ABC"i"-1\tCNF\tUEQ\tUnsatisfiable"}' > "$d/all"
runner() {
  bash tools/casc/benchmark_casc.sh "$d/worker" "$d/all" "$d/valid" 25 1
}
if runner; then exit 1; fi
test -s "$d/valid/manifest"
test -f "$d/valid/part.25"
mv "$d/valid/part.25" "$d/empty"
# Both copies remain available. Checking hashes at the old paths alone
# fails to catch a different executable supplied by a resumed invocation.
cp "$DRIVER" "$d/replacement"
printf '\n' >> "$d/replacement"
if DRIVER="$d/replacement" runner 2>"$d/resume"; then exit 1; fi
test ! -f "$d/valid/part.25"
if TPTP="$d/proof" runner 2>"$d/resume"; then exit 1; fi
test ! -f "$d/valid/part.25"
if runner; then exit 1; fi
test -f "$d/valid/part.25"
# One block for the whole plan leaves part 1 empty.
if bash tools/casc/benchmark_casc.sh "$d/worker" "$d/all" "$d/valid" 1 1 9823; then exit 1; fi
test -f "$d/valid/part.1"
test ! -s "$d/valid/part.1"
# SAMPLE names the size of the list on another TPTP release, which must match exactly too.
if SAMPLE=9801 bash tools/casc/benchmark_casc.sh "$d/worker" "$d/all" "$d/release" 1 1 9801; then exit 1; fi
test ! -e "$d/release/manifest"
head -9801 "$d/all" > "$d/fewer"
if SAMPLE=9801 bash tools/casc/benchmark_casc.sh "$d/worker" "$d/fewer" "$d/release" 1 1 9801; then exit 1; fi
test -s "$d/release/manifest"
test "$(wc -l < "$d/release/plan")" = 9801

# Recover the table and independently read the prover and checker streams.
out=$d/audit
mkdir -p "$out/logs" "$d/Problems/tes"
cp "$d/example" "$d/Problems/tes/test.p"
printf '0 test FOF T\n' > "$out/plan"
sha256sum "$out/plan" > "$out/manifest"
pack() (
  cd "$d/proof"
  { printf '0\t0\t'; cat result; } > "$out/table.0"
  tar -czf "$out/logs/test.tgz" result digest *.out *.err
)
(
  cd "$d/proof"
  cp row result
  sha256sum "$d/Problems/tes/test.p" *.out *.err > digest
)
pack
audit() {
  bash tools/casc/benchmark_audit.sh "$out" 1
}
audit
awk -F '\t' 'NR==2 && ($2!="test" || $11!="Theorem" || $12!="Timeout"){exit 1} END{if(NR!=2)exit 1}' "$out/integrity.tsv"
sed -i 's/Theorem/Unsatisfiable/' "$out/table.0"
if audit > "$d/changed" 2>&1; then exit 1; fi
sed -i 's/Theorem/Unsatisfiable/' "$d/proof/result"
pack
if audit > "$d/wrong-status" 2>&1; then exit 1; fi
# A failed portfolio can print a subordinate success before its timeout.
cp "$d/nested/vampire.out" "$d/proof/vampire.out"
awk 'BEGIN{OFS="\t"}{$11="Satisfiable";$15=1;print}' "$d/proof/row" > "$d/proof/result"
(cd "$d/proof";sha256sum "$d/Problems/tes/test.p" *.out *.err > digest)
pack
audit
awk -F '\t' 'NR==2 && ($12!="Satisfiable" || $17!="Timeout"){exit 1}' "$out/integrity.tsv"
echo extra >> "$d/proof/strict.err"
pack
if audit > "$d/corrupt" 2>&1; then exit 1; fi
echo "paired CASC timing and audit checks passed"
