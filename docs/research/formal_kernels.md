# Formal kernels: correctness, cost and symbolic simplification

The question: can thvm's theorem prover and the TypeTheory proof engine prove
things about tensor kernels, not only that a kernel computes the right values
but how fast it can be, from stated hardware axioms (peak floating-point
operations per second, memory bandwidth, perhaps a chip's Verilog)? Which
intermediate representation (IR) should carry it, tinygrad's or another? And
would it let a compiler simplify kernels symbolically, without running them?

## Short answer

- Correctness proofs of GPU kernels became an active field in late 2025 and
  2026: several systems now prove a kernel equal to its PyTorch reference
  (in Lean, VerCors or a dedicated equivalence checker), and one formalizes
  NVIDIA's PTX virtual instruction set in Lean, including tensor cores and
  asynchronous copies. They prove values, mostly under exact arithmetic, not
  time.
- Nobody proves the running time of a kernel on real hardware. What exists
  are the pieces: cost semantics in dependent type theory (calf, decalf),
  input/output (I/O) lower bounds from pebbling games, roofline floors, and
  analytical models calibrated by profiling. A performance theorem is
  therefore always relative to a machine model: "if the machine satisfies
  these axioms, this kernel moves exactly B bytes and F operations, and no
  kernel for this function can move fewer than B*". The axioms themselves
  stay measured hypotheses.
- The cheapest route for us uses one IR for everything: tinygrad's UOp graph,
  which thvm already holds on its heap. tinygrad already computes symbolic
  cost (`Estimates`), renders x86 machine code from UOps, and compiles AMD's
  published instruction pseudocode into UOps for its emulator, so kernels and
  instruction semantics already live in one IR. The ATP proves the rewrite
  rules once (an equational theory, which is what Knuth-Bendix completion is
  for); TypeTheory states the theorems and checks per-kernel certificates.
- Yes, it would allow symbolic simplification without running: index
  arithmetic is decidable on bounded ranges, graph rewrites are provable under
  exact arithmetic or with error bounds, and proved cost lower bounds let a
  search such as BEAM discard candidates soundly. It cannot replace
  measurement for what the IR does not determine: register allocation and
  scheduling inside the vendor compiler, bank conflicts, cache and memory
  contention, occupancy cliffs.

## What people are doing

### Correctness of GPU kernels

| Work | What it proves | Method |
| --- | --- | --- |
| LARK (arXiv 2611.02028, 2026) | a kernel (PTX, CUDA or HIP) equal to its PyTorch reference in values and memory behavior, under exact arithmetic | language-model agents write the Lean model and the proof; people check only the operator-level Lean semantics, once |
| Formalizing PTX in Lean (arXiv 2611.04447, 2026) | simple WGMMA GEMM, FlashAttention and a three-kernel MoE pipeline correct | a Lean semantics of PTX with acquire-release, tensor cores, proxies, asynchronous operations and multi-kernel pipelines |
| Velvet and VerCors (arXiv 2610.24548, 2026) | generated CUDA equal to a high-level specification under explicit assumptions, and memory safe | Velvet, a verifier embedded in Lean, and VerCors; it finds kernels that pass tests and are wrong |
| Volta (arXiv 2511.12638, 2025) | two ML kernels equivalent; sound, and complete for a defined class | a dedicated equivalence checker, applied to hand, compiler and language-model kernels |
| ProofWright (arXiv 2511.12294, 2025) | memory and thread safety of most KernelBench level-1 kernels | language model plus VerCors |
| SentryWard (arXiv 2611.33817, 2026) | no races or premature buffer reuse in warp-specialized kernels | formal checking of asynchronous overlap |
| PTX memory model (Lustig, Sahasrabuddhe and Giroux, ASPLOS 2019) | the mapping of the scoped C++ model onto PTX is sound | Coq |
| CUDA au Coq (DATE 2019); ROCetta (Rochester) | operational semantics of PTX; PTX in SMT-LIB and part of SASS (Pascal) | Coq; an interpreter and SMT-LIB semantics |

The winners of the Open Kernel Challenge ([okc_postmortem.md](okc_postmortem.md))
found a race in their own weight ring with an oracle that forced bad
schedules; SentryWard-style checking targets exactly that class.

### Verified rewriting and compiler IRs

| Work | What it proves | Method |
| --- | --- | --- |
| Halide's simplifier (Newcomb et al., OOPSLA 2020) | soundness and termination of the term rewriting system; found 4 wrong rules and 8 that could loop, then synthesized better rules | SMT for soundness, Coq for termination by a reduction order |
| TensorRight (POPL 2025) | tensor graph rewrites for every rank and size; 115 of XLA's 175 algebraic simplifier rules | an "aggregated axis" construct, reduced to finitely many bounded SMT obligations |
| Lean-MLIR (ITP 2024) | SSA peephole rewrites, lifted soundly to whole programs | Lean 4; bitvector automation (`bv_decide`) |
| Mirage (OSDI 2025) | equivalence of tensor programs in a restricted "Lax" fragment, probabilistically | polynomial identity testing over finite fields, inside a superoptimizer (up to 3.3x faster than prior systems) |
| tinygrad | indices in bounds (`CHECK_OOB`), UOp well-formedness | z3 in `uop/validate.py`, pattern validators in `uop/spec.py`; the simplifier rules themselves (`uop/symbolic.py`, `uop/divandmod.py`, about 600 lines) are unverified |
| Layout algebras | Triton's linear layouts as matrices over the two-element field (arXiv 2505.23819, ASPLOS 2026); CuTe's layout algebra formalized (Shah; Cecka) and simplified (arXiv 2610.13679); both as integer set relations in ISL (arXiv 2511.10374) | linear algebra over F2; integer set relations |

### Cost and performance

| Work | What it gives | Limits |
| --- | --- | --- |
| calf (POPL 2022), decalf (POPL 2024) | cost as an effect in dependent type theory, with noninterference (a value cannot depend on its cost); sequential and parallel bounds; in decalf a cost bound is itself a program | functional programs and abstract cost models, not hardware |
| Red-blue pebbling (Hong and Kung, 1981); SOAP (arXiv 2105.07203) | precise I/O lower bounds for statically analyzable programs, including deep-learning operators | a two-level memory model |
| I/O complexity of attention (arXiv 2402.07443; backward pass 2410.09397) | FlashAttention's I/O is optimal for large caches; tight bounds across cache sizes | asymptotic, two-level |
| Partial computations (arXiv 2506.10854) | partial sums can lower the optimal I/O; the optimum is NP-hard to approximate | fully automatic optimal bounds are out of reach |
| Roofline floors | time >= max(bytes / bandwidth, operations / peak) | ignores latency, launches and contention |
| ForeSight (arXiv 2611.13762); SynPerf (arXiv 2601.14910) | analytical time prediction across GPU configurations from one profile; hybrid analytical and learned model, about 8.5% error | needs a profile or microbenchmarks; predictions, not proofs |
| tinygrad `Estimates` (`tinygrad/renderer/__init__.py:11`) | symbolic operations, bytes loaded and bytes touched per kernel, in the shape variables | counts, no time; BEAM still times every candidate |

The Open Kernel Challenge used a roofline floor: data moved at 4.8 TB/s or
math at 989 TFLOP/s on the H200, whichever is longer. On the BF16 projections
that floor allows 2.04x over SGLang; the winner reached 1.73x, 85% of it, and
lossless weight compression lowered the floor itself. A byte lower bound is
therefore a statement about a representation: fix the format and it is a
theorem; allow lossless re-encoding and the bound becomes the shortest code
in the allowed code family for the actual weights.

### Hardware models: instruction sets and RTL

| Source | What it is |
| --- | --- |
| AMD machine-readable ISA | XML specifications of RDNA 1 to 4 and CDNA 1 to 4 (encodings, operands), with a C++ decoder (`isa_spec_manager`) |
| tinygrad's AMD pseudocode | `tinygrad/renderer/amd/generate.py` extracts each instruction's pseudocode from AMD's manuals and XML into `tinygrad/runtime/autogen/amd/*/str_pcode.py` (about 180 KB for RDNA3); `test/mockgpu/amd/emu.py` compiles that pseudocode to UOps and runs it on tinygrad's CPU backend |
| tinygrad's machine-code path | `tinygrad/renderer/isa/x86.py` renders x86 machine code from UOps, with instruction selection and register allocation as UOp passes (`tinygrad/codegen/late/regalloc.py`; the tinygrad spec's InstructionSelection, Linearize and Register/Memory Plan stages); `tinygrad/renderer/amd/` encodes and decodes AMD instructions and writes their ELF files, and `renderer/amd/sqtt.py` decodes AMD's per-instruction timing traces |
| NVIDIA | no public SASS (machine instruction) semantics; PTX semantics in Lean, Coq and SMT-LIB as above |
| rtl2uspec (MICRO 2021) | synthesizes an axiomatic microarchitecture model from SystemVerilog and checks it with formal property verification; for memory ordering, not timing |
| Open GPU RTL | Vortex (a RISC-V GPGPU that runs OpenCL on FPGAs), tiny-gpu (11 instructions, for teaching), VeriGPU; simulation-based verification exists, formal proofs by others were not found |

