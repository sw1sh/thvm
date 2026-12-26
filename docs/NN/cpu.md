# CPU backend and the codegen pipeline

The directory layout hides a real boundary. `src/backend/cpu/` is one
layer (runtime dispatch + buffer lifecycle + UOp-DAG walker and JIT),
and `src/codegen/` is a second, backend-agnostic layer that turns a
lifted UOp DAG into either C or Metal source text. They meet inside
`cpu_dispatch_kernel`, which tries BLAS first, then the C JIT, then
the UOp walker.

## Runtime layer (`src/backend/cpu/`)

One file per piece of state or per logical operation. The dispatch
order lives in [src/backend/cpu/_.c](../../src/backend/cpu/_.c) (the
`Backend` vtable) and [src/backend/cpu/interpret.c](../../src/backend/cpu/interpret.c)
(the body of `cpu_dispatch_kernel`).

Vtable wiring + lifecycle:

- [src/backend/cpu/_.c](../../src/backend/cpu/_.c): assembles the
  `CPU_BACKEND` vtable. Every `cpu_*` function below is wired here.
- [src/backend/cpu/init.c](../../src/backend/cpu/init.c): `cpu_init` /
  `cpu_shutdown`. Walks live `CPU_BUFS[]` on shutdown to release
  owned + external storage.

Buffer lifecycle (one file per primitive, all reading/writing the
same `CPU_BUFS[]` table that `TenDesc.buf_id` indexes into):

