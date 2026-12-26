# thvm docs

One self-contained page per piece. Pages link the source they describe, so the
prose and the implementation move together. The two tracks, the neural network
(NN) tensor compiler and the automated theorem proving (ATP) engine, share the
core Interaction Calculus (IC) runtime.

## core/: the interaction-calculus runtime

Read in this order if you are new:

1. [core/term.md](core/term.md): how a 64-bit `Term` is packed.
2. [core/heap.md](core/heap.md): the flat heap, the allocator, the garbage
   collector (GC) and the substitution model that makes interactions work.
3. [core/normal_form.md](core/normal_form.md): the reducers (`wnf`, `cnf`, the
   collapsers, the parallel `nf` pool) and tracing.
4. [interact/_.md](interact/_.md): the 31 active-pair rules (7 with dedicated
   pages under `interact/`, paired with `src/interact/<name>.c`).
5. [core/wl.md](core/wl.md): the Wolfram LibraryLink bridge (THVMLink) and the
   IC constructors on top of it.
6. [core/heap_graph.md](core/heap_graph.md) and
   [core/diagrams.md](core/diagrams.md): `THeapGraph` and `THeapDiagram`, the
   two heap visualizations.

Also: [core/glossary.md](core/glossary.md) (vocabulary of both tracks),
[core/aot.md](core/aot.md), [core/aot_metal.md](core/aot_metal.md) and
[core/aot_emitted_examples/README.md](core/aot_emitted_examples/README.md) (the
ahead-of-time compiler for `TDef` bodies, C and Metal targets, and emitted C
snapshots).

## NN/: tensors, compiler, backends

- [NN/lowering_passes.md](NN/lowering_passes.md): micro-op (UOp) directed
  acyclic graph (DAG) to dispatched kernel, pass by pass.
- [NN/cpu.md](NN/cpu.md), [NN/metal.md](NN/metal.md): the central processing
  unit (CPU) backend with the shared codegen layer, and the Metal backend.
- [NN/tinygrad_late_passes.md](NN/tinygrad_late_passes.md): how UPCAST and
  UNROLL reach rendered source, against tinygrad's expander and devectorizer.
- [NN/dtypes.md](NN/dtypes.md), [NN/symbolic_shapes.md](NN/symbolic_shapes.md),
  [NN/memory.md](NN/memory.md): dtypes, runtime-variable dimensions, buffer
  lifetime.
- [NN/grad.md](NN/grad.md), [NN/gather_scatter.md](NN/gather_scatter.md),
  [NN/nn.md](NN/nn.md): autograd as an interaction, the native indexed ops,
  and the C NN layer behind the Python and Wolfram front ends.
- [NN/inert_loop_nettrain.md](NN/inert_loop_nettrain.md): a whole `NetTrain`
  run as one inert term.
- [NN/flux_forward_spec.md](NN/flux_forward_spec.md): the FLUX.2-klein-4B
  forward-pass spec the port follows.
- [NN/export.md](NN/export.md): a net as one C function without state
  (`export_model`).
- [NN/saved_captures.md](NN/saved_captures.md): a captured function as a file
  that another process replays (`jit_save`, `TJitSave`).
- [NN/model_files.md](NN/model_files.md): where the example models' weights
  come from: pinned sources on HuggingFace, the fetch with progress and
  resume, and what unloading a model does.
- [NN/phonon.md](NN/phonon.md): the Phonon 31M text-to-speech port, its
  fixed-shape captured steps and how it is checked.
- [NN/whisper.md](NN/whisper.md): the Whisper speech-to-text port, its
  captured steps, the audio reading and how it is checked.
- [NN/speak_text.md](NN/speak_text.md): SpeakText, the read-along player:
  the speech by chunks, the word times from Whisper's alignment, and the
  player's state.
- [NN/thvm_vs_tinygrad.md](NN/thvm_vs_tinygrad.md): how the pipeline follows
  tinygrad's stage by stage, and where it differs.
- [NN/env_knobs.md](NN/env_knobs.md): every `THVM_*` environment variable.

