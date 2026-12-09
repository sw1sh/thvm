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

## What a failed proof looks like

Each period changed by one cycle is refuted with a counterexample trace:

| Mutant | Refuted at |
| --- | --- |
| non-memory period f + 9 | the period assertion, frame 11 |
| memory period f + d + 9 | the period assertion, frame 13 |
| RET's done at f + 6 | the done assertion, frame 9 |

`run.sh` runs these mutants after the proofs and fails if one survives.

## What is trusted

- **sv2v**, which converts tiny-gpu's SystemVerilog to the Verilog the
  tools read, and **yosys**, which elaborates it.
  The proofs are about the converted text. tiny-gpu's own simulation tests
  run on the same conversion (its Makefile uses sv2v and Icarus).
- **The engines**: ABC's PDR for the proofs, yices through yosys-smtbmc
  for covers and for replaying counterexamples. No proof certificate is
  produced or checked; a refuted mutant is evidence that the assertions
  bite, not proof that the engine is sound.
- **The harness**: the monitors that count cycles and waits, and the
  assumptions: the thread count and block id fixed for the block, every
  memory request answered within W cycles. A wrong assumption makes the
  theorem about a different chip.

## Limits

- tiny-gpu is a teaching design. Its period of eight cycles for an ADD is
  set by the scheduler's states, not by any arithmetic pipeline; the
  method carries over to a real core (Vortex is the next candidate), the
  numbers do not.
- One core. The whole chip adds the dispatcher and two memory controllers
  shared by the cores, whose arbitration lengthens f and d; bounding that
  is the next step.
- The parameters are fixed per task (T, W); a statement for all T needs a
  parameterized proof or induction on the design's structure.
- Liveness is stated as a bound (the next request within W + 8 or
  2W + 10 cycles) under bounded memory response. tiny-gpu's own memory is
  outside the chip; its response time is an assumption.
- Values are not proved: the theorems are about timing only. Branch
  divergence is unimplemented in tiny-gpu (all threads take the last
  thread's next PC), which the periods do not see.
- The H100, H200 and Apple GPUs that thvm targets have no public RTL, so
  their figures in `src/codegen/roofline.c` stay measured.

## Reproducing

With the OSS CAD Suite (yosys, sby, yices, ABC) and sv2v on `PATH`:

```bash
tests/atp/rtl/run.sh
```

It prints each task's verdict and each mutant's, and exits 1 unless every
proof passes and every mutant is refuted. It takes a few minutes on one
core per task.
