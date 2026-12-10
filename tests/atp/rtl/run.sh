#!/bin/bash
# run.sh [WORKDIR]: prove tiny-gpu's instruction periods from its RTL with SymbiYosys (docs/research/rtl.md).
#
# Fetches tiny-gpu at the pinned commit into WORKDIR (default external/tiny-gpu; tiny-gpu ships without a license,
# so the repo keeps only the harness), converts its SystemVerilog with sv2v, runs every task of core_latency.sby and
# gpu_latency.sby, then the mutants below, each a period off by one cycle, which must be refuted. Needs yosys, sby,
# yices, ABC and the slang plugin (the OSS CAD Suite) and sv2v on PATH. Prints one line per task and per mutant;
# exits 1 unless every task passes and every mutant fails.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
W=${1:-$HERE/../../../external/tiny-gpu}
PIN=02b6c2ce223f606051a6d3a35ca942fbb1dffde2
mkdir -p "$W" && cd "$W" || exit 1
if [ ! -f src/core.sv ]; then
  curl -fsSL "https://codeload.github.com/adam-maj/tiny-gpu/tar.gz/$PIN" | tar -xzf - --strip-components=1 || exit 1
fi
mkdir -p formal && sv2v -w formal/tinygpu.v src/*.sv || exit 1
cp "$HERE"/core_latency.sv "$HERE"/core_latency.sby "$HERE"/gpu_latency.sv "$HERE"/gpu_latency.sby formal/
cd formal || exit 1

ok=1
for job in core_latency gpu_latency; do
  sby -f $job.sby > $job.log 2>&1 || ok=0
  grep -E 'DONE \(' $job.log | sed -E 's/^SBY [0-9:]+ //'
done

# mutant FILE TASK SED: FILE with SED applied must fail TASK.
mutant() {
  rm -rf mutant && mkdir mutant && cp tinygpu.v ./*.sv ./*.sby mutant/ && sed -E "$3" "$1" > "mutant/$1"
  if cmp -s "$1" "mutant/$1"; then
    echo "mutant did not apply: $3"
    ok=0
    return
  fi
  (cd mutant && sby -f "${1%.sv}.sby" "$2" > log 2>&1)
  if grep -q 'DONE (FAIL' mutant/log; then
    echo "mutant refuted: $1 $3 ($(grep -m1 -oE 'Assert failed in [^:]+: [^ ]+' mutant/log))"
  else
    echo "mutant survived: $1 $3"
    ok=0
  fi
}
mutant core_latency.sv t2_w3 's/: fwait \+ 8;/: fwait + 9;/'
mutant core_latency.sv t2_w3 's/fwait \+ dmax\[T\] \+ 10/fwait + dmax[T] + 9/'
mutant core_latency.sv t2_w3 's/since >= fwait \+ 7/since >= fwait + 6/'
mutant gpu_latency.sv k2_bmc 's/fwait == F \+ 2/fwait == F + 1/'
mutant gpu_latency.sv k2_bmc 's/\(rounds - 1\) \* \(D \+ 6\)/(rounds - 1) * (D + 5)/'
[ $ok = 1 ]