## ATP/: the equational theorem prover

Start at [ATP/README.md](ATP/README.md): `bin/FindProof` (the CASC entry) and
`TFindProof` (the Wolfram surface), the algorithms and engineering pages, the
CASC strategy, the ENIGMA plan and the knob table
([ATP/env_knobs.md](ATP/env_knobs.md)). The `TFindProof`, TPTP import and SMT
tutorials are the paclet's pages under `wl/THVMLink/docs/Tutorials/`.

- [ATP/symbolic_tptp.md](ATP/symbolic_tptp.md) proposes public statement
  constructors and round-trip tests for Wolfram/Parser and THVMLink.
- [ATP/shortening.md](ATP/shortening.md) covers checked completion certificate
  shortening and equational ProofObjects in THVMLink.
- [ATP/avatar.md](ATP/avatar.md): AVATAR in the clausal engine, the guard
  theory in an incremental CDCL solver, and its proofs as CheckProof checks
  them.
- [ATP/detachment.md](ATP/detachment.md) covers conditional encodings
  of modus ponens, Horn clauses and proof-producing propositional tableaux.
- [ATP/fixed_point.md](ATP/fixed_point.md) derives fixed points from
  application laws and checks the resulting contradictions.
- [ATP/pc_stream_fof.md](ATP/pc_stream_fof.md) explains how strict replay
  checks citations and fresh names in large first-order axiom files and
  clausal originals.
- [ATP/isolated.md](ATP/isolated.md) shows how a disequality can eliminate
  a universally quantified equality from a disjunction.
- [ATP/ground_join.md](ATP/ground_join.md) explains how ground equation
  instances close repeated and nested differences in a disequality.
- [ATP/constructor_search.md](ATP/constructor_search.md) describes ground
  witnesses and replay of computations under recursive equations.
- [ATP/lattice_trace.md](ATP/lattice_trace.md) describes retaining only the
  order proof steps that contribute to a contradiction.
- [ATP/relation_order.md](ATP/relation_order.md) covers relation algebra
  and proof reconstruction from congruence closure.
- [ATP/lattice_order.md](ATP/lattice_order.md) covers ground order
  reasoning and the expansion of lattice comparisons to equality proofs.
- [ATP/finite_models.md](ATP/finite_models.md) covers the SAT-based model
  builder, finite lattice search and independent checks of exported tables.
- [ATP/epr.md](ATP/epr.md): effectively propositional problems decided by
  Inst-Gen and grounding to SAT, with core proofs and checked models.
- [ATP/clause_net.md](ATP/clause_net.md): a small neural net picks the next
  clause in one lane of the first-order portfolio.
- [ATP/higher_order_search.md](ATP/higher_order_search.md): the search on
  lambda terms, its lanes, its proofs and their checker.
- [ATP/higher_order.md](ATP/higher_order.md): how `bin/FindProof` reads
  higher-order TPTP (TH0) through an applicative first-order encoding, and
  why a proof of the encoding is a proof of the problem.
- [ATP/typed_first_order.md](ATP/typed_first_order.md) covers typed input,
  sort erasure, arithmetic, proof lifting and strict replay.
- [ATP/shared_terms.md](ATP/shared_terms.md) explains how matching and
  unification avoid repeated walks through shared subterms.
- [ATP/term_partial_order.md](ATP/term_partial_order.md) describes how
  ordering diagrams infer comparisons from earlier ones on a path.
- [ATP/vampire_trace.md](ATP/vampire_trace.md): aligning the clausal engine's
  given-clause stream with Vampire's, and the knobs that follow Vampire's
  passive container, function definition introduction, literal selection
  and AVATAR (its MiniSat and model
  minimizer in `src/vsat/`).
- [ATP/v2_find_equational_proof.md](ATP/v2_find_equational_proof.md): Wolfram
  15's `FindEquationalProof` and `ProofObject` as observed, THVMLink's proof
  check, and the spec v2 builds its `FindEquationalProof` on `TFindProof` from.

## research/: studies and post-mortems

