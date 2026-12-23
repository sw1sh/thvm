# Floors: machine axioms, the roofline bound and sound pruning

Stage 5 of [formal_kernels.md](formal_kernels.md). A kernel's floor is the
least time any run of it can take: for each resource, what the run must
demand of it over what the machine supplies per cycle, the largest of
these quotients. It is the roofline lower bound, the "floor" of the Open
Kernel Challenge ([okc_postmortem.md](okc_postmortem.md)), and it is only as true
as the machine figures under it, so each figure is an upper bound with its
source. There are four pieces:

- `tests/atp/kernel_cost/Roofline.wl` proves the bound, the count of
  distinct elements an affine index reads, and the rule that makes pruning
  a search by floors sound, as TypeTheory theorems.
- `src/codegen/profile.c` keeps, beside Stage 4's closed form for ops and
  bytes, what any run must do: lanes, distinct bytes read and written.
- `src/codegen/roofline.c` holds the machine records for a CPU core and a
  CUDA device and computes the floor.
- `THVM_KERNEL_PROFILE` prints each kernel's fastest fire beside its floor,
  and BEAM search (`src/codegen/autotune.c`) skips a candidate whose floor
  exceeds the best time so far.
- In the Wolfram Language, a `TKernel`'s `"Bytes"`, `"FloorUs"` and
  `"FloorTerms"` give the estimate, the floor and each resource's bound
  (the THVMLink tutorial `FormalKernels`).

## The theorems

All eight declarations are proved over the natural numbers of
`TypeTheoryEnvironment["Integers"]`:

| Declaration | Statement |
| --- | --- |
| `usageTotal[u, t]` | the use of one resource over cycles 0 to t-1, `u[s]` its use in cycle s |
| `capacityBound` | if no cycle uses more than c, then `usageTotal[u, t] <= c t` |
| `roofline` | a run of t cycles that meets a demand w on a resource of capacity c per cycle has `w <= c t` |
| `affineValue[c, x, k]` | the sum of `c[j] x[j]` for j < k: the element an index with coefficients c reads at loop point x |
| `affineMonotone` | `x <= d` on every axis gives `affineValue[c, x, k] <= affineValue[c, d, k]` |
| `affineStep` | `a, b <= s < c` and `a + c i == b + c j` give `i == j` and `a == b` |
| `mixedRadixInjective` | if every coefficient exceeds the span of those before it, `c[j] > affineValue[c, d, j]`, then equal elements come from equal points of the box `x <= d` |
| `pruneSound` | if every candidate measures at least its floor less one tick, a candidate whose floor exceeds the best time by more than a tick measures slower than the best |

`roofline` read once per resource gives time >= demand / capacity for each,
so the time is at least the largest quotient. `mixedRadixInjective` is what
lets the floor count distinct elements without enumerating them: an index
whose coefficients, sorted by size, each exceed the span of the smaller
ones reads as many distinct elements as its loop box has points.

## What a run must do

The estimate walk of [cost_semantics.md](cost_semantics.md) now also keeps,
as closed forms in the loop extents:

- **Lanes**: each op the floor counts times its lane bytes, the narrowest
  element among its value and the operands its instruction reads (a compare
  yields one byte; an IWHERE's lanes are its branches'). A conversion
  (CAST, BITCAST) is not counted, as it may cost nothing.
- **Floating-point lanes**: the same sum over floating-point ADD, MUL,
  RECIP, EXP2, LOG2, SQRT, SIN, POW, compares and reductions, which only
  floating-point pipes execute. A negation, select or bit operation may run
  on integer units and counts in the first sum alone.
- **Tensor-core lanes**: the counted ops times the narrowest element of the
  whole kernel. A tensor core's bytes per cycle are the same at every input
  precision (A100: 1024 TF32, 2048 FP16 and 4096 INT8 operations per cycle
  per multiprocessor), so counting at the narrowest element is a lower
  bound whatever precision the kernel feeds it.
