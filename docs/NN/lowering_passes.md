# Lowering Passes

How a high-level UOp DAG gets compiled into GPU/CPU dispatches.

## At a glance

```
   user / WL
      |
      v
   UOp DAG (TAG_UOP heap cells)                  <- src/uop/*.c
      |   pure-functional, hash-consed.  Tile-level concepts
      |   (BUFFER scope, STORE addr/value, AFTER ordering, OPT
      |   annotations) live here as opcodes.
      |
      |  pass 1: simplify                        <- src/uop/rewrite.c
      |     algebraic folds; movement-as-INDEX        src/schedule/indexing.c
      |     (PERMUTE/RESHAPE/EXPAND/PAD/SHRINK/        src/uop/index_simplify.c
      |     FLIP rewrite to symbolic INDEX trees);
      |     range-bound-aware simplifier folds.
      |
      |  pass 2: schedule                        <- src/schedule/bufferize_classify.c
      |     walk DAG, seed the root and a few         src/schedule/rangeify_unified.c
      |     values that need a buffer; the
      |     range walk finds the rest and gives
      |     each boundary a UOP_BUFFERIZE.
      v
   for each boundary in topo order:               <- src/schedule/materialize.c
      |
      |  pass 3: bind the kernel's inputs         <- src/schedule/materialize.c
      |     the boundary's UOP_STORE root, each
      |     read of a tensor or of another
      |     boundary made a read of an input
      |     slot, numbered at its first read.
      v
   pass 4: render                                <- src/codegen/render_uop.c
      |   cg_render_uop_kernel_root walks UOp DAG
      |   rooted at UOP_STORE / UOP_AFTER and
      |   emits MSL.  Pattern-matches:
      |     OPT(REDUCE(MUL(LOAD,LOAD), SUM, k), TC, _)
      |       -> 8x8 simdgroup_matrix template
      |     generic shapes
      |       -> for-loop nest with hoisted
      |          accumulator for nested REDUCE.
      v
   one Metal dispatch path                       <- src/backend/metal/_.m
                                                    one MTLComputePipelineState
                                                    per kernel; ICB replay
                                                    amortises encoder cost.
```

## Pass 1: UOp graph simplify

- Constructor rewrites: [src/uop/rewrite.c](../../src/uop/rewrite.c)
- Movement: [src/schedule/indexing.c](../../src/schedule/indexing.c)
- Index simplifier: [src/uop/index_simplify.c](../../src/uop/index_simplify.c)

The UOp constructors simplify as they build: `uop_binary` and
`uop_unary` call `uop_rewrite_*` (constant folding and identities
such as `x + 0 = x`) before the hash-cons lookup, so simplified
forms dedup too and no separate pass walks the DAG.

Movement ops (`UOP_PERMUTE` / `UOP_RESHAPE` / `UOP_EXPAND` /
`UOP_PAD` / `UOP_SHRINK` / `UOP_FLIP`) rewrite to symbolic INDEX
expressions over `UOP_RANGE` leaves - a direct port of tinygrad's
`apply_movement_op`.  This lets the consumer's address arithmetic
absorb the movement, eliminating intermediate buffers.

The index simplifier folds the resulting trees: range-bound-aware
`r % N -> r` when `r ∈ [0, N)`, divandmod recombination, gcd-aware
IDIV, affine normalisation, IWHERE-of-IWHERE collapse, etc.  Without
these folds the addresses in the rendered MSL are giant ASTs the
shader compiler can't reduce.

`materialize_early_rewrites`
([src/schedule/materialize.c](../../src/schedule/materialize.c)) then rewrites
the graph of a realize in place, once:

- a marker (`UOP_DETACH`, `UOP_CONTIGUOUS_BACKWARD`, `UOP_LOAD`) becomes its
  source;
- the sources of an elementwise node get the node's shape. The shapes may
  differ: they align at the last axis, and an axis of extent 1, or a missing
  one, repeats. An explicit `UOP_RESHAPE` and `UOP_EXPAND` says so to every
  later pass. Extents that are neither equal nor 1 stop the realize.

