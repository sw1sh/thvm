# RTL: tiny-gpu's instruction periods and Vortex's dot product, proved from their Verilog

Stage 7 of [formal_kernels.md](formal_kernels.md). Stage 5
([roofline.md](roofline.md)) bounds a kernel's time from machine figures
that are measured or taken from vendors. For a GPU whose register-transfer
level (RTL) description is public, those figures can be theorems about the
hardware itself. This stage proves them for two open designs. For Vortex,
a GPU that runs OpenCL and Vulkan programs, it proves what the tensor
core's dot product returns in six formats, and when
([below](#vortexs-dot-product)). For the rest of this page the design is
tiny-gpu
([adam-maj/tiny-gpu](https://github.com/adam-maj/tiny-gpu), commit
`02b6c2ce`), an open teaching GPU of eleven instructions written in
SystemVerilog:

- `tests/atp/rtl/core_latency.sv` states one compute core's instruction
  periods for every program and every memory timing, and
  `core_latency.sby` proves them with SymbiYosys.
- `tests/atp/rtl/gpu_latency.sv` states them for the whole chip (the
  cores, the dispatcher and the two memory controllers), with the delay
  the controllers add and the most that contention between the cores adds.
- `tests/atp/rtl/gpu_live.sv` asks whether the chip serves every core's
  loads eventually: it does with two cores, and with three on one data
  channel the third can wait forever (`starve_tb.v` runs such a case).
- `tests/atp/rtl/run.sh` fetches the pinned commit, converts it to Verilog
  with sv2v, runs every proof and checks that wrong periods are refuted.

tiny-gpu ships without a license, so the repository keeps only the
harness; `run.sh` fetches the design into `external/tiny-gpu`.

## The core

A core runs one block of up to T threads in lockstep through a six-state
scheduler (fetch, decode, request, wait, execute, update). The harness
leaves everything the core reads free: the program words, the data, the
block id, the start signal, the thread count (1 to T, fixed for the block)
and both memories' timing, except that every request is answered by its
W-th cycle of waiting. For one instruction let f be the cycles its fetch
waited (request valid, not ready) and d the most cycles any lane's load or
store waited. Then the core requests the next instruction exactly

| Instruction | Period (cycles from one fetch request to the next) |
| --- | --- |
| NOP, BRnzp, CMP, ADD, SUB, MUL, DIV, CONST | f + 8 |
| LDR, STR | f + d + 10 |
| RET | none; the core's done rises f + 7 cycles after its fetch request |

and never later than W + 8 (or 2W + 10) cycles after the last request,
so the core cannot stall. The period does not depend on the operands,
the branch outcome or the thread count: with memories of fixed latency (a
fetch answered after F waiting cycles, a lane after D), the time of a block
from its first fetch to done is

```
a (F + 8) + m (F + D + 10) + F + 7
```

for any run that executes a non-memory and m memory instructions, along
whatever path its branches take. This is the shape of Stage 4's cost
writer ([cost_semantics.md](cost_semantics.md)), a count times a unit cost
per instruction class, with the unit costs now proved.

The proofs are unbounded: property-directed reachability (PDR, the `abc
pdr` engine) finds an inductive invariant, so the periods hold on runs of
any length, not only up to a depth.

| Task | Threads T | Wait bound W | Time |
| --- | --- | --- | --- |
| `t1_w3` | 1 | 3 | 4 s |
| `t2_w3` | 2 | 3 | 8 s |
| `t4_w3` | 4 | 3 | 40 s |
| `t2_w7` | 2 | 7 | 35 s |

A cover task reaches each case: a memory instruction whose fetch and lane
both waited W cycles, one with no waits at full thread count, a non-memory
instruction, and RET with done.

## The whole chip

`gpu_latency.sv` places the cores in tiny-gpu's top level, `gpu.sv`: K
cores of T threads, the dispatcher that hands each core its blocks, the
device control register that holds the thread count, and the two memory
controllers that share program memory's one channel and data memory's C
channels among the cores. The host writes the thread count, then raises
start and holds it; the program words and the data stay free. Program
memory answers a request after F waiting cycles and data memory after D.
The monitor watches each core's own ports, so f and d include whatever the
controllers and the other cores add. With n the core's thread count for
its block and R = ceil(n / C) the rounds its lanes take on C channels, for
every program:

- the periods are f + 8 and, for LDR and STR, f + d + 10, as for the core
  alone;
- f >= F + 2, and for LDR and STR d >= D + 4 + (R - 1)(D + 6): the program
  memory controller adds two cycles to a fetch, the core's register stage
  and the data controller four to a lane, and lanes past the first C wait
  for a channel in rounds of D + 6;
- when the kernel is one block, only core 0 runs and both bounds are
  equalities, so the periods are exactly F + 10 and
  F + D + 16 + (R - 1)(D + 6);
- f <= FH and d <= DH: the most that contention between the cores adds.

| Task | Cores K | Threads T | Channels C | F | D | FH | DH | Engine | Time |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `k2_t2_c1` | 2 | 2 | 1 | 0 | 0 | 6 | 22 | rIC3 | 238 s |
| `k2_bmc` | 2 | 2 | 1 | 0 | 0 | 6 | 22 | yices, depth 32 | 263 s |
| `f1d1_prove` | 2 | 2 | 1 | 1 | 1 | 8 | 26 | rIC3 | 26 min |
| `f2d3_prove` | 2 | 2 | 1 | 2 | 3 | 10 | 34 | rIC3 | 49 min |
| `t4c2_prove` | 2 | 4 | 2 | 0 | 0 | 6 | 22 | rIC3 | 3 h 26 min |

The bounds are tight: the cover task `cover_k2` reaches a fetch that
waited 6 cycles and a load that waited 22, both on core 1, which the
controllers serve after core 0, at steps 19 and 43 of a run (80 s). On an
idle chip a fetch waits 2 cycles and a load of two lanes on one channel
10, so a non-memory instruction takes 10 cycles and a memory instruction
22; with the second core contending, a fetch waits up to 4 cycles more and
a load up to 12 more, and a memory instruction takes up to 38.

ABC's PDR, which proves the core in seconds, did not finish the chip
within an hour. rIC3, an IC3 model checker in the OSS CAD Suite, proves
it: in 53 minutes with the contention bounds loose at 200 cycles, and in 4
minutes with the tight ones. super_prove, ABC's portfolio, proves the
tight statement independently in under 10 minutes. `k2_bmc` checks the same
assertions on every run of up to 32 cycles, which is enough to refute the
mutants below quickly. K is at least 2: with one core, the program memory
controller's index of its consumer has width `$clog2(1)` = 0, which sv2v
turns into part-selects that slang rejects.

Slower memories move the bounds to FH = 2F + 6 and DH = 4D + 22: on an
idle chip a fetch waits F + 2 and a load of two lanes 2D + 10, and the
other core adds F + 4 to a fetch and two rounds of D + 6 to a load, one
for each of its lanes. The cover tasks `f1d1_cover` and `f2d3_cover`
reach each bound. The default tasks are the three of F = D = 0 (the two
above and `cover_k2`); the others run on their own
(`sby -f gpu_latency.sby f2d3_prove`), and their times are on a 32-core
machine running other proofs beside them.

Four threads on two channels take the same two rounds: `t4c2_cover`
reaches the same bounds, 6 and 22, and `t4c2_prove` shows that nothing
exceeds them, in three and a half hours. Four threads
on one channel take four rounds, and the most a lane waits is above 60
cycles: rIC3 refutes DH = 49 and DH = 60, and the simulated run below
reaches 66; DH = 80 ran for nearly four hours without an answer.

### Reset

The harness holds reset for two cycles (`RC = 2`). The dispatcher resets
each core from a register it sets during its own reset
(`src/dispatch.sv:45-50`), so a core sees reset one cycle late. With reset
held for one cycle, a core runs that first cycle from its power-up state
while the memory controllers come out of reset, and a fetch it requests
then is answered after the core has been reset: when F >= 2 the answer
lands on the core's first real fetch, sooner than F + 2. `f2d3_bmc`
refutes the one-cycle reset at frame 13 on that lower bound. A host must
hold tiny-gpu's reset for at least two cycles.

### Three cores: a core can wait forever

With three cores on one data channel there is no bound to prove. The data
memory controller hands a free channel to the waiting consumer of lowest
index (`src/controller.sv:72-93` scans them from 0), so cores 0 and 1 can
keep the channel busy while core 2 waits. `gpu_live.sv` states the
property directly, on the harness of `gpu_latency.sv` without its
monitors: infinitely often, no lane of the last core is waiting for a data
channel. super_prove proves it for two cores (`live_k2`, 4 minutes) and
refutes it for three (`live_k3`, under a minute). yosys-slang reads no
liveness assertions, so the property is a `$live` cell written in RTLIL
(`live.il`) and linked in place of an empty module.

super_prove's counterexample is a lasso without a trace, so `starve_tb.v`
runs one in Icarus Verilog: every instruction a load, memories that answer
at once, one block per core. In 5,000 cycles cores 0 and 1 have 416 and
415 loads served and core 2 none: its lanes wait from the 18th cycle after
start to the end. With two cores, core 1's longest wait in the same run is
18 cycles. The contention bounds of the three-core chip were refuted at
every value tried (DH = 38, 42, 48 and 60).

## Vortex's dot product

[Vortex](https://github.com/vortexgpgpu/vortex) (Apache 2.0, commit
`4c548cf0`) has a tensor core whose basic operation is a fused dot product,
`d = c + a1 b1 + ... + am bm`. It is the operation a matmul is made of. The
unit (`VX_tcu_fedp_tfr`) takes two 32-bit words of factors at its default
size:

| Factors | Products at two words | c and d | Built by default |
| --- | --- | --- | --- |
| FP16, BF16 | 4 | f32 | yes |
| FP8 (E4M3), BF8 (E5M2) | 8 | f32 | no |
| INT8, UINT8 | 8 | 32-bit integer | no |

The default unit is about 19,000 gates and 450 register bits, and 40,000
gates with all six formats. It multiplies exactly, shifts every term to the
largest exponent, adds in carry-save form, and rounds once.

`tests/atp/rtl/vortex/contract.sv` writes down what it must return, from
sections 2.2 and 3.2 of Vortex's design document and not from the RTL,
with one exception below:

- **Integers**: the exact result modulo 2^32.
- **FP16 and BF16**: every term is cut 24 bits below the largest exponent,
  the cut terms are added exactly, and the sum is rounded once to the
  nearest f32, ties to even, with the NaN and infinity rules.
- **FP8 and BF8**: the same, except that a term is a pair of products,
  added first in 24 bits. The product with the smaller exponent is cut 22
  bits below the larger exponent and the sum loses its lowest bit, and
  neither loss counts when a tie is rounded. The lost lowest bit is the
  exception: the document only says that the sum is scaled by 1/2.

`prove.sh` proves:

| Statement | Outcome |
| --- | --- |
| value | the unit returns the contract's value for every input, all 2^160 of them at two words, whatever its registers held before and whatever enters after |
| timing | the output depends on the inputs LAT cycles earlier and on nothing else, in every format |

for these units:

| Unit | LAT | Formats |
| --- | --- | --- |
| default, two words | 4, 5 | FP16, BF16 |
| all six formats, two words | 4, 5 | all six |
| all six formats, four words (8 or 16 products) | 4 | all six |

LAT is 4 in Vortex's simulation build and 5 in its ASIC build. The timing
statement is exact: the same claim at LAT - 1 or LAT + 1 cycles is refuted.
The unit starts an operation every cycle, so this is also its throughput.
At two words and LAT = 4 both statements are proved with `LANE_MASK = 1`
too, where a lane left out for a zero factor keeps its registers: it adds
nothing, but still turns infinity times zero into NaN, as the document
says.

### How the proof is cut up

A solver of bits cannot match two different multipliers or adder trees, so
the value proof replaces three parts by plain arithmetic, and separate
lemmas prove the parts, at both sizes:

| Lemma | Statement | Proved by |
| --- | --- | --- |
| `mul` | the 11 x 11 and 4 x 4 bit Wallace multipliers are `*` | running all pairs, 2^22 and 2^8 |
| `csa42` | each column of a 4:2 compressor keeps the sum of its bits, so `a + b + c + d = sum + carry` modulo the accumulator's 2^30 (2^31 at four words) | ABC |
| `tree` | the tree feeds every operand to its compressors once | ABC, with each compressor replaced by a sum |
| `acc` | the final adders give the sign and magnitude of the sum of the tree's two outputs | ABC |
| `count` | the population count of the negated terms | ABC |
| `largest` | the comparison matrix marks the first of the largest exponents | ABC |
| `sum` | one more term keeps the contract's exact sum equal to the form a hardware adder uses, `-q = ~q + 1` with the ones added last | Bitwuzla, on words |
| value | the unit with these parts replaced equals the contract | ABC, at most 37 s per format at two words and 157 s at four |

Two steps are arguments in the comments and not checked by a machine: the
telescoping sum from the columns of `csa42` to the whole words, and the
induction over the terms for `sum`.

The contract is a program too, so `evaluate.py` guards against mistakes in
it. It computes the document's rules in exact fractions and compares them
with `contract.sv` and with the unit's netlist, multipliers and trees
included, on 40,000 inputs per format, for each of the three units at
LAT = 4: there is no difference.

Fourteen wrong versions are refuted, each with an input that tells them
apart:

| Wrong version | Refutes |
| --- | --- |
| the sticky bit also set by a shift that loses nothing | value |
| a tie always rounded up | value |
| subnormal results on a grid one place off | value |
| the ones of the negated terms left out | value |
| infinity times zero not a NaN | value |
| the contract with a window of 23 bits | value |
| FP8: two products of different exponents that cancel taken for no term | value |
| BF8: a pair's second product one place too high when the exponents differ by an odd number | value |
| FP8: a NaN for every nonzero mantissa at the largest exponent, as in IEEE formats | value |
| INT8: the high bits of c without the borrow of its low ones | value |
| the largest exponent read one register early | timing |
| a carry lost in the compressor | `csa42` |
| an operand counted twice in the tree | `tree` |
| an exponent marked that is larger than one before it, not than all | `largest` |

### The error

The integer formats have none. The float contracts are not correct
rounding: the cuts come before the sum.
[Fused dot products](rounding.md#fused-dot-products) proves how much that
costs, as a multiple of `2^-24 A` for the sum A of the magnitudes of the
products and c, when every factor is zero or a normal number and `d` is in
f32's normal range:

| Factors | Words | Proved bound | Reached by the netlist |
| --- | --- | --- | --- |
| FP16, BF16 | 2 | 5 | 4.9976 |
| FP16, BF16 | 4 | 9 | 8.9956 |
| FP8, BF8 | 2 | 17 | 15.41 |
| FP8, BF8 | 4 | 25 | 23.28 |

With subnormal factors the error can be far larger. The unit reads a term's
exponent from its fields, so a product of two subnormals takes a large
exponent and a small value, and the window cuts `c` too early. For
`a1 = b1 = 0x0001` in FP16 and `c = 0x257fffff`, both terms positive, the
netlist returns `0x27800000` where the rounded sum is `0x27880000`: 5.9%
off. Vortex's document describes the cut and warns of errors when the sum
cancels; here nothing cancels.

## What a failed proof looks like

Each period changed by one cycle, and the reset shortened by one, is
refuted with a counterexample trace:

| Mutant | Refuted at |
| --- | --- |
| non-memory period f + 9 | the period assertion, frame 11 |
| memory period f + d + 9 | the period assertion, frame 13 |
| RET's done at f + 6 | the done assertion, frame 9 |
| chip: one block's fetch wait F + 1 | the one-block fetch assertion, frame 15 |
| chip: lane rounds of D + 5 | the one-block load assertion, frame 27 |
| chip: reset held one cycle (`RC = 1`, `f2d3_bmc`) | the fetch lower bound, frame 13 |

`run.sh` runs these mutants after the proofs and fails if one survives.

## What is trusted

- **sv2v**, which converts tiny-gpu's SystemVerilog to the Verilog the
  tools read, and **yosys** and its **slang** frontend, which elaborate
  it.
  The proofs are about the converted text. tiny-gpu's own simulation tests
  run on the same conversion (its Makefile uses sv2v and Icarus).
- **The engines**: ABC's PDR for the core, rIC3 for the chip, super_prove
  for liveness, yices through yosys-smtbmc for covers, bounded checks and
  replaying counterexamples, and Icarus Verilog for the starvation run. No
  proof certificate is produced or checked; a refuted mutant is evidence that the assertions
  bite, not proof that the engine is sound.
- **For Vortex**: yosys and slang on the unmodified SystemVerilog (no
  sv2v), ABC's combinational equivalence checker, Bitwuzla for one lemma,
  `evaluate.py` for the multipliers, the two hand-written steps of `csa42`
  and `sum`, and `contract.sv`, three pages of SystemVerilog to read
  against the document.
- **The harness**: the monitors that count cycles and waits, and the
  assumptions: for the core, the thread count and block id fixed for the
  block and every memory request answered within W cycles; for the chip,
  the thread count written before start, start held, reset held two
  cycles, and memories that answer after F and D cycles. A wrong
  assumption makes the theorem about a different chip.

## Limits

- tiny-gpu is a teaching design. Its period of eight cycles for an ADD is
  set by the scheduler's states, not by any arithmetic pipeline.
- Of Vortex one unit is proved, at two and four 32-bit words and its
  default settings (`TCU_ROUND_MODE` nearest, 24 alignment bits), in six
  formats. The other formats (f32, 4-bit integers and floats, and the block
  scaled ones), larger sizes, the core that issues the operations and the
  memory system are not. A matmul's time on Vortex would need those.
- The parameters are fixed per task (T, W, K, C, F, D). The chip's bounds
  are proved for two cores in the configurations of the table: two threads
  per core take the model checker up to an hour, four threads on two
  channels three and a half, and a statement for all configurations needs
  a parameterized proof or induction on the design's structure.
  With three cores on one channel there is no bound (a core can starve);
  three cores on more channels were not tried.
- The core's liveness is stated as a bound (the next request within W + 8
  or 2W + 10 cycles) under bounded memory response, and the chip's as
  eventual service of the last core's lanes. tiny-gpu's own memory is
  outside the chip; its response time is an assumption.
- tiny-gpu's theorems are about timing only, not values. Branch
  divergence is unimplemented in tiny-gpu (all threads take the last
  thread's next PC), which the periods do not see.
- The H100, H200 and Apple GPUs that thvm targets have no public RTL, so
  their figures in `src/codegen/roofline.c` stay measured.

## Reproducing

With the OSS CAD Suite (yosys, sby, yices, ABC, rIC3, super_prove, Icarus
Verilog and the slang plugin) and sv2v on `PATH`:

```bash
tests/atp/rtl/run.sh
```

It prints each task's verdict, the starvation run and each mutant's
verdict, and exits 1 unless every
task ends as expected and every mutant is refuted. It takes about 20
minutes on a machine of 32 cores, which runs each file's tasks side by
side.

The Vortex proofs need only the OSS CAD Suite, whose yosys has slang built
in, and take about twenty minutes on one core with 8 GB of memory:

```bash
tests/atp/rtl/vortex/prove.sh
```

`prove.sh parts evaluate timing value lanes broken` checks the default unit
alone.