- [research/formal_kernels.md](research/formal_kernels.md): what is known
  about proving tensor kernels correct and bounding their cost, and a plan
  to do it with the ATP, TypeTheory and the UOp IR.
- [research/verified_simplifier.md](research/verified_simplifier.md): the
  index-simplifier rules of tinygrad and thvm proved or refuted with the
  Wolfram Language, FindProof and Vampire, the thvm rules it fixed, and a
  termination certificate for most of each rule set.
- [research/certificate_replay.md](research/certificate_replay.md): the
  index simplifier's certificate of rewrite steps on real kernels, each
  step proved in TypeTheory against an exact semantics of index
  expressions.
- [research/kernel_value.md](research/kernel_value.md): tensor programs whose
  kernels (loads, sums, maxima, division, `exp2` as an unknown function,
  stores), run one after another, are proved in TypeTheory to leave the Wolfram
  Language's value of the program, at every output element; with symbolic axes,
  for every size at once. Softmax and an attention layer are among them.
- [research/rounding.md](research/rounding.md): BF16, FP16, FP8 and E2M1
  as TypeTheory theorems for every mantissa width (spacing, the standard
  model), and a sweep of every f32 input through thvm's conversions; the
  error of an f32 sum or dot product of any length and order, proved and
  checked against thvm's SUM and matmul kernels.
- [research/cost_semantics.md](research/cost_semantics.md): a cost writer
  beside the value of index expressions in TypeTheory, the cost of every
  index rule, locality as the base of compulsory traffic, and thvm's
  kernel estimate as a closed form checked against tinygrad's.
- [research/roofline.md](research/roofline.md): machine records for a CPU
  core and a CUDA device, each kernel's roofline floor from them, the
  theorems that make it a lower bound and BEAM pruning by it sound.
- [research/machine_code.md](research/machine_code.md): every address the
  C, CUDA and Metal renderers print, parsed back and checked against its
  UOp node and against C's integer rules, and the int32 overflow it found.
- [research/rtl.md](research/rtl.md): tiny-gpu's instruction periods
  proved from its Verilog by unbounded model checking, for every program
  and memory timing, on one core and on the two-core chip with the delays
  its memory controllers and contention add; and the value and latency of
  the dot product in Vortex's tensor core, in six formats.
- [research/typetheory/TensorKernels.md](research/typetheory/TensorKernels.md):
  a tutorial in the TypeTheory paclet's page format, proving an index rule,
  a certificate step, a cost bound, the roofline bound and BEAM pruning
  from scratch; its THVMLink counterpart is the paclet tutorial
  `FormalKernels`.
- [research/okc_postmortem.md](research/okc_postmortem.md): the Open Kernel
  Challenge on the H200: where our entry finished, what the winners did and
  what carries over to thvm.

## Side tracks

Research and essays outside the two tracks:

- [multicomputation/](multicomputation/multicomputation.md): the interaction
  calculus read as multicomputation
  ([multicomputation.md](multicomputation/multicomputation.md)), the trace that
  records it ([multicomputation_trace.md](multicomputation/multicomputation_trace.md))
  and worked essays on superposition and the trace, run cell by cell
  ([boolean_superposition.md](multicomputation/essays/boolean_superposition.md),
  [ic_to_multicomputation.md](multicomputation/essays/ic_to_multicomputation.md)).
- The primers on neuroscience for toy artificial intelligence (AI) and on
  symbolic and neuro-symbolic AI live with the Abstraction and Reasoning Corpus
  (ARC) work, in the brain-arc repo's `docs/neuroscience/` and `docs/symbolic/`
  (`external/brain/`).

## Elsewhere

- [../AGENTS.md](../AGENTS.md): conventions, build, code map.
- [../wl/GUIDE.md](../wl/GUIDE.md): Wolfram Language style rules.
- [../wl/THVMLink/docs/](../wl/THVMLink/docs/): the paclet's own documentation
  source (guides, tutorials, reference pages), with its rules in
  [DOC_GUIDE.md](../wl/THVMLink/docs/DOC_GUIDE.md).
