# thvm against tinygrad

tinygrad is the specification of the NN track: at commit `3f62a5df` for the
tensor operations, layers and values, which the importers and parity tests run
against, and at `365f87a8a` for the scheduler and code generator, since upstream
has rewritten its scheduler after that commit and thvm has not. This page
maps its compiler onto thvm's, stage by stage, and lists where the two differ:
by design, or because a piece is not ported. thvm paths are relative to this
repo, tinygrad paths to its `tinygrad/` package.

## The pipeline, side by side

| tinygrad | thvm | Difference |
|---|---|---|
| UOp graph (`uop/ops.py`) | `src/uop/`: hash-consed heap terms (`TAG_UOP`) whose constructors fold constants and identities | none in kind |
| tensor-level rewrites (`earliest_rewrites`, `schedule/prepare.py:199`) | `materialize_early_rewrites`, `src/schedule/fuse_reduceop.c`, `src/schedule/split_reduceop.c`, `src/schedule/lower_packed.c` ([dtypes.md](dtypes.md)) | the packed 4-bit dtypes are thvm's own |
| `pm_generate_realize_map` (`schedule/indexing.py:45-56`) | `src/schedule/bufferize_classify.c` | thvm seeds more, see [Realize seeds](#realize-seeds) |
| `run_rangeify` (`schedule/indexing.py:189-325`) | `ru_walk` in `src/schedule/rangeify_unified.c` | same walk, one root at a time |
| `remove_bufferize` (`schedule/rangeify.py:46-102`) | `ru_keeps_buffer`, `ru_read_node` | thvm keeps more buffers, see [Kept buffers](#kept-buffers) |
| `split_store` and kernel creation | `src/schedule/materialize.c`: one `KernelEntry` per boundary, whose inputs are the tensors its STORE root reads | none in kind |
| `hand_coded_optimizations` (`codegen/opt/heuristic.py`) | `src/codegen/hand_opts.c` | see [Kernel optimizations](#kernel-optimizations) |
| `beam_search` (`codegen/opt/search.py`) | `src/codegen/autotune.c`, `src/codegen/propose.c` | fewer actions |
| expander, devectorizer, linearizer (`codegen/__init__.py`) | none: `src/codegen/render_uop.c` applies UPCAST and UNROLL while it emits source | [tinygrad_late_passes.md](tinygrad_late_passes.md) |
| renderers | C, Metal and CUDA from one walk (`render_uop.c`, `render_metal.c`, `src/backend/cuda/`) | tinygrad also has LLVM, PTX, NIR, WGSL, OpenCL and AMD ones |
| `TinyJit`, graph runners | `src/jit/capture.c`: record, replay, pinned buffers; an indirect command buffer on Metal, a CUDA graph on CUDA | replays record kernels, not a rewritten schedule |
| memory planner (`schedule/memory.py`) | whole buffers reused on Metal, an arena on the CPU and CUDA ([memory.md](memory.md)) | a JIT-captured step has an arena on the CPU only |
| `compute_gradient` (`mixin/gradient.py`) | `src/interact/uop_grad.c`, an interaction rule ([grad.md](grad.md)) | see [Gradients](#gradients) |

## Scheduling

### Realize seeds

Both compilers mark some values as buffers before the range walk, and the walk
adds the values whose ranges end or whose readers diverge. tinygrad marks only
STOREs, the sources of multi-device ops and those of custom kernels. thvm marks
the root of a realize and, on top of that:

- **the contraction of a matmul or a convolution**
  (`bufferize_reduce_for_gemm`): BLAS and the GPU tile kernels run it several
  times faster than a loop fused with its bias. A convolution's data gradient
  fuses into its overlap-add, as in tinygrad: alone it would store every
  window's gradient. On the CPU, BLAS computes the products of a convolution and
  of both its gradients ([cpu.md](cpu.md)).
- **the operands a GATHER or SCATTER indexes, and a SCATTER itself**: both ops
  read storage ([gather_scatter.md](gather_scatter.md)).
- **the bf16 decode of an fp8 weight** that a matmul reads: fused, every output
  row would decode it again.

`py/tests/test_schedule_parity.py` compares the kernel counts, the bytes moved and
the values of 34 graphs with tinygrad's. The kernel counts are equal except for the
five graphs in its `KNOWN` table, each with the stored value that makes the
difference.

### Kept buffers

A walked value loses its buffer again when recomputing it is cheap: tinygrad
keeps one that reads more than 3 buffers or holds a reduction of a buffer. thvm
applies the same two gates and also keeps a seed, a source `ru_limit_bufs`
split off, and a computed operand of a matmul or a convolution
(`rb_feeds_contraction`), which the BLAS and tile kernels read from memory.
These operands and the contraction seed above cost kernels and save time: the
loss and gradients of a transformer block (batch 8, length 128, width 256, 4
heads; Linux CPU, BLAS on one thread) take 51 kernels and 30 ms, without the two
rules 41 kernels and 528 ms, and in tinygrad 40 kernels and 1.1 s.
Where a buffer goes, each reader computes the value at its own indices
(`ru_read_node`, tinygrad's `substitute`), and a kernel that would read a range
none of its loops runs is a fatal error (`ru_check_store_ranges`).

### Movement ops

tinygrad's movement ops rewrite ranges and force nothing into a buffer; thvm's
do the same (`ru_apply_movement`), including the union of the readers' validity
masks (`ru_shared_rng`). Two differences:

- tinygrad has no EXPAND here: its readers index the source at 0 along a
  broadcast axis. In thvm an EXPAND whose readers diverge stays a view with
  fresh ranges, and its source gets a buffer if one of its own axes diverges
  (`ru_expand_diverge`).
- A leaf tensor may carry a chain of views, composed one step at a time
  (`ru_compose_view_chain`).

## Kernel optimizations

`hand_opts.c` follows `heuristic.py` section by section and cites its lines.

| Section | thvm |
|---|---|
| Tensor cores (27-44) | Metal's 8x8 simdgroup matrices (f32 or bf16 operands, or an int8 or fp8 second one) and CUDA's WMMA (16-bit operands, sides that 16 divides); one reduce axis only, as tinygrad's default `TC_OPT=0`. No padding, no choice between several core sizes. |
| Image upcast (49-59) | none: thvm has no image dtype |
| Matvec (61-79) | ported, same `MV_*` defaults; not on the CPU |
| Grouping (81-90) | groups the largest reduce axis that 16 divides, where tinygrad takes the first of three; not on the CPU |
| Masked-axis upcast (93-110) | CPU only until a GPU run checks it |
| Upcasts (112-138) | ported; a reduce-heavy GPU kernel stops upcasting before its grid falls under an occupancy floor, which tinygrad does not have |
| Unroll (140-154) | ported; not on CUDA, where it makes the compiler spill. A CPU reduction of values held in arrays unrolls past one vector ([cpu.md](cpu.md)). |
| Last upcast (156-159) | ported |
| Locals (163-191) | ported; not on the CPU |

`uop_dag_apply_kopt` refuses the splits tinygrad's `Scheduler.apply_opt`
refuses: a source axis of the wrong type, an UNROLL or a group of an axis no
reduction reduces, and a group whose reduction sits inside another. It does not
have the caps on the amount or the bound on shared memory
(`postrange.py:121-127`).

The search (`BEAM`, `JITBEAM`) tries fewer actions than `search.py:15-26`: no
tensor cores, SWAP, PADTO or the largest LOCAL splits, and none on a matmul,
which the tensor-core rule owns. It joins at most four actions into a sequence.

On the CPU a matmul or a convolution goes to BLAS where tinygrad vectorizes a
loop, and the C renderer orders and splits loops for clang's vectorizer; those
choices, all in the renderer, are described in [cpu.md](cpu.md).

## Tensors and gradients

### Gradients

`uop_grad.c` has a rule for every differentiable op, and a gradient is a graph
like any other, so `TGrad` composes to any order ([grad.md](grad.md)). What
differs:

- **Gather and scatter are native ops**, linear in the index, where tinygrad
  sums over a one-hot mask. The kernels run on the CPU only; elsewhere the
  Python package builds tinygrad's one-hot form.
  [gather_scatter.md](gather_scatter.md) lists the deviations.
- `maximum` is a select, whose ties average the two sides so that each gets half
  the gradient, as tinygrad's MAX rule gives.
- **No custom gradient functions** (`grad_fxn`, `function.py`).

### Tensor ops

- **`cat` and `stack` pad and add.** tinygrad stacks equal pieces with
  `Ops.STACK`, pure data movement (`mixin/op.py:731-746`). The values and the
  gradients are the same, except that -0.0 comes out as +0.0.
- **A read of a buffer state that its own realize overwrites is computed.**
  tinygrad raises "cycle detected in assign graph"
  (`test/runtime/test_assign.py:183-197, 820-843`, marked TODO there with the
  value intended). thvm copies the state into a new buffer first
  (`src/schedule/realize_waves.c`) and gives that value, so the tests that
  expect the error fail.
- **`AFTER` takes one dependency** at tensor level, where tinygrad's takes any
  number.
- **A position in an index view is a constant of the kernel**, so each decode
  position compiles its own unless the shape is symbolic
  ([symbolic_shapes.md](symbolic_shapes.md)).
- **One device per graph**: no sharding, `MSELECT`, `MSTACK` or collective ops.

## Switches

[env_knobs.md](env_knobs.md) lists every variable thvm reads. These have
tinygrad's name and meaning: `DEV`, `JIT`, `BEAM`, `JITBEAM`,
`BEAM_TIMEOUT_SEC`, `NOOPT`, `NOLOCALS`, `SPLIT_REDUCEOP`, `MV` and its three
parameters. `THVM_MAX_KERNEL_BUFFERS` is tinygrad's `MAX_KERNEL_BUFFERS`, and
`THVM_NO_FAST_IDIV` its `DISABLE_FAST_IDIV`, with the opposite default.
