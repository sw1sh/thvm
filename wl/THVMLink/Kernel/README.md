# wl/THVMLink/Kernel: file map

Each `.wl` here is a sibling package: every file does
`BeginPackage["WolframInstitute`THVMLink`"]` + `Begin["`Private`"]` and is auto-loaded
by `THVMLink.wl`, which Get's every `.wl` under this directory (subdirectories included)
sorted by {path depth, lowercased path}, so parent-directory files load before
subdirectory files. Two things are skipped: `Diagram.wl`, read on `THeapDiagram`'s first
call since it loads the DiagrammaticComputation paclet, and anything under an `Examples/`
directory (`NN/Examples/`), which is opt-in via `Get["WolframInstitute`THVMLink`Examples`"]`.
They all share the `WolframInstitute`THVMLink`Private` context, so cross-file references
resolve via `SetDelayed` regardless of load order.

When adding a new symbol, **place its `::usage` and definition in
the file that owns its semantic concern**, not in `THVMLink.wl`. The
loader hub there is for LibraryFunctionLoad bindings only.

## Ownership matrix

| File                | What it owns                                                                                                                                    |
| ------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- |
| `THVMLink.wl`       | LibraryLink loaders (`load["thvm_wl_*"]`), tag/dtype/opcode constants, `ensureInit`, `TWnf`/`TNf`/`TStep`/`TItrs`/`TInteract`, `TTermExpr`/`TTermTree`, `TLam`/`TApp`/`TSup`/`TDup` constructors, `TFreshLabel`, low-level `TTerm` accessors. |
| `Tensor.wl`         | `TTensor`, `TTensorCreate`, `TTensorShape`, `TTensorData`, `TRealize`, `TMaterialize`, NumericArray bridges. Also owns the TenDesc side-table accessors `TTensTable`, `TTensCount`, `TTotalBufBytes`, and the `uopLeafTids` walk wrapper. |
| `Builtins.wl`       | The Wolfram Language's own functions on a tensor beyond the sums, products and reshapes of `Tensor.wl`, each a `tensorForm[f]` that one UpValue on `TTerm` applies: powers, elementwise functions, comparisons, statistics, `Part` / `Take` / `Drop`, list operations, padding, `Outer`. A list function without a tensor form is listed there too (`$firstArgument`, `$secondArgument`) and gives a Failure, since the built-in would act on the `TTerm`'s own three arguments. |
| `Uop.wl`            | UOp graph constructors (`TUOpAdd`, `TUOpMul`, `TUOpReshape`, ...) and `TUOpKind`/`TUOpSrcs` introspection.                                      |
| `Kernel.wl`         | `TKernel` typed wrapper + property surface (`Information[k]`, `k["Name"]`, `k[]`). Owns the kernel side-table accessors `TKernelTable`, `TKernelInputs`, plus the kid-keyed accessors: `TKernelCount`, `TKernelInfo`, `TKernelProgramCacheSize`, `TKernelProgramKey`, `TKernelSource[kid, backend]`, `TKernelFlops`, `TKernelDispatchKind`/`Count`/`TotalUs`, `TKernelJitDylibPath`, `TKernelProfile`, `TProfileAll`. Also `TOpt[op, axis, arg]` + `TKernelOpts[<\|...\|>]` (wrapped) + `TKernelApplyOpt[kid, opt]` + `TKernelProposed[kid]` + `TKernelAutotune[kid]` + `TKernelAutotuneUnique[]` + bounded `TKernelAutotuneTop[...]` - thin LibraryLink wrappers over the C-side `KernelAxes` struct, proposer (`src/codegen/propose.c`), and autotune loop (`src/codegen/autotune.c`); WL is the surface, C is the source of truth. |
| `MemoryPlan.wl`     | Per-backend buf-table accessors `TCpuBufTable`, `TMetalBufTable`. The `TMemoryPlan` snapshot + `TMemoryPlanReport`. Helpers (`linearScanPack`, `peakConcurrentLive`, `statusFill`/`Edge`, `formatBytes`, `backendsActive`) shared with the Gantt renderer. |
| `Heap.wl`           | `THeap`, heap walker, `THeapCells`, def-table accessors.                                                                                        |
| `Visualization.wl`  | `THeapGraph` (heap as IC string-diagram), `TScheduleGraph` (kernel DAG), and `TMemoryPlanGantt` (buffer-lifecycle Gantt over a `TMemoryPlan`).  |
| `Diagram.wl`        | `THeapDiagram` (DiagramNetwork rendering).                                                                                                      |
| `Format.wl`         | `MakeBoxes` summary boxes for every atomic THVMLink object: `THeap`, `TTerm` (+ TEN/UOP/NUM specializations), `TKernel`, `TMemoryPlan`, `TContext`, `TOpt`, `TKernelOpts`. |
| `Style.wl`          | Shared color/shape primitives: `$nodeStyle`, `nodeShapeFn`, `edgeStyleDirective`. Everything in `Visualization.wl`/`Diagram.wl`/`Kernel.wl`/`MemoryPlan.wl` paints through these so KERNEL/TEN/UOP look the same everywhere. |
| `Context.wl`        | `TContext` multi-heap handle.                                                                                                                   |
| `Switch.wl`         | `TSwitch` runtime branching primitive.                                                                                                          |
| `Pri.wl`            | `TPri` pinned-foreign-callback bridge (FFI/CompiledFunction slots).                                                                             |
| `Bench.wl`          | `TBench` micro-benchmark harness.                                                                                                               |
| `Optim.wl`          | `TOptim` optimizer wrappers (SGD, Adam, ...).                                                                                                   |
| `NN/`               | Neural-net layers and the `TFromNet` lift: `Activations.wl`, `Attention.wl`, `Conv.wl`, `Embedding.wl`, `Init.wl`, `Linear.wl`, `Loss.wl`, `Net.wl`, `Norm.wl`. `NN/Examples/` holds the opt-in example models (FLUX, Krea, Whisper, Phonon, DeepSeekV2, SpeakText). |
| `ATP/`              | Automated theorem proving surface (`TFindProof`, `TProofObject`, proof checking and graphs, Knuth-Bendix completion, Waldmeister/E/Vampire/Twee/SMT front ends); one file per concern. |
| `ATP/ShortenProof.wl` | `TShortenProof` for equational ProofObjects, TPTP problems and completion derivations. |
| `Profile.wl`        | `TProfile` aggregate (TItrs, kernel counts, heap pressure) - distinct from `TKernelProfile` which is per-kernel.  Also `THotCounters[]` / `THotCountersReset[]` / `THotCountersDelta[label, body]` / `THotCountersReport[ds]` for the per-context HotCounters block (heap_replace cascade calls/cells, is_redex, redex_enumerate, wnf, realize, materialize, kernel/grad fires) - the WL-side debugging surface for the substitution-cascade and chain-rule perf hot paths.  Add a counter: append a field to `HotCounters` in `src/thvm.h`, bump `HOT_COUNTER_COUNT`, extend `hot_counters_snapshot/reset` in `src/instrument/hot_counters.c`, and append the same name to `$THotCounterNames` here.  Order must match. |
| `Ref.wl`            | `TRef` mutable-cell primitive.                                                                                                                  |
| `Shape.wl`          | `TTermShape` shape inference + scalar-text utilities.                                                                                           |
| `AOT.wl`            | `TAOTEmit`, `TAOTCompile`, `TAOTRun`, `TAOTPath`: ahead-of-time C emitter for a `TDef`'d body plus the AOT-backed solver entry points (see `docs/core/aot.md`). |
| `Beam.wl`           | `TBeamPick` and friends: BEAM-style kernel-variant search that times candidates under `TJit` and replays the winner. |
| `Einx.wl`           | `TEin*` einx-style index-pattern verbs (`TEinRearrange`, `TEinSum`, `TEinSoftmax`, ...) lowered to the UOp graph. |
| `Expr.wl`           | `ToTTerm` / `FromTTerm`: WL expression <-> `TTerm` coercion. |
| `Jit.wl`            | `TJit` capture/replay of a kernel-dispatch sequence, plus the `TJitCapture*` inspectors and `TJitDrop`; `TJitSave` and `TJitLoad`, a recording as a file (`src/jit/save.c`). |
| `Lazy.wl`           | `TLazy*` streams (`TLazyRange`, `TLazyMap`, `TLazyTake`, ...) whose laziness comes from the IC reducer. |
| `Multicomputation.wl` | `TMultiTrace`, `TMultiSteps`, `TMultiwayGraph`: WL surface for the MultiEvent reduction trace. |
| `Pattern.wl`        | `TPatternMatch` and the `TMatch*` Match-object algebra over `TTerm` values. |
| `Pool.wl`           | `TThreads`, `TPoolStats`, `TNfProfiled`: the parallel WNF/NF worker-pool harness. |
| `Rewrite.wl`        | `TUOpDagApplyKOpt`: KOpt rewrite rules over the `TTermExpr` UOp form. |
| `SafeTensors.wl`    | `TSafeTensorLoad`/`TSafeTensorSave` and the mmap-backed disk tensor (`TTensorMMap`, `TDisk*`). |
| `Train.wl`          | `TNetTrain` / `TNetPredict`: train a `NetChain` as an inert interaction-net term. |