## Pass 2: Schedule (bufferize)

- Files: [src/schedule/bufferize_classify.c](../../src/schedule/bufferize_classify.c),
  [src/schedule/rangeify_unified.c](../../src/schedule/rangeify_unified.c)

The bufferize pass walks the simplified DAG and decides which UOp
nodes get a backing buffer (kernel boundaries).  ROOT (the value the
user asked to realize) is a seed, and so are a few values that need a
buffer whatever reads them: the contraction of a matmul or a convolution
(BLAS and the GPU tile kernels run it), the first half of a split reduce,
and the operands an indexed op reads as storage.  No other reduce is one,
as in tinygrad.  Nor is a convolution's data gradient: its contraction
fuses into the sum that scatters it, where alone it would store every
window's gradient.

Before the walk, a sum of a sum becomes one sum, and likewise for the other
reductions, if nothing else reads the inner one
([src/schedule/fuse_reduceop.c](../../src/schedule/fuse_reduceop.c)). With
another reader the inner sum is a buffer both read, as in tinygrad
(`codegen/rangeify.py:74-93` at `3f62a5df`). BatchNorm is the case that
matters: it reads a convolution's output and the mean of it, and fused, the two
would share the convolution's unsummed products, a buffer as many times larger
as the convolution sums elements per output. So the constructor
(`uop_reduce_multi`) keeps both nodes and leaves room in the outer one for the
inner axes, and the gradients of the two readers meet at the inner sum's shape.

The unified rangeify walk then gives each node its ranges and realizes more nodes,
as tinygrad does (`schedule/indexing.py:189-320`): one whose readers index it
differently, and an elementwise op (a CAST is one) or a REDUCE with ranges that an
EXPAND above it ended (an elementwise op right below the EXPAND hands them on to its
sources).  A realized node keeps its buffer only if recomputing it costs something
(`ru_keeps_buffer`, tinygrad's `remove_bufferize`, `schedule/rangeify.py:46-102`):
it reads more than three buffers, or holds a REDUCE of one.  A seed keeps its buffer
too, and so does a computed operand of a matmul or a convolution
(`rb_is_contraction`), which BLAS and the GPU tile kernels read; a CAST of a tensor is
no computed operand, so a weight read in another dtype gets no copy.  Where the device
limits a kernel's buffers (Metal, 31), a wider kernel's sources are then stored as
well and the walk runs again (`ru_limit_bufs`).

Each kernel gets one `UOP_BUFFERIZE` term and one store root
(`rangeify_unified_store_root_at`), which emission reads.  A consumer reads a
kernel through a `UOP_INDEX`, one index per axis (tinygrad's
`STAGE.index(*src_rngs)`, `schedule/indexing.py:93`), and emission turns that into
an `INDEX_E` of a kernel input at the row-major address of the indices.  A
consumer reads any other node as its value, the node's ranges replaced by the
consumer's indices (`ru_read_node`, tinygrad's `substitute`,
`schedule/rangeify.py:101-102`).

A pending write, `ASSIGN(dst, src)`, is no boundary: wnf fires it
(`interact_assign`) once its src is a tensor.  Before the classifier
runs, `materialize_inner_assigns` compiles each nested write's src in
place (the walks that compiling a src starts share the outer walk's
marks, so a chain of view writes into one buffer is walked once, not
once per path to each write), and a value read of that write then reads the src kernel's
output instead (`materialize_write_forward`), as tinygrad schedules a
read of `AFTER(buf, STORE)` with its store.  The write itself fires
right after that kernel's first dispatch (`KernelEntry.post_write`),
so a chain of writes, each read by the next, compiles in one pass.  A
kernel that stores into its write's dst (below) is the write: the
reader reads dst through an alias whose `producer_kid` is that
kernel, so the kernel runs first and nothing is copied.  Two kinds
of reader keep the write and wait one realize iteration for it to
land: a movement, BITCAST, DETACH or CONTIGUOUS_BACKWARD, which may lead to another
write's target (forwarding would retarget that write), and any
reader of a write whose kernel keeps its own output and reads its
own dst, even through an earlier kernel (the kernel would re-fire on
the written state).

