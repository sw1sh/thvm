# FindProof and Vampire on CASC problems

At 15 seconds per problem, FindProof returned **7,744 conclusive answers (78.83%)** and
Vampire 5.1.2 returned **8,075 (82.20%)** on the same 9,824 inputs. They agreed
on 7,382 answers. FindProof alone solved 362, Vampire alone solved 693,
and neither solved 1,387. They never reached opposite conclusions.

> **Correction.** The FindProof count is about 100 too high. The measured
> build (`18c457485`) could give two integers the same symbol after a
> search lane gave up, and then prove typed arithmetic (TFA) conjectures
> by false evaluations. It reported 273 of the 307 TFA problems, against
> 241 for Vampire. The same build with only that defect fixed solves 176
> in a new paired run under the same limits (Vampire: 227 in that run, on
> a slower host). No other category contains interpreted arithmetic. The
> counts, plots and tables on this page are the original measurements and
> will be replaced by a complete new run. See
> `tests/atp/atp_inproc_numeral_labels.sh`.

FindProof leads by 94 in unit equational logic (UEQ). Vampire leads by 182 in first-order form (FOF).

[Read the seven-page report](FindProof-vs-Vampire.pdf) or open the
[Wolfram Language tutorial](../../wl/THVMLink/docs/Tutorials/CASCBenchmarks.md).
The [paired measurements](../../wl/THVMLink/Assets/casc_15s.parquet)
ship with THVMLink as `CASC15s`. A second [paired table](../../wl/THVMLink/Assets/casc_15s_v501.parquet)
records the same comparison against Vampire 5.0.1 as `CASC15sV501`.

[![Cumulative solves by elapsed time and overlap](overview.png)](FindProof-vs-Vampire.pdf)

## What changes the comparison

| Inputs | Tested | FindProof | Vampire | Difference |
| --- | ---: | ---: | ---: | ---: |
| All distinct problems | 9,824 | 7,744 | 8,075 | -331 |
| Typed higher-order logic (THF) | 2,326 | 1,639 | 1,796 | -157 |
| Other seven categories | 7,498 | 6,105 | 6,279 | -174 |
| First-order form (FOF) category | 3,304 | 2,629 | 2,811 | -182 |
| Unit equational (UEQ) category | 750 | 676 | 582 | +94 |
| CASC-J13 selection from 2026 | 1,250 | 890 | 872 | +18 |

The last three rows overlap the earlier rows. These results describe the
public Vampire release and its selected schedules. The annual plot applies these two prover builds to the
available inputs from each competition. Official CASC results use the
competition's own hardware, systems and limits.

## CASC-J13 selection

FindProof solved **890 of 1,250** distinct problems on the 2026 lists,
compared with **872** for Vampire. All four division lists use the same
per-problem results as the full table.

| Division | Problems | FindProof | Vampire 5.1.2 | Difference | Strictly verified FindProof refutations |
| --- | ---: | ---: | ---: | ---: | ---: |
| UEQ | 400 | 330 | 246 | +84 | 330/330 |
| FOF | 400 | 260 | 271 | -11 | 232/260 |
| FNT | 150 | 96 | 83 | +13 | 58/64 |
| THF | 400 | 268 | 316 | -48 | 14/268 |

The FOF and FNT lists share 100 problems. FindProof solved 64 of them
and Vampire solved 44. Counting each once gives the 18-solve lead.
The strict checker could verify only 14 of the 268 higher-order
refutations. The table counts all conclusive solver answers.

## Elapsed time across 26 editions

On the 578 matching UEQ answers, FindProof was faster 389 times.
Its elapsed time on these inputs totaled 502.4 seconds against 933.7 for Vampire.
In FOF it was faster 295 times out of 2,521, with elapsed times of
5,082.0 and 1,683.9 seconds.

On all matching answers, FindProof finished first 2,759 times and Vampire
4,623 times, with 0 ties. Their summed elapsed times on these
problems were 10,974.6 and 4,951.6 seconds. On the full set, including
unsuccessful runs, they used 11.44 and 9.35 elapsed hours across workers.
The report also gives the mean cost per input when each inconclusive run
counts as 30 seconds (PAR-2).

