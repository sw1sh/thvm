# RTL: instruction periods proved from tiny-gpu's Verilog

Stage 7 of [formal_kernels.md](formal_kernels.md). Stage 5
([roofline.md](roofline.md)) bounds a kernel's time from machine figures
that are measured or taken from vendors. For a GPU whose register-transfer
level (RTL) description is public, those figures can be theorems about the
hardware itself. This stage proves them for tiny-gpu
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
- **The harness**: the monitors that count cycles and waits, and the
  assumptions: for the core, the thread count and block id fixed for the
  block and every memory request answered within W cycles; for the chip,
  the thread count written before start, start held, reset held two
  cycles, and memories that answer after F and D cycles. A wrong
  assumption makes the theorem about a different chip.

## Limits

- tiny-gpu is a teaching design. Its period of eight cycles for an ADD is
  set by the scheduler's states, not by any arithmetic pipeline; the
  method carries over to a real core (Vortex is the next candidate), the
  numbers do not.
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
- Values are not proved: the theorems are about timing only. Branch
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