A write's src kernel stores straight into dst's buffer, as
tinygrad's STORE into the target (`schedule/prepare.py:243-244`), and
`interact_assign` copies nothing (`materialize_store_target`).  The
kernel must be the ASSIGN's own src kernel, whose output no other
root or later read takes (a root that reaches src only through this
ASSIGN reads dst once the kernel ran), of dst's dtype, shape and
device, with one STORE that writes every element
(`uop_dag_store_full_bytes`).  A dst that is a view of its buffer, a
slice's alias, takes the store through the view: the view composes
into the STORE's address as a load's does (`ru_compose_one_view`),
when it is one view with no negative or broadcast stride and the
kernel has no REDUCE (BLAS and the tile kernels lay out their own
output); not on Metal, whose per-op fallback writes its output
contiguously.  The kernel may read dst only where it stores and
outside any REDUCE (`store_target_reads_in_place`), through dst's own
view, a pad's gated read included, whose address is the store's
wherever the gate holds (`addr_same_ungated`): a src that reads dst
permuted, flipped, shifted or reduced keeps its own output and the
copy, as tinygrad gives such a value a buffer of its own
(`fix_store_hazard`, `schedule/prepare.py:89-101`).  A write into an
earlier write of one buffer, `ASSIGN(ASSIGN(x, s1), s2)` (py's
repeated `x += 1`, tinygrad's store into the first write's AFTER,
which its assign walks down to the buffer, `tensor.py:259-262`),
stores into x too once the earlier write fired this pass or its
kernel stores into x (`store_target_dst`), and in the latter case
only when that kernel feeds the new one (`kernel_feeds`), so the two
stores land in order.  A read of such a write forwards through the
chain, so n updates compile in one pass and run n kernels, as
tinygrad's do; wnf reads a write that fired earlier in the pass as
its dst without reducing its src again (`assign_fire_claimed`).  A
write through a view of such writes, `AFTER(x, ASSIGN(x[0], x[0] + 1))`
on a pending x (py's repeated `x[0] += 1`), stores through the view
the same way (`store_target_view_dst`), and a write's src reads an
`AFTER` whose kernel stores into its buffer as that buffer, through an
alias whose `producer_kid` is the kernel (`after_forward`).  The nodes
between the src and the `AFTER` are rebuilt for the src, not
rewritten, as a view among them may be the write's dst, which must
stay behind the `AFTER`.  A chain of view updates then compiles in one
pass, not one pass per update.  Two
writes of one value in a row, `ASSIGN(ASSIGN(dst, v), v)`, are the first, as
tinygrad drops the second store (`schedule/prepare.py:246-247`): the
second would compile `v` again, its first kernel now storing into
dst.  Such a kernel
is the write, so it dispatches at most once a realize, and the kernel
GC strips it once no root reaches its `UOP_KERNEL` term
(`gc_mark_kernel_reached`), as it would have stripped it once the
output the kernel no longer writes had died.  A JIT capture and BEAM
keep the copy: the capture replays a recorded assign, and BEAM times
a kernel on its live buffers.

py's `contiguous()` is tinygrad's STAGE: a `UOP_BUFFERIZE` with no
ranges, which materialize lowers before anything else
(`materialize_stage`, as tinygrad's `stage_to_anon_store`,
`schedule/prepare.py:226-231`).  A src that has storage already, a
whole buffer, a pending write or a COPY, stands for itself; any other
compiles as its own kernel, whose output every reader takes.  A reader
inside a kernel fires that kernel first through the output's
`producer_kid`; a realize root that only views the output (sort ends in
a flatten) and a write whose src is the output read it as
`AFTER(view, KERNEL)`, which wnf reduces by firing the kernel
(`materialize_after_producer`).  A STAGE lowers once per realize, however
many parents reach it, and py maps each one a realize lowered to its
buffer in every live tensor (`thvm_stage_lowered`, tinygrad's
becomes_map), so it never computes again.  A partial write into a
pending STAGE first gives it a buffer of its own, as tinygrad's assign
does (`tensor.py:261-262`).  A STAGE's gradient is the identity.

## Pass 3: Bind the kernel's inputs

- File: [src/schedule/materialize.c](../../src/schedule/materialize.c)

For each boundary, in fire order, `emit_kernel_for_boundary` reserves a
`KernelEntry` and takes the `UOP_STORE` root rangeify wrote for it.  The
kernel's inputs are the tensors that root reads: `kernel_bind_inputs` rewrites
each read of a tensor, of another boundary's buffer or of a TLam variable with
a shape into an `INDEX_E` of a `UOP_BUFFER`, whose instance is the input's slot
plus 1 (0 is the output), a new slot at the tensor's first read.  This is
tinygrad's `split_store`, whose `debuf` numbers the buffers of a kernel's AST
as it meets them (`schedule/rangeify.py:283-290, 335-341`).

A root that still holds a leaf other than a buffer, a range or a constant (a
pending write, an unfired gradient projection, a variable with no shape) gets no
kernel (`kernel_ast_is_bound`): the realize loop runs `wnf` on the graph and
compiles it again.  A movement boundary whose value a stored tensor already
holds row-major needs none either: the boundary is that tensor (`stored_tid`).

After the simplifications, `kernel_inputs_compact` drops the slots whose reads
all folded away and renumbers the rest, so `n_inputs` is the number of buffers
the kernel's source declares.  The result is a
`KernelUopLift { store_root, out_buf, in_bufs, n_inputs }`; `in_bufs` is a heap
array with one entry per input, so a kernel takes any number of inputs (CPU and
CUDA have no per-kernel buffer cap; Metal's 31 is enforced before emission).

A kernel root may also be an `UOP_AFTER` chain of `UOP_STORE`s: a
kernel that writes its output in ordered passes (a scatter's init,
accumulate and finish stores).  `uop_arity(UOP_AFTER)` is 0, so every
materialize-time pass over a kernel root goes through `uop_root_map_stores` /
`uop_root_each_store` ([src/uop/root_map_stores.c](../../src/uop/root_map_stores.c)):
the arange collapse and the binding of the inputs with its REDUCE repair each
see every store; `uop_dag_own_reduce_axes` gives each
REDUCE of a store ranges of its own, since a value inlined at two readers'
indices leaves two copies of its REDUCE over one range;
`uop_dag_renumber_axes` gives all stores one dense axis-id space, the axes no
REDUCE loops first, then each REDUCE's after those of the REDUCEs in its body;
and `out_buf` is the buffer the stores write (`uop_root_store_buf`).
Emit sets `KernelEntry.no_opts` for such a root, and for any kernel whose
address holds a load (`uop_dag_has_dynamic_index`, a gather or scatter
index); hand_opts, BEAM/autotune and `kernel_apply_opt` then leave the
kernel as a serial loop nest.

Movement ops over a tensor are part of the addresses, so a kernel that reads
`W`, a row of `W` and its transpose has one input, `W`.  A tensor that is
itself a view (a realized slice, a permute, a prior-view chain) is an input of
its own: rangeify composes its view into the addresses over its underlying
buffer (`ru_compose_view_chain`), and the slot is marked
`input_chain_composed` so the backends bind that buffer as is: no
pre-materialization, and no view-offset bias on the UOp walker's pointer.
Such a slot reads past its view's numel (row `t` of `W` reaches `W`'s
element `t*D+D-1`), so the BEAM / AUTOTUNE / JITBEAM isolated search gives
a raw-buffer slot a scratch buffer of the whole buffer behind it, as
tinygrad sizes each beam buffer to its whole PARAM
(codegen/opt/postrange.py:256-258).

A `UOP_GATHER(src, idx, dim)` ([src/uop/gather.c](../../src/uop/gather.c))
lowers in `pm_apply_rangeify` (`ru_lower_gather`) straight to the form
tinygrad's `pm_reduce_load_collapse` leaves once the one-hot sum of
`Tensor.gather` collapses: idx loads at the node's own ranges, and src
loads at those ranges with axis `dim` replaced by the loaded index,
clamped to 0 and gated `INVALID` (read as 0) when the index is out of
range.  No REDUCE is created, so a gather costs one load per output
element and fuses into its consumer like an elementwise op.  src is read
at an address the gather builds itself, so `ru_index_leaf` walks its views
down to storage, and the gather hands its ranges to idx only
(`ru_consumer_passes_rngs`).  A view the walk meets that realized for
another reason (several consumers read it differently) is storage too:
the kernel reads its buffer, the one `visit` binds and the arena keeps
alive.  A src that is not a view of a TEN, VAR, KERNEL output or CONST
(`uop_indexed_operand_is_structural`) realizes its compute source first
(`BUFFERIZE_REASON_INDEXED_SRC`), and `visit` binds the storage itself as
the kernel input, never a view alias.  idx is read
at the node's ranges (`ru_read_operand_at_ranges`): a structural idx
through its storage the same way, so a view-alias TEN's offset and
strides or a lazy SHRINK / FLIP compose into the address exactly, and a
computed idx (`idx + 1`, a cast) fuses into the gather kernel.  Gather and
scatter kernels run on the CPU backend only; emit declines them on a GPU
backend.

A `UOP_SCATTER` ([src/uop/scatter.c](../../src/uop/scatter.c)) is always its
own kernel (`BUFFERIZE_REASON_SCATTER`): `ru_lower_scatter` builds an AFTER
chain of stores over the output buffer instead of an expression.  base is
read at the node's ranges, as a gather's idx is (through its storage when
structural; a computed base fuses into the stores); idx and src at fresh
loop ranges over idx's shape, both through `ru_index_leaf` (a computed idx
or src realizes first).  The accumulate store is a serial
read-modify-write, `OUT[t] = valid ? OUT[t] (op) src : OUT[t]`, where `t`
puts the clamped loaded index on axis `dim`, so an invalid index writes
the old value back; `(op)` is `+` for SUM, `(acc < x) ? x : acc` for MAX
and `(x < acc) ? x : acc` for MIN (tinygrad's CPU MAX,
`codegen/decomp/op.py:84`).  Positions that meet at one output differ
only on `dim` and are visited in ascending order: tinygrad's reduce
order, and REPLACE's last write wins.  SUM, MAX and MIN with
include_self store the identity, accumulate, then combine with base
(S (op) self, as tinygrad; the last store drops when base is the
identity CONST); without include_self they store base (`I (op) base` for
MAX and MIN, so an untouched NaN base becomes I as in tinygrad), reset
every touched position to the identity, then accumulate; REPLACE stores
base, then writes.  The scatter's BUFFERIZE wraps the SCATTER itself, so
no consumer inlines it.  PROD has no
lowering yet: emit declines its kernel with a stderr line.  The ops' semantics,
gradients and py surface are in [gather_scatter.md](gather_scatter.md).