- **Distinct bytes** read and written per buffer. Each access every run
  makes (a store, or a load outside the branches of every IWHERE) has its
  address read as `sum(coef * RANGE) + offset`. Its axes are taken in order
  of growing |coef|, each kept while it exceeds the span of those kept
  before, and the product of the kept extents is a count of distinct
  elements by `mixedRadixInjective`; a negative coefficient reflects its
  axis. The count is no less than the longest axis alone, is capped at the
  buffer's size, and is one element for an address that is not affine.
  A buffer's bytes are its largest access's.

A loop of extent 0 makes the floor 0: the run may do nothing.
`tests/test_kernel_floor.c` holds these to exact values:

| Kernel | Loads | Stores | Lanes | Note |
| --- | --- | --- | --- | --- |
| add, n = 2^20 f32 | 8n | 4n | 4n | contiguous: exact |
| n + broadcast scalar | 4n + 4 | 4n | 4n | broadcast reads one element |
| transpose 256x1024 + 1024x256 | 32 m^2 | 16 m^2 | 16 m^2 | m = 256; strides separate |
| slice n[:n/2] + n/2 | 4n | 2n | 2n | the slice reads only its half |
| pad n/2 to n + n | 4n to 6n | 4n | 8n | the padded load is under an IWHERE branch |
| matmul 256^3 | 8 m^2 | 4 m^2 | 8 m^3 | operands read once each |
| sum of n x 7 over axis 1 | 28n | 4n | 28n | |
| half add, n | 4n | 2n | 2n | two-byte lanes |

## The machine records

Each figure bounds every machine the record covers. The floor of a CPU
kernel is that of one core, as `backend/cpu/jit.c` runs a kernel as one
call; a CUDA kernel occupies at most min(blocks, multiprocessors)
streaming multiprocessors (SMs) and issues from at most its warps.

| Figure | CPU core | CUDA device | Source |
| --- | --- | --- | --- |
| clock | cpufreq maximum, else vendor boost (EPYC 9255: 4.3 GHz), else 6.2 GHz x86-64, 5.0 GHz arm64 | NVIDIA Management Library (NVML) maximum SM clock, else 3.5 GHz | `acpi-cpufreq` is not trusted, as it reports AMD's base clock; the rated boost CUDA reports is below the maximum (RTX A6000: 1800 against 2100 MHz) |
| vector bytes | 32 for a native x86-64 just-in-time (JIT) compile (AVX2, `-mno-avx512f`), 16 otherwise, or the build's own vector width if wider (the walker) | 128 (32 lanes of 4 bytes) | compiler flags; warp width |
| instructions per cycle | 12 issue, 4 floating-point | 4 per SM | Zen 5, Golden Cove, Apple M4, Neoverse V2 port counts; 4 warp schedulers per SM since Maxwell |
| ops per lane per instruction | 3, 2 floating-point | 4, 2 floating-point | a fused multiply-add, an address computation (LEA) or a three-input logic op (LOP3) stays within these |
| load, store bytes per cycle | 4 and 2 vectors | 128 per SM each | load and store ports; an L1 serves at most 128 bytes per cycle |
| tensor-core bytes per cycle | none | twice the dense FP16 operations per cycle per SM: 1024 (Volta, Turing, GA10x, AD10x, GB20x), 2048 (A100), 4096 (H100), 8192 (B200) | NVIDIA peak rates over SM count and clock |
| cache | 2 GB | L2 + 256 KB per SM | AMD's 1152 MB V-Cache EPYC; the largest L1 |
| memory bandwidth | 6000 GB/s | twice the memory clock times the bus width | MI300A's 5.3 TB/s; driver attributes |

The five terms of the floor are ops (lanes over issue x vector x ops per
lane), floating-point ops (the same with the floating-point figures), loads
and stores (distinct bytes over the port bytes per cycle per unit used),
and memory (bytes read beyond what the caches hold, over the bandwidth). A
tensor-core kernel's ops term uses the tensor-core lanes and rate. A route
the floor does not model has floor 0: the Basic Linear Algebra Subprograms
(BLAS), a custom program, Metal. The
CPU floor predicts the route before any run: 0 if `cpu_blas_takes` accepts
the kernel, else the wider vector of the JIT's and the walker's, as the JIT
can decline a kernel the walker then runs.