Proving timing from Verilog is possible in principle for an open core: the
cycle count of an instruction sequence is a property of its state machines
and can be checked by bounded model checking. The RTL of the GPUs we use
(H100, H200, Apple's) is not available, so for them the axioms stay measured.

## What we already have

- **The ATP** (`docs/ATP/`): unfailing Knuth-Bendix completion faithful to
  Waldmeister, the KBO, LPO, RPO and WPO reduction orderings (`src/kbo/`,
  `src/lpo/`, `src/rpo/`, `src/wpo/`), superposition with AVATAR, congruence
  closure, typed first order with integer and rational arithmetic (TFA,
  [ATP/typed_first_order.md](../ATP/typed_first_order.md)), TSTP proof
  output and the CheckProof checker. Its roadmap
  ([ATP/roadmap.md](../ATP/roadmap.md)) already aims at being a hammer for
  TypeTheory, whose kernel replays the proofs.
- **TypeTheory** (the WolframInstitute/TypeTheory paclet, a checker for the
  Calculus of Inductive Constructions written in the Wolfram Language) already
  formalizes compiled code: `Library/Machine.wl` (64-bit integers, overflow as
  the compiler's leave to generic code), `Library/MachineReals.wl` (binary64 as
  the rationals it represents, each operation the rounding of the exact
  result, checked against compiled code on arm64 and x86-64) and
  `Library/MachineArrays.wl` (packed arrays of rank 1 and 2).
  `TypeTheoryFormalize[f, "Machine"]` states a compiled function as a
  theorem, and its Programs and Proofs tutorial proves a compiled recursion
  equal to Gauss's closed form for every input.
- **thvm's NN track** holds tinygrad's UOp IR on the interaction-calculus heap:
  the index simplifier (`src/uop/index_simplify.c`, about 1,300 lines),
  `src/uop/simplify_ranges.c`, the rewrite engine (`src/uop/graph_rewrite.c`)
  and tinygrad's cost counting (`src/codegen/profile.c`). It has no executable
  verifier like tinygrad's `uop/spec.py`.

## A design: one IR, three meanings

Give the UOp graph after rangeify (constants, ranges, index, load, store,
arithmetic, where, cast, reduce, defined variables) three meanings, all in
TypeTheory:

1. **Value**: what the kernel computes, exactly (integers and rationals) and
   rounded (machine formats).
2. **Cost**: operations by data type and unit, bytes by buffer and memory
   level (re-reads capped at the buffer's size, as `Estimates` does),
   launches and synchronizations, as closed forms in the shape variables.
3. **Machine**: the instructions the kernel renders to, through instruction
   semantics in the same IR.

The division of labor follows what each tool is good at. The ATP proves
equations once and for all: every simplifier rule, every fusion rule, every
lowering rule. A compiler run then emits a certificate, the list of rule
applications it made, and TypeTheory checks the certificate by replay, which
is cheap. Nothing has to be proved per kernel from scratch.

## Plan

Each stage stands on its own and is useful before the next starts. Two
tutorials walk through the results: the THVMLink paclet's `FormalKernels`
(`wl/THVMLink/docs/Tutorials/FormalKernels.md`) on a compiled transpose,
and [typetheory/TensorKernels.md](typetheory/TensorKernels.md), in the
TypeTheory paclet's page format, proving the theorems from scratch.

1. **A verified simplifier.** Translate thvm's index rules and tinygrad's
   `uop/symbolic.py` and `uop/divandmod.py` into TPTP's typed arithmetic
   (TFA has truncating, floor and Euclidean division: `$quotient_t`,
   `$quotient_f`, `$quotient_e`), with each rule's side conditions (value
   ranges, divisibility) as hypotheses. Prove each rule with `bin/FindProof`;
   cross-check with z3. Then find one reduction order that orients every
   rule (termination) and run completion over the set (confluence, with AC
   for addition and multiplication). Deliverables: per-rule status (proved,
   refuted with a counterexample, unknown), the termination certificate, and
   the critical pairs that do not join, which are simplifications neither
   tinygrad nor thvm performs. Halide's run of the same method found 4 wrong
   rules and 8 looping ones.
2. **UOp semantics in TypeTheory.** An inductive type for the post-rangeify
   fragment with its exact denotation, and an export from THVMLink (both
   sides are Wolfram Language expressions). Theorem shape: for every input,
   kernel K's output equals the tensor program's denotation. Proof: replay of
   the rule certificate from stage 1. The index part is done
   ([certificate_replay.md](certificate_replay.md)): the simplifier records
   its rewrites on real kernels and TypeTheory proves every step. Done for
   whole kernels at fixed shapes too ([kernel_value.md](kernel_value.md)):
   the lifted DAGs of a program's kernels become a TypeTheory statement with
   loads, reductions, stores and loops, and the memory it leaves is proved
   equal, at every output element, to the Wolfram Language's value of the
   program on symbolic arrays. Kernels with one or two symbolic sizes are proved
   for every size at once. The values are exact fractions, and exp2, log2 and
   square roots are functions the theorems hold for whatever they compute, so
   softmax and an attention layer are proved too, for any number of queries
   and keys. A causal mask brings in minus infinity, which is a value beside the
   numbers: causal self-attention is proved for every number of tokens.
3. **Rounding.** New libraries after the pattern of `MachineReals.wl` for the
   formats kernels use: BF16, FP16, FP8 (E4M3, E5M2) and NVFP4 (E2M1 values
   with E4M3 block scales). These formats are small (FP8 has 256 values, E2M1
   has 16), so many rounding lemmas can be proved by exhaustive evaluation.
   Theorems become "equal within a proved error bound", which is how the
   challenge's rules read ("accurate to BF16 precision"). A lossless weight
   codec (decode after encode is the identity) is a theorem of the same kind.
   Done for conversions ([rounding.md](rounding.md)): the standard model is
   proved once for every mantissa width, and thvm's conversions are swept on
   every f32 input. Done for accumulation too: a sum or dot product of n
   terms, computed in any order, is within gamma(n) A of the exact one, with
   gamma(n) = n u / (1 - n u) and A the sum of the terms' magnitudes, and
   thvm's CPU SUM and matmul kernels are checked against that bound; the
   other arithmetic of a kernel (exp, division) and the GPU reduction orders
   are next.
4. **Cost semantics.** Cost as a writer effect beside the value, calf style,
   with noninterference, defined by structural recursion on the same UOp
   term. Theorems: closed-form cost of a kernel in its shape variables; cost
   never increases under a rewrite; I/O lower bounds for a function
   (pebbling arguments for matmul and attention, entropy of a fixed encoding
   for weights). Check the closed forms against `Estimates` and
   `src/codegen/profile.c` numerically. Done for index expressions
   ([cost_semantics.md](cost_semantics.md)): the writer with
   noninterference, the cost of every index rule, locality (the
   compulsory-traffic floor), and thvm's estimate as a closed form in the
   loop extents, which the check against tinygrad corrected twice; whole
   kernels and fast-memory bounds are next.
5. **Machine axioms and time bounds.** A record of hypotheses per device:
   bandwidth per memory level, peak rate per data type and unit, number of
   streaming multiprocessors, registers and shared memory per multiprocessor,
   launch latency, with provenance (vendor figures, microbenchmarks). The
   roofline lower bound follows at once and is what the challenge called its
   floor. Upper bounds need a schedule model (work and span with per-level
   bandwidth, Brent-style), and prove the model's prediction, not the
   hardware's; calibrate the model against AMD's timing traces (`sqtt.py`)
   and Nsight. Use the lower bounds to prune BEAM soundly: a candidate whose
   proved lower bound exceeds the best measured time cannot win. Done for
   lower bounds ([roofline.md](roofline.md)): the roofline bound, the
   distinct elements of an affine index and the pruning rule are TypeTheory
   theorems; machine records for a CPU core and a CUDA device give every
   kernel a floor, which no kernel of the Python suite beats and which BEAM
   uses to skip candidates uncompiled; the CUDA record's check on a GPU,
   records per machine and upper bounds are next.
6. **Machine code.** On AMD, lift a kernel's compiled instructions to a UOp
   term through tinygrad's pseudocode-to-UOp semantics and prove it equal to
   the source kernel with stages 1 and 2. The pseudocode is text extracted
   from a manual and patched by hand in places (`_pcode_fixes` in `emu.py`),
   so it is an axiom set to test, not a ground truth; it covers one lane's
   effect, not timing or the memory model. On NVIDIA, validate thvm's rendered
   CUDA C against its UOp kernel; PTX semantics can come from the Lean work,
   and `ptxas` stays outside. On the CPU, TypeTheory's machine libraries
   already match compiled arm64 and x86-64 code. Done for addresses
   ([machine_code.md](machine_code.md)): every address of the probe's
   kernels, as the C, CUDA and Metal renderers print it, parses back to its
   node and evaluates exactly under C's integer rules at every point of the
   loop box; the check found int32 overflow past `2^31`, now computed in 64
   bits as tinygrad's `select_dtype` does, with index constants and view
   strides and offsets in 64 bits too. Values, loads and stores, and AMD's
   instructions are next.
7. **RTL (research).** For an open core (Vortex, tiny-gpu), prove instruction
   latencies and throughputs from the Verilog by bounded model checking and
   use them as stage 5's axioms, now theorems. This is the only route to
   "from the chip's Verilog" and works only where the Verilog is public.
   Done for tiny-gpu ([rtl.md](rtl.md)): every instruction's period, for
   every program and memory timing, is proved from the RTL by unbounded
   model checking (f + 8 cycles, f + d + 10 for loads and stores, f and d
   the memory waits), so a block's time is a count of instructions times
   proved unit costs. The whole chip, two cores sharing the memory
   controllers, is proved too, with two threads per core and with four on
   two data channels: the controllers add 2 cycles to a fetch and
   4 to a lane, and contention at most 4 and 12 more, bounds the model
   checker also reaches; with slower memories the bounds are 2F + 6 and
   4D + 22. Two facts about the design came out: its reset must be held
   two cycles, and with three cores on one data channel a core can wait
   forever (liveness refuted, and a simulated run shows it). For Vortex the
   tensor core's dot product is proved, with FP16, BF16, FP8, BF8, INT8 and
   UINT8 factors and at two sizes: its value for every input, its latency of
   4 or 5 cycles, and, in TypeTheory, its error, at most 5 units of 2^-24 of
   the terms' magnitudes for four half precision products and 17 for eight
   8-bit ones. Vortex's other formats and its issue logic, and proofs for all
   configurations, are next.

What to stop doing: building instruction-set formalizations from scratch
(PTX in Lean and AMD's pseudocode exist), and keeping separate IRs for the
compiler, the prover and the machine. The UOp graph is already shared by
tinygrad, thvm and, through tinygrad's emulator, AMD's instruction semantics.

## Can kernels be simplified symbolically, without running them?

Mostly yes, with a clear boundary:

- **Index and shape arithmetic: yes, decidably.** Indices built from ranges,
  constants, addition, multiplication by constants and division or remainder
  by constants are Presburger arithmetic on bounded domains, which is
  decidable. Completion turns the rule set into a convergent normalizer, so
  equality of two index expressions is decided by comparing normal forms.
  Symbolic shapes bring products of variables (nonlinear integer
  arithmetic, undecidable in general); bounded ranges keep most practical
  cases checkable.
- **Graph rewrites: yes, under exact arithmetic; with error bounds under
  rounding.** Fusion, splitting a reduction, reassociation and layout
  changes (bijections of index maps, decidable as linear algebra over F2 for
  Triton-style layouts) are equalities of the exact denotation. Bitwise
  equality survives only rewrites that keep the order of rounded operations;
  the others need a proved error bound.
- **Choosing among equal kernels: yes for what is counted.** Bytes,
  operations, launches and synchronizations are determined by the IR, and on
  bandwidth-bound decode they decide most of the time (the challenge's
  projection winner ran at 85% of the uncompressed floor). With proved costs,
  choosing a kernel is extraction from a set of equal terms, as in e-graphs.
- **No for the last stretch.** Register allocation and instruction
  scheduling inside the vendor compiler, bank conflicts, cache hit rates,
  memory contention and occupancy cliffs are not determined by the IR. The
  challenge showed how much lives there: one rewrite cost 4% because 174
  registers allowed two thread blocks per multiprocessor where 168 allowed
  three, and `ptxas` reordered loads against their uses. These need
  measurement or a far finer model.

## First experiment

Stage 1 on tinygrad's `uop/symbolic.py` and `uop/divandmod.py` and thvm's
`src/uop/index_simplify.c`: about 2,000 lines of rules, a small TPTP corpus,
and three measurable outputs (rules proved or refuted, a termination order,
missing rules from completion). It exercises exactly what the ATP does best
and needs no GPU. If it finds wrong or missing rules, it pays for itself in
the compiler before any performance theorem exists. The per-rule status and
a termination certificate for all but the value-dependent rules are done:
[verified_simplifier.md](verified_simplifier.md). Its rules then serve
stage 2's replay of the simplifier's certificate on real kernels:
[certificate_replay.md](certificate_replay.md).

## Sources

- LARK: https://arxiv.org/abs/2611.02028
- Formalizing PTX in Lean: https://arxiv.org/abs/2611.04447
- Velvet and VerCors for generated kernels: https://arxiv.org/abs/2610.24548
- Volta, equivalence checking of ML GPU kernels: https://arxiv.org/abs/2511.12638
- ProofWright: https://arxiv.org/abs/2511.12294
- SentryWard: https://arxiv.org/abs/2611.33817
- PTX memory model: https://research.nvidia.com/publication/2019-04_formal-analysis-nvidia-ptx-memory-consistency-model
- CUDA au Coq: https://past.date-conference.com/proceedings-archive/2019/html/0035.html
- ROCetta: https://www.cs.rochester.edu/u/sree/rocetta.html
- Halide's term rewriting system: https://2020.splashcon.org/details/splash-2020-oopsla/42/Verifying-and-Improving-Halide-s-Term-Rewriting-System-with-Program-Synthesis
- TensorRight: https://arxiv.org/abs/2511.17838
- Lean-MLIR: https://arxiv.org/abs/2407.03685
- Mirage: https://arxiv.org/abs/2405.05751
- Linear layouts: https://arxiv.org/abs/2505.23819
- A simplified layout algebra: https://arxiv.org/abs/2610.13679
- Layouts as integer set relations: https://arxiv.org/abs/2511.10374
- calf: https://arxiv.org/abs/2107.04663; decalf: https://arxiv.org/abs/2307.05938
- SOAP I/O lower bounds: https://arxiv.org/abs/2105.07203
- I/O complexity of attention: https://arxiv.org/abs/2402.07443; backward pass: https://arxiv.org/abs/2410.09397
- Partial computations in pebbling: https://arxiv.org/abs/2506.10854
- ForeSight: https://arxiv.org/abs/2611.13762; SynPerf: https://arxiv.org/abs/2601.14910
- AMD machine-readable ISA: https://gpuopen.com/machine-readable-isa/
- rtl2uspec: https://web.stanford.edu/~yaohsiao/uploads/papers/rtl2uspec-micro21.pdf
- Vortex: https://vortex.cc.gatech.edu
- tinygrad files cited are at commit 97da54b9d of `../tinygrad`.