## Pass 4: Render

- File: [src/codegen/render_uop.c](../../src/codegen/render_uop.c)
- Entry: `cg_render_uop_kernel_root(root, name, fp)`; a BUFFER's
  instance is its slot (0 the output, k input k - 1)

Walks the UOp DAG rooted at a `UOP_STORE` (or `UOP_AFTER` chain for
multi-store kernels) and emits MSL.  Coverage:

- **Kernel signature**: typed `device <T> *out [[ buffer(0) ]]` +
  `device const <T> *inN [[ buffer(1+N) ]]`, plus the standard
  thread-position attributes.
- **Loop nest**: `UOP_RANGE` leaves with `axis_type=LOOP` open
  for-loops; `LOCAL` axes bind to `tt`
  (`thread_position_in_threadgroup`); `GLOBAL` to `tg`
  (`threadgroup_position_in_grid`); `REDUCE` opens a for-loop with
  `/*reduce*/` marker.
- **Address arithmetic**: row-major `_idx = a0 * stride0 + a1 *
  stride1 + ...` from output `UOP_RANGE` leaves; `UOP_IADD`/
  `IMUL`/`IDIV`/`IMOD`/`ILT`/`IAND` emit parenthesised infix.
- **Elementwise**: `UOP_ADD`/`MUL`/`CMPLT`/`CMPEQ` -> infix;
  `UOP_NEG`/`RECIP` -> prefix `(-x)` / `(1.0f/x)`;
  `UOP_EXP2`/`LOG2`/`SQRT` -> MSL builtins;
  `UOP_CAST`/`BITCAST` -> `((T)x)` / `as_type<T>(x)`.