## Checking it

`THVM_KERNEL_PROFILE` adds three columns: each kernel's fastest fire, the
floor at it, and the floor over (fastest + 1 us) in percent. A kernel any
fire of which, CPU wall time or CUDA event time, ran faster than its floor
allows is marked `!`; only a wrong machine figure can cause one. Over the
Python test suite on one core of an EPYC 9255 (25,350 kernel rows, 3,246
with a nonzero floor) no row is marked. The floors are loose: the median
floor is 0.1% of the fastest fire, the 99th percentile 3.4%, the largest
12.4%. On `test_kernel_floor`'s kernels the floors are 15.2 us against 82
to 126 us for the adds, 53.3 us against 1.1 ms for the reduction.

On an A100 (80 GB, `THVM_CUDA_GPU_TIME=1`) the Python tests, a training
step and a BEAM search give 10,196 rows, 974 with a nonzero floor, and none
is marked: the median floor is 0.3% of the fastest fire, the 99th
percentile 11.6%, the largest 27.8% (`x + 1` over 67,108,864 floats: 97 us
of memory traffic against 349 us). Only the wall time of a launch that had
failed ever beat a floor, so a failed launch is now an error, not a
measurement.

## Pruning

`kautotune_bench_seq` applies a candidate's opts, computes its floor, and
skips it uncompiled if the floor exceeds the best time so far by more than
the timer's microsecond (`pruneSound`). `THVM_AUTOTUNE_TRACE` names each
pruned sequence with its floor; `kernel_autotune_pruned()` counts them.

On one CPU core the candidates of a kernel share its floor unless their
route changes. A 512x512x512 matmul runs through BLAS (floor 0) in 800 us;
its UPCAST candidates leave BLAS for the JIT, where the floating-point
term alone is 975 us, so BEAM=2 skips all four without compiling them. On
CUDA the floor also grows as a candidate's grid occupies fewer SMs, but on
an A100 pruning has nothing to skip: with every candidate measured, the 920
candidates of BEAM=2 over matmuls, convolutions, reductions and elementwise
kernels ran at 4 times their floor or slower, and no floor passed the best
time of its kernel. A floor that prunes there needs a tighter model than
the five terms (launch cost, latency, partly filled warps).

## What is trusted

The TypeTheory kernel for the eight theorems. For the C side, the machine
figures and their sources in the table, and the hypotheses that the
compiler fuses no more ops into one lane of one instruction than the
ops-per-lane figure and removes none (no algebra below the UOp graph, such
as an integer loop of a constant folded to a product), that buffers are
not compressed (A100's compute data compression is opt-in at allocation),
and that `cpu_blas_takes` accepts exactly the kernels BLAS runs. The C
count of distinct bytes follows `mixedRadixInjective` but is not extracted
from it.

## Limits

- The floors are lower bounds only. An upper bound needs a schedule model
  (work and span with per-level bandwidth) and proves that model's
  prediction, not the machine's.
- The CPU memory term is vacuous below 2 GB, because one record covers
  every CPU. A record per machine (cache sizes from `sysfs`, measured
  bandwidth per level) would bound traffic beyond each level and tighten
  the floor of large kernels by an order of magnitude; the bandwidths would
  then be measured hypotheses rather than vendor ceilings.
- The CUDA record follows the vendors' figures and has been checked against
  measured times on one device, an A100; on another, the profile's `!`
  column is the check to run.
- Metal kernels, BLAS calls and custom programs have floor 0.

## Reproducing

```bash
make bin/test_kernel_floor && bin/test_kernel_floor
THVM_KERNEL_PROFILE=100000 python -m pytest py/tests   # the floor% and ! columns
BEAM=2 AUTOTUNE_CACHE=0 THVM_AUTOTUNE_TRACE=1 python script.py   # PRUNED lines
cd tests/atp/kernel_cost
TYPETHEORY=/path/to/TypeTheory wolframscript -f roofline.wls
```

Run the TypeTheory check memory-capped. It proves all eight declarations
in about 30 seconds on two cores.