## Control with Vampire 5.0.1

The same FindProof build ran again for each comparison. Both runs used
the same input order, limits and host. An unchanged solver can vary with
timing, so neither version is credited with the better of two runs.

| Inputs | FindProof | Vampire 5.0.1 | FindProof | Vampire 5.1.2 |
| --- | ---: | ---: | ---: | ---: |
| All | 7,727 | 6,654 | 7,744 | 8,075 |
| THF | 1,640 | 512 | 1,639 | 1,796 |
| FOF | 2,617 | 2,721 | 2,629 | 2,811 |
| UEQ | 677 | 576 | 676 | 582 |

Vampire 5.1.2 reported selecting a dedicated higher-order schedule on
2,089 problems. In the 5.0.1 run, 2,090 of the higher-order inputs went
through the general first-order schedule. The same FindProof executable
gained 36 and lost 19 solves between the two runs.

## What was measured

- CASC problem lists from 2001 through 2026 contain 10,769 distinct names.
  [TPTP 10.0.0](https://tptp.org/TPTP/Distribution/TPTP-v10.0.0.tgz)
  provides 9,824 of them. Each appears once in the timing table. The
  remaining 945 are outside the comparison. The year and division tables
  each count a name once per group. `ReferenceDivision` provides one disjoint
  grouping for the solver schedule.
- FindProof build `18c457485` ran through `bin/tptp_inproc --wall=15 --proof`,
  the in-process solver behind `TFindProof`. The timer excludes Wolfram Kernel
  startup, LibraryLink transfer and construction of a proof object.
  [Vampire 5.1.2](https://github.com/vprover/vampire/releases/tag/v5.1.2)
  (`ace333a`) and [5.0.1](https://github.com/vprover/vampire/releases/tag/v5.0.1)
  (`1b13eaf`) each used `--cores 1 -t 15 --memory_limit 2048 --proof tptp`.
  Both ran `--mode portfolio --schedule casc_sat` on SAT, FNT, TFN, THN and TNT
  and `--mode casc` elsewhere.
- The Linux host reported an AMD EPYC 9255, 32 virtual CPUs and 31 GiB of RAM.
  Fourteen workers ran pairs concurrently. Each pair used the same logical
  CPU for two successive fresh processes. We visited row `3691 i mod 9824`
  for zero-based index `i` and alternated which solver went first.
- Each solver had a 15-second internal limit, a 25-second process guard,
  a 4 GiB address-space limit and a 128 MiB limit per output file. FindProof
  used `THVM_ATP_RSS_ABORT_MB=2048`. Monotonic elapsed time covers startup
  through exit. CPU time and maximum resident memory come from `wait4`.
  A killed process earns no solve, even if it printed a status first.
  A conclusive answer must also have a zero process exit code. On
  `LCL698^1`, Vampire 5.1.2 printed `Satisfiable` in a failed strategy.
  The portfolio exited with code 1 and reported `Timeout` last.
  This was the only conflicting log across both runs.
  At exactly 15 elapsed seconds the counts were 7,744 and 8,073.
- Conclusive statuses are Theorem, Unsatisfiable, ContradictoryAxioms,
  Satisfiable and CounterSatisfiable. The first three count as refutations.
  `THVMCheck` records proof-text checking. `StrictCheck` requests replay
  against the original input. The checker ran after each pair with ATP
  fallback disabled, a 20-second internal limit and a 40-second process
  guard. Satisfiability answers and Vampire proofs received no replay here.

Strict replay returned VerifiedGood on 4,425 of 6,396 FindProof
refutations, Unknown on 1,971 and VerifiedBad on 0.
The full table keeps proof-text flags, inconclusive answers and
header disagreements. The tutorial examines individual cases.
Strict replay verified 676 of 676 UEQ refutations and
2,391 of 2,628 FOF refutations. The output limit stopped `SYN870-1` during model printing. The process
guard stopped `SWV541-1.010` after 25 seconds. Neither earns a solve.

## Regenerate the tables and plots

Run from the repository root with Wolfram Language and Poppler. The report
command reads the bundled measurements. It produces a self-contained
notebook with category, division and time controls, seven vector PDF pages,
a per-problem TSV file and eleven summary tables.

```bash
out=build/casc15
wolframscript -f tools/casc/benchmark.wls report "$out"
pdfunite "$out"/CASC-{1,2,3,4,5,6,7}.pdf "$out"/FindProof-vs-Vampire.pdf
pdftoppm -singlefile -scale-to 1650 -png "$out"/CASC-1.pdf "$out"/overview
```

To regenerate the control report, use a different output directory and pass
`wl/THVMLink/Assets/casc_15s_v501.parquet` after that directory. A single input
produces six pages. Passing a second input as the control adds the last page
and `Releases.tsv`. The notebook compares both pairs with the earlier build.

The previous FindProof measurement is build `6a30a395`. Both provers'
previous statuses and times remain in the `Previous*` columns.
`EarlierTHVMStatus` and `EarlierTHVMTime` refer to `268a8213`.
Differences between runs include host and timing variation.

## Repeat the paired experiment

The current scripts plan 9,823 inputs. They leave out `SWV238+1`, a
model of an attack on the Visa Security Module. In the published table
Vampire solved it and FindProof timed out. Without that row the published
counts are 7,744 and 8,074. The report and collector drop the same row
from older tables, so a new run and its controls share one denominator.

Run the following on Linux with GNU coreutils, GNU xargs, taskset, Clang,
the LibraryLink headers and a fresh output directory. Set `TPTP` to the
absolute path of the unpacked distribution, `VAMPIRE` to the absolute path
of the Vampire executable and `WL_INCLUDE` to the directory containing
`WolframLibrary.h`. Set `ENGINE` to the solver checkout being measured.
To repeat the published 9,824-input run use build `18c457485` (commit `3b7e4b7d2`), its input
Parquet file and the scripts at `27b2238ad`. The manifest step and the two Wolfram Language commands at the end can run
on another machine with Wolfram Language.

```bash
set -euo pipefail
export TPTP VAMPIRE
out="$PWD/build/paired"
prior="$ENGINE/wl/THVMLink/Assets/casc_15s.parquet"
wolframscript -f tools/casc/benchmark.wls plan "$out" "$prior"
make -C "$ENGINE" -j2 bin/tptp_inproc bin/FindProof CC=clang-14 \
    WL_INCLUDE="$WL_INCLUDE" HAVE_METAL= HAVE_CUDA= WL_TRACE=1 WL_ATP_MNF=1
clang-14 -std=c11 -O2 tools/casc/benchmark_pair.c -o "$out/worker"
export DRIVER="$ENGINE/bin/tptp_inproc" CHECKER="$ENGINE/bin/FindProof"
for part in {0..24}; do
    bash tools/casc/benchmark_casc.sh "$out/worker" "$out/manifest.tsv" "$out" "$part" 14
done
bash tools/casc/benchmark_audit.sh "$out"
wolframscript -f tools/casc/benchmark.wls collect "$out" "$prior" 18c457485 5.1.2
wolframscript -f tools/casc/benchmark.wls report "$out" "$out/casc_15s.parquet"
```

The last two arguments of `collect` label the actual FindProof revision and
Vampire release. Use the same paths and binaries to resume.
The script also checks that the TPTP path is unchanged. Each part covers up to 400
pairs. The runner checks SHA-256 digests and skips completed pairs with
archived output. `logs/NAME.tgz` contains both streams for each invocation,
a row without the two scheduling fields and hashes of the main problem
file and logs. Preserve the TPTP installation, including the axiom files,
for replay. The audit checks the digests, rereads the statuses and proof
markers and compares every archived result with its table row. It writes
`integrity.tsv` with input and output hashes and schedule markers.
Keep `integrity.tsv` beside `table.0` through `table.24` for collection.
The timed worker recorded the first status. The audit reads the first
and final statuses. On a nonzero exit the collector accepts a correction
only to an inconclusive verdict. The current worker records the last
status directly.
The collector checks the complete permutation, input labels and starting
order, then verifies a Parquet round trip.

Run `bash tests/atp/check_casc_pair.sh` on Linux and
`wolframscript -f tests/atp/check_casc_tables.wls` to test the runner and
analysis without running the corpus.