- **REDUCE**: when `UOP_REDUCE` appears in an expression, the
  renderer pre-walks the value tree, hoists each reduce to an
  accumulator preamble (`float _accK = init; for (...) _accK =
  combine(_accK, body); }`), and substitutes `_acc<axis>` in the
  expression.
- **OPT pattern-match**: `OPT(_, UNROLL/UPCAST, factor)` -> `#pragma
  unroll(N)`; `OPT(_, LOCAL, _)` -> bind to `tt`;
  `OPT(REDUCE(MUL(LOAD, LOAD), SUM, k), TC, _)` with K divisible by
  8 -> 8x8 `simdgroup_matrix<float, 8, 8>` template emitting
  `simdgroup_load`/`multiply_accumulate`/`store`.
- **AFTER**: emits `threadgroup_barrier(mem_flags::mem_threadgroup)`
  when `UOP_AFTER` crosses a `UOP_BUFFER(scope=LOCAL)` boundary.

The output is validated through `xcrun metal -c` in
[tests/test_render_uop_metal.c](../../tests/test_render_uop_metal.c)
and through real WL workloads (cmpeq/cast/reduce/bitcast/bn_grad/
grad_edge/assign/flip/core/conv_im2col).

## Dispatch

- File: [src/backend/metal/_.m](../../src/backend/metal/_.m)