## Inter-file conventions

- Every `Begin["`Private`"]` block lives in the same `WolframInstitute`THVMLink`Private`
  namespace. Helper symbols are visible across files; just call them.
  No `WolframInstitute`THVMLink`Private`$xxxFn` qualification needed (and adding one
  is a sign the symbol is being misused).
- LibraryLink loaders (`$kernelTableFn`, `$kernelInfoFn`, ...) live in
  `THVMLink.wl` only. Other files reference them by name; the
  `SetDelayed` resolution happens at call time, after every sibling
  has been Get'd.
- Public `::usage` strings always sit beside their definition. If a
  function is defined in `Kernel.wl`, its `::usage` is in `Kernel.wl`.
  `THVMLink.wl` is no longer a usage hub.
- Visual primitives go through `Style.wl`. Don't write
  `RGBColor[...]` or `LightDarkSwitched[Lighter[...], Darker[...]]`
  in a renderer file; add a category to `$nodeStyle` and route through
  `nodeShapeFn`/`drawNode`. (See `wl/GUIDE.md` for the dark-mode rules.)
- Summary boxes go through `Format.wl`, not next to the constructor.
  The constructor file owns `tFooQ` predicates and the actual
  `TFoo[<|...|>]` shape; `Format.wl` owns the rendering.

## When adding a new TKernel property

1. Add its `::usage` line in `Kernel.wl` next to the rest.
2. Append the property name to `$tKernelProperties` (the public
   contract for `Information[k, "Properties"]`).
3. Add a `tKernelProp[k:TKernel[a_Association], "NewProp"] := ...`
   clause inside `Begin["`Private`"]`.
4. If you want a top-level kid-keyed convenience accessor, add
   `TKernelNewProp[kid_Integer] := TKernel[kid]["NewProp"]` so the
   property surface stays the single source of truth.