- [buf_alloc.c](../../src/backend/cpu/buf_alloc.c): `cpu_buf_alloc`
  (calloc + freelist scan) and `cpu_buf_alloc_external` (zero-copy
  wrap of someone else's bytes, with an `on_release` callback).
- [buf_free.c](../../src/backend/cpu/buf_free.c): hard release of one
  slot. Honors `owns_data` vs external.
- [buf_incref.c](../../src/backend/cpu/buf_incref.c),
  [buf_decref.c](../../src/backend/cpu/buf_decref.c): refcount nudges;
  decref to zero pushes the slot onto the freelist (it does not
  `free`).
- [buf_read.c](../../src/backend/cpu/buf_read.c),
  [buf_write.c](../../src/backend/cpu/buf_write.c): host-pointer
  read/write of buffer bytes. The runtime uses these for WL
  bridge round-trips and for tests.
- [buf_pool.c](../../src/backend/cpu/buf_pool.c): high-water-mark
  scope for `TRealize` brackets. `pool_begin` / `pool_rollback`
  free everything allocated in between, modulo a per-buf
  `preserved` bit.
- [buf_freelist.c](../../src/backend/cpu/buf_freelist.c): per-size
  freelist of recyclable slots. Linear scan; fine at our scale.

Compute paths:

- [uop_walk.c](../../src/backend/cpu/uop_walk.c): UOp DAG walker.
  Reads the cached lift root (`ke->cached_lift.store_root`) and
  evaluates the DAG directly against the input/output buffers,
  mirroring the traversal pattern of `cg_render_uop_kernel_c_root`
  without going through clang. Runs every kernel the JIT declines
  or has not yet compiled. Each subterm has the C type the C
  emit gives it (`uwalk_term_dtype`, memoized per walk, since a
  term's type does not depend on loop state) and is evaluated in
  that type, as [dtypes.md](dtypes.md) describes: an f32 value is a
  float that every op rounds to f32, an int term (RANGE, IADD, ILT,
  ...) in a float context keeps its value, CMPLT/CMPEQ compare in their
  operands' type (both convert to the wider one when either is a
  float, so `IAND(ILT, CMPLT)` compares floats; a u64 unsigned), a
  select condition is true when nonzero in its own type, a CAST
  converts as C's `((T)x)` does (a CAST to bool is truthiness), a
  float operand of an index op converts through its float value, as
  the C emit's `(int)(x)` does, and an int or bool REDUCE accumulates
  exactly in its dtype. An op the walker has no rule for declines the
  kernel with a stderr line instead of reading 0.
- [interpret.c](../../src/backend/cpu/interpret.c): holds the
  `cpu_dispatch_kernel` entry point that pre-materializes
  non-contiguous + multi-view inputs into temp buffers before
  running the dispatch ladder. The legacy interpreters
  (`cpu_interpret`, `cpu_dispatch_scalar`, `cpu_dispatch_tile`) have
  all been deleted; the UOp DAG walker in `uop_walk.c` is the
  primary compute path.
- [blas.c](../../src/backend/cpu/blas.c): pattern matcher. Recognizes
  a matmul of two matrices in the lifted UOp DAG, with a symbolic length
  too, and routes it to `cblas_{s,d}gemm`; every other product of two
  loads goes to `blas_slices.c`. Returns `KDISPATCH_BLAS_GEMM` on a hit,
  0 on a miss; dot and matvec kernels run in the JIT.
- [blas_slices.c](../../src/backend/cpu/blas_slices.c): matmuls of more
  axes, one slice of the output at a time: a batch of them, one whose rows,
  columns or sum run over several axes, a convolution and its two gradients.
  All but the last are sums of products of two loads whose addresses are
  linear in the axes, whatever a convolution's padding, stride, dilation and
  groups (`blas_product_shape`); the quotient and the remainder that a
  reshape leaves in an address add up to an axis. An axis that only one operand
  reads is a row or a column of the matmul, one that both read is summed or
  else a slice. An operand that lies in its buffer as a matrix is read
  there. The windows of an image do not: they are copied to one, by a table
  of the runs they consist of, with zeros where the padding's condition
  fails. An axis becomes a slice, or a sum of matmuls, where that saves a
  copy, and the output is cut into slices until a copy has about a million
  elements: the windows of a whole batch can take 200 MB.
  A convolution's data gradient is a matmul inside another sum (`blas_nested_shape`).
  For one image, or one group of one, the inner sum over the output channels
  is an element of `A^T . B`. The route needs each address to stay in its
  column of the matrix. Interval bounds cannot show it for a window's
  quotients and remainders, so it computes the addresses at every value of
  their axes, a few thousand (`blas_slices_most`).
  Where a matmul is not the output itself (a relu follows, or the sum over
  the windows) `cblas_sgemm` writes a scratch array, and the rest of the
  kernel, which the JIT compiles for the first slice with the sum replaced
  by a load, reads it.
  An operand of fp16 or bf16 is decoded to floats, a slice at a time, and
  `cblas_sgemm` multiplies those; the rest of the kernel rounds the product
  it stores, as the REDUCE it replaces does.
- [jit.c](../../src/backend/cpu/jit.c): clang JIT. Renders C99 source by
  calling `cg_render_uop_kernel_c_root` against
  `ke->cached_lift.store_root`, hashes it, looks the hash up in the
  in-memory `CPU_JIT_CACHE`, and on a miss calls
  `cpu_jit_load_or_build`: it loads the `k` symbol from the dylib on
  disk, or first writes `/tmp/thvm_jit_<hash>.c` and compiles it (the C
  compiler spawned directly, no shell). The cold-start batch and
  injected kernels (custom.c) go through the same helper.

### Dispatch order

`cpu_dispatch_kernel` is the function the rest of the runtime calls
through `Backend.dispatch_kernel`. The body lives at the bottom of
[interpret.c](../../src/backend/cpu/interpret.c) and reads:

1. Recover `kid = ke - KERNELS` and snapshot `t0 = cg_now_us()`.
2. `cpu_blas_dispatch(ke, ...)` first. On a non-zero return, record
   the route via `cg_profile_record(kid, blas_kind, ...)` and stop.
3. `cpu_jit_dispatch(ke, ...)`. On a 1 return, record
   `KDISPATCH_JIT` and stop. It declines every kernel when
   `THVM_CPU_JIT_WARMUP` is set (any nonzero value; unset compiles on
   the first fire), and kernels it cannot render or compile.
4. `cpu_uop_walk(ke, ...)`. On success, record
   `KDISPATCH_INTERPRETER` and stop.
5. Otherwise record `KDISPATCH_NONE` and return -1:
   `cpu_dispatch_kernel` counts it (`cpu_dispatch_no_rung_count`)
   and prints one line naming the walker's decline reason.

Each path writes its elapsed wallclock through `cg_profile_record`
(see [src/codegen/profile.c](../../src/codegen/profile.c)) so per-kid
counters are aggregated regardless of which route fired.

## Codegen layer (`src/codegen/`)

Backend-agnostic. Produces source text plus optimization metadata.
The CPU JIT and the Metal backend both consume the same UOp DAG
renderer.

- [axis.c](../../src/codegen/axis.c): `axes_default_for(ke)`. Builds the
  default `KernelAxes` for a kernel: one `KAX_LOOP` axis per output
  dim, plus a trailing `KAX_REDUCE` axis sized at `src_numel /
  out_numel` if the program ends in `UOP_REDUCE`.
- [apply_opt.c](../../src/codegen/apply_opt.c): `axes_apply_opt(ax,
  opt)`. Mutates the axes to record one `KOpt`. Splits an axis (UPCAST
  / UNROLL / LOCAL / GROUP / GROUPTOP), marks a full LOOP axis as
  GLOBAL, or swaps two (SWAP); appends to `applied_opts[]` either way.
- [propose.c](../../src/codegen/propose.c): `kernel_opts_propose(ke, out,
  cap)`. Shape heuristics that nominate `KOpt` candidates: reduce-tail
  kernels get `UNROLL` candidates in `{2, 4, 8, 16}` where divisible;
  flat elementwise kernels get `UPCAST` candidates on the same factor
  set.
- [xexp2f.c](../../src/codegen/xexp2f.c), [ipow.c](../../src/codegen/ipow.c),
  [threefry.c](../../src/codegen/threefry.c): tinygrad's float32 exp2,
  integer power and threefry2x32 RNG decompositions as one C text each,
  compiled into the walker and written into the kernel prologues (exp2
  into each C kernel; the integer power and threefry into each C, Metal
  and CUDA kernel).
- [render_uop.c](../../src/codegen/render_uop.c): the UOp DAG renderer.
  Walks a lifted UOp DAG rooted at a `STORE` and emits either C99
  (via `cg_render_uop_kernel_c_root`, consumed by the CPU JIT) or
  Metal Shading Language (via `cg_render_uop_kernel_root`, consumed
  by the Metal tile JIT).
  In C the output loops nest by axis number, as tinygrad's do
  (codegen/late/linearizer.py:87-90), and the lanes of a store without a
  sum come last. The address of a convolution's bias or relu names the row
  first; nested in that order, the row ran outermost and every store
  jumped a whole image (1.0 ms for half a million elements, 0.04 with the
  row innermost).
  In C, a reduce of f32 exponentials read along its axis computes a run
  of 4 to 32 values into an array per output lane and folds the arrays in
  a second loop (`RmuHeld`): a product, or a sum of fewer than 16 (the
  softmax over ten classes), as a longer sum adds in 16 parts (below). The
  fold keeps the order of the elements, so clang does not vectorize it;
  apart from it, the exponentials vectorize, and the result keeps its bits.
  A sum of f32 products of padded loads (a condition on the indices
  guards the load) adds each one with a fused multiply-add where the
  CPU has it (`THVM_MAC`), and so does the walker. Such loads stay
  scalar, so an operation less counts: a padded 3x3 convolution of 16
  channels runs in 16 ms, 33 before. Any other product is multiplied
  and added: clang computes those products as vectors and waits on the
  additions, and a fused addition takes longer (a dot product 0.5 ms,
  1.0 fused). tinygrad's compiler fuses every product by default.
  thvm compiles with contraction off, so that a compiled kernel and
  the walker agree bit for bit.
  Short reduce loops unroll while the unrolls they nest multiply to at
  most 16 (`RMU_REDUCE_UNROLL_MAX`). Where a reduce with several
  accumulators passes it, one of the two loops unrolls: the inner one,
  or the outer one if the inner length is a multiple of 4, as clang
  vectorizes such a loop itself.
  Where an f32 sum or maximum reads consecutive elements along the
  output's contiguous axis, the kernel runs that axis, the row,
  innermost, over an array of accumulators (`rmu_emit_store_row`):
  clang vectorizes the row, as no addition waits on another, and each
  output still folds in the reduce's own order, so it keeps its bits.
  A padding condition on the row splits it: the elements between `_lo`
  and `_hi`, where every condition holds, load without one, and the few
  beside them test it. An innermost reduce axis of at most 8 (a
  convolution's kernel width) unrolls inside the row, and four steps at
  a time of a longer one that no condition reads. The mean over the
  rows of a 1024x1024 matrix takes 0.05 ms, 1.1 before, and a training
  step of padded 3x3 convolutions of 64 channels 308 ms, 511 before.
  tinygrad has no such form. A kernel in rows takes no hand-coded opts
  (`rmu_store_row` decides); rows under 8 or over 16384 elements, other
  dtypes and split axes keep the other forms.
  A float32 sum of 16 or more elements that lie side by side, and that no
  row kernel takes, is 16 partial sums (`rmu_sums_in_parts`). In one
  running sum every addition waits for the one before, and clang may not
  reorder them. Here element i along the innermost reduce axis goes to
  partial sum i % 16, whatever the outer reduce axes, and at the end the
  upper half is added to the lower, 8, 4, 2 and 1 at a time. The walker adds
  in the same order, so the two still agree bit for bit; the result differs
  from the running sum's in the last bits and has a smaller error bound
  ([rounding.md](../research/rounding.md)). Each output takes a loop of its
  own, marked `THVM_PARTS_LOOP`: one 16-wide vector pass, not unrolled.
  Without the mark clang -O3 copies the loop out 16 times and packs the
  copies badly (92 ms for a padded 3x3 weight gradient, 18 with it). Such a
  kernel takes one UPCAST, of an axis no condition reads, and no UNROLL.
  A training step of padded 3x3 convolutions of 64 channels takes 113 ms,
  314 before, and the sum of a million elements 0.03 ms, 0.47 before.
  tinygrad has no such form either. A maximum, another dtype, an element
  that is not next to the one before, a LOG2 or SIN call and a split
  reduce axis keep the running value.
  Steps of 2 stay out for speed: in parts, their shuffles make the weight
  gradient of a stride-2 convolution 2 to 4 times slower than the running
  sums of several outputs at once.
  A load under its padding's condition does not test it again: where the
  condition of a select holds, an index that is valid under the same one
  prints as its value (`rmu_is_given`), as tinygrad's `gated_given_valid`
  does (uop/symbolic.py:427-432).
  The gradient of a convolution with respect to its input is a sum of
  sums, over the window positions and over the output channels. Each
  gets an array, so both run along the row, from 32 channels on; for
  fewer the array costs more than it saves. The position that a window
  gives an element is a quotient and a remainder by the padded window
  length, and both step at most once in a row: the row falls into
  pieces (`rmu_row_split_quotient`), in each of which the quotient is
  fixed and the remainder counts up. Where a condition makes a SUM add
  0, the row skips those elements.
  With BLAS that gradient is a matmul for each image and a sum of its
  overlapping windows ([blas_slices.c](../../src/backend/cpu/blas_slices.c)),
  which reads the matmul's result a fixed distance apart. The sum runs in
  the same pieces: no element divides or tests its index. The loops that
  move the pieces' bounds unroll whole, up to 64 copies of the row, which
  makes the bounds constants. A training step of a small net around one
  padded 3x3 convolution of 64 channels, batch 32, takes 48 ms with the
  three kernels' products in BLAS, 122 with the data gradient's alone, and
  224 with loops for all.
  A select on data reads its loads first. For a ReLU's gradient,
  `0 < x ? g[i] : 0`, clang keeps the load of `g[i]` behind a jump, as
  it cannot know that the load may run when not taken, so each element
  cost a compare and a jump. Where the index stays inside the buffer
  (`rmu_load_in_range`) the kernel prints
  `({ __auto_type _ld0 = g[i]; 0 < x ? _ld0 : 0.0f; })`, which clang
  vectorizes. It also needs the constants as literals (`0.0f`, nine
  digits otherwise, which give back the bits), so only an infinity or a
  NaN prints as a `THVM_BITCAST` of its bits.
  A padded load prints the parts of its index as steps from the pointer,
  `(in0 + r * 32)[x - 2]`, not as one sum (`rmu_addr_steps`). From the
  sum clang 18 makes `r * 32 | (x - 2)`, which is right where the
  padding's condition holds, and its vectorizer then takes the address of
  eight elements from the first one, for which it may not hold: wrong
  values, without a warning (LLVM issue 81872, fixed in clang 19;
  clang 14 and gcc are right). No part is negative where the load runs,
  so each step stays inside the buffer.
- [render_metal.c](../../src/codegen/render_metal.c): `cg_emit_metal`
  and `cg_emit_tile_metal`. Lifts every accepted kernel shape
  (matmul, conv2d_flat, elementwise, reduce, movement-fused) to a
  UOp DAG and routes through `render_uop`. Multi-output kernels and
  a few legacy shapes fall through to the per-shape MSL emitters in
  this file.
- [profile.c](../../src/codegen/profile.c): per-kid counters
  (`cg_profile_record`, `cg_kernel_dispatch_count`,
  `cg_kernel_total_us`) and static FLOPS estimation
  (`cg_kernel_flops`).
- [autotune.c](../../src/codegen/autotune.c): `kernel_autotune(kid)`.
  Proposes against the bare kernel (`kautotune_propose` resets the
  hand-coded opts, calls `kernel_opts_propose`, and restores them),
  applies each candidate in isolation, benches `KAUTOTUNE_N_RUNS`
  fires per variant, picks the min, and leaves the kernel mutated to
  the winner. Winners are cached per
  program shape in memory via the `autotuned` flag on `KernelAxes`
  and on disk under `$XDG_CACHE_HOME/thvm/autotune` (or
  `$HOME/.cache/thvm/autotune`, or `AUTOTUNE_CACHE_DIR`).  Set
  `AUTOTUNE_CACHE=0` or `AUTOTUNE_DISABLE=1` to force
  fresh benchmarking.
- [hand_opts.c](../../src/codegen/hand_opts.c): handcrafted opt
  templates for recognized GEMM / conv shapes. Bypasses the propose
  + bench loop for shapes where a known opt sequence is already a
  good answer.
- [tile_anno.c](../../src/codegen/tile_anno.c): a façade over
  `applied_opts[]` plus per-axis `KAX_*` types. Single source of
  truth for the JIT hash and for the renderer's split-structure
  reads.

### `KernelAxes` and `TOpt`

`KernelAxes` is the shape-and-layout struct the renderer reads.
Two arrays of length `n_axes`: `axis_types[]` (one of `KAX_LOOP`,
`KAX_REDUCE`, `KAX_UPCAST`, `KAX_UNROLL`, `KAX_LOCAL`,
`KAX_GLOBAL`, `KAX_GROUP_REDUCE`) and `full_shape[]` (the per-axis
size after any splits). A separate `applied_opts[]` records every
`KOpt` that's been folded in, so the JIT cache key can distinguish
two kernels that share a `KProgOp[]` but were autotuned differently.

A `KOpt` (alias `TOpt` on the WL side) is a triple `{op, axis, arg}`.
`op` is one of `KOP_UPCAST`, `KOP_UNROLL`, `KOP_LOCAL`, `KOP_GROUP`,
`KOP_GROUPTOP`, `KOP_GLOBAL`, `KOP_SWAP`, `KOP_PADTO`,
`KOP_NOLOCALS`, `KOP_TC`. `apply_opt.c` translates each split-class
opt into "shrink axis `axis` by factor `arg`, insert a new sibling
axis of the matching `KAX_*` type with size `arg`". `KOP_GLOBAL`
marks an existing full LOOP axis as `KAX_GLOBAL`; this is how a
`LOCAL` split becomes a Metal-style `GLOBAL x LOCAL` plan. `KOP_TC`
is kernel-aware metadata for recognized f32 GEMM/MMA plans; its
`arg` selects the Metal GEMM tile size. `KOP_PADTO` and
`KOP_NOLOCALS` are rejected by `apply_opt.c` until a renderer reads
them, which keeps no-op opts out of `applied_opts[]` and out of JIT
cache keys.

The pipeline is `axes_default_for` -> `kernel_opts_propose` ->
(autotune loop: `axes_apply_opt` -> bench -> revert / keep) ->
`cg_render_uop_kernel_*_root` reads the final `applied_opts[]` and
bakes the surviving hints into the rendered source.

## Where the layers meet

CPU JIT path, end to end:

1. `cpu_dispatch_kernel` reaches `cpu_jit_dispatch(ke, in_buf_ids,
   out_buf_id)` after BLAS, the tile interpreter, and the UOp
   walker have all declined.
2. `cpu_jit_dispatch` early-returns 0 if `cg_supports(ke)` rejects
   the program (movement op, mid-program REDUCE, mixed dtype, ...)
   or if `ke->cached_lift.store_root == 0` (lifter declined at
   materialize time).
3. It renders the kernel's C source (`cpu_jit_render_canon`) and
   computes `key = cpu_src_hash(src)`, an FNV-1a hash of that source
   with the high bit forced on so `key == 0` means empty slot. This is
   the cache key: structurally identical kernels render byte-identical
   source and share it.
4. `cpu_jit_find_slot(key)` linear-probes `CPU_JIT_CACHE`. On hit, the
   cached `CpuJitFn` is reused.  The table is open-addressed and doubles
   before it passes half full (`cpu_jit_claim_slot`), so every kernel a
   process compiles keeps a slot; a fixed 256-slot table used to leave
   each kernel past its capacity on the UOp walker.
5. On miss, `cpu_jit_build` loads `k` from
   `/tmp/thvm_jit_<hash>_<opt>.dylib`.  When that file is missing or
   does not load, `cpu_jit_load_or_build` writes the source to
   `/tmp/thvm_jit_<hash>.c`, compiles it, and loads the new dylib. The
   slot is populated and returned. The batched precompile at realize
   (`cpu_jit_precompile_range`) builds nothing under
   `THVM_CPU_JIT_WARMUP`, so that knob keeps every kernel on the walker.
6. A view-contiguity check rejects strided inputs that the renderer
   doesn't have stride logic for; on rejection `cpu_jit_dispatch`
   returns 0 and the dispatcher falls through.
7. Otherwise pack input pointers + numels into local arrays and
   call `jfn(out, ins, numel, nums)`.
8. Back in `cpu_dispatch_kernel`, `cg_profile_record(kid,
   KDISPATCH_JIT, elapsed)` lands the route + wallclock in
   `K_PROFILE[kid]` for the `TKernelProfile` / `TKernelDispatchKind`
   surfaces to read.

The cache is keyed by rendered source, so two kernels with identical
bodies share one slot and one `.dylib`, and a kernel whose source
carries a different constant (a decode step's position, say) gets its
own.  A `/tmp/thvm_jit_<hash>_<opt>.dylib` on disk is reused by later
processes: its name carries the hash of its source, and nothing else about
it is checked.

Processes that start together build the same files under the same names.
Each source and each dylib is therefore written beside its path under a name
of its own and renamed into place (`cpu_jit_publish`), so a process finds no
file or a whole one, and two that both miss build the kernel twice and use
either result.  Injected kernels (custom.c) and the ahead-of-time modules
([src/aot/build.c](../../src/aot/build.c)) are published the same way.
`tests/test_cpu_jit_cache_race.c` starts eight processes on one new kernel.

## Comparison with Metal

The Metal backend at [src/backend/metal/_.m](../../src/backend/metal/_.m)
emits MSL through `cg_emit_tile_metal`, which renders the kernel's
UOp DAG through `cg_render_uop_kernel_root`. See `docs/NN/lowering_passes.md`
for the pipeline. Both backends share `render_uop.c`; the CPU side
just appends a clang invocation, while the Metal side hands MSL to
the Apple driver.

## Honored axis types and opt classes

Several axis types and opt classes are recorded in `KernelAxes`;
the renderer honors them as follows.

- The UOp DAG renderer in `render_uop.c` lowers tile plans with
  `LOOP`, `UPCAST`, `LOCAL`, `GLOBAL`, `REDUCE`, `UNROLL`, and
  `GROUP_REDUCE` axes. `UPCAST` and `UNROLL` become inline
  expansion / `#pragma clang loop unroll_count` on the CPU side and
  thread-vector / threadgroup splits on the Metal side.
- `KOP_TC`: accepted through the kernel-aware apply path for
  recognized f32 GEMM/MMA plans. It records a tile-size choice in
  `applied_opts[]`, so Metal `metal-gemm` can benchmark 8/16/32
  threadgroup tile variants.
- `KOP_PADTO`, `KOP_NOLOCALS`: reserved and rejected by
  [apply_opt.c](../../src/codegen/apply_opt.c) until a renderer reads
  them. This keeps no-op opts out of `applied_opts[]` and out of JIT
  cache keys.