The Metal backend maintains an MTLLibrary cache keyed on the
`cg_emit_tile_metal` source string.  At first dispatch:
`cg_emit_tile_metal` -> `cg_emit_via_uop` -> `cg_render_uop_kernel_root`
-> MSL string ->
`[MTLDevice newLibraryWithSource:]` -> `MTLComputePipelineState`.
Subsequent dispatches reuse the PSO.

`cg_tile_metal_dispatch_shape` derives `(groups_x, threads_x)` from
the kernel's axis structure (FLAT_GRID / LOCAL_GLOBAL /
GROUP_REDUCE modes).  Threads-per-threadgroup are configured from
`KAX_LOCAL` extents; groups from `KAX_GLOBAL` * other axes.

## Where to look in the code

| Concern | File |
|---|---|
| Movement-as-INDEX rewrites | [src/schedule/indexing.c](../../src/schedule/indexing.c) |
| Symbolic index folds | [src/uop/index_simplify.c](../../src/uop/index_simplify.c) |
| New UOp opcodes | [src/uop/buffer.c](../../src/uop/buffer.c), [store.c](../../src/uop/store.c), [opt.c](../../src/uop/opt.c), [index.c](../../src/uop/index.c) |
| Bufferize / schedule | [src/schedule/bufferize_classify.c](../../src/schedule/bufferize_classify.c), [rangeify_unified.c](../../src/schedule/rangeify_unified.c) |
| Kernel boundary -> kernel entry and inputs | [src/schedule/materialize.c](../../src/schedule/materialize.c) |
| MSL renderer | [src/codegen/render_uop.c](../../src/codegen/render_uop.c) |
| Metal dispatch | [src/backend/metal/_.m](../../src/backend/metal/_.m) |
