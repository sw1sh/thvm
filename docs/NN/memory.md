# Memory And Lifetime Model

Buffer lifetime, memory diagnostics, and the safety boundary around
memory planning.

The practical rule is simple: do not run large autotune or batch-size
sweeps until the small memory invariants here pass and repeated-step
Metal profiles show bounded retained memory.

## Runtime Objects

thvm separates tensor descriptors from backend storage:

- `TenDesc` records shape, dtype, producer kernel, backend id, and
  backend `buf_id`.
- CPU buffers live in `CPU_BUFS`.
- Metal buffers live in `METAL_BUFS`.
- A view-only tensor may share a buffer with another tensor and raise
  that buffer's refcount.
- A materialized kernel output usually gets a new `TenDesc` and a new
  backend buffer unless a view/alias fast path applies.

The heap owns graph structure; the backend tables own bytes.  Correct
memory planning has to respect both: a buffer is reusable only when no
live heap path, tensor descriptor, alias, pending command buffer, or
future replay can read it.

## CPU Accounting

`TTotalBufBytes[]` reports live CPU bytes: the sum of
`CPU_BUFS[i].nbytes` where `refcount > 0`.

`TCpuBufTable[]` returns one row per CPU buffer:

```text
{nbytes, refcount, preserved, freeable, owns_data}
```

CPU also has a per-realize pool boundary:

- `cpu_buf_pool_begin()`
- `cpu_buf_pool_rollback_with_preserve(wm)`
- `mark_gc_preserve(res)`

This rollback is intentionally conservative.  It preserves buffers
reachable from heap roots and result chains, then releases only what is
proven unreachable.  That keeps correctness ahead of memory savings.

On Metal the schedule planner also recycles whole buffers within a realize
(`mem_plan_*` in
[src/schedule/materialize.c](../../src/schedule/materialize.c)): before it
allocates a kernel's output, each planned output whose last reader fires
earlier goes onto the freelist, and a later kernel writes the same buffer.  What
no later output took is pulled back before anything runs: a pass's own outputs
when the pass ends, and the buffers that several results share once every result
is planned.  A launch allocates from the same freelist, and would hand out storage
that a planned kernel still writes.

On the CPU and CUDA, and on Metal with `THVM_METAL_ARENA=1`, the outputs that one
node reads share one arena instead, each at an offset it holds until its last
reader has fired (`arena_compute`).  Outputs and readers are the kernels the pass
emits (`rangeify_unified_bufferize_at`), whichever rule gave a value its buffer.
The CPU and CUDA freelists cannot plan ahead: they move a block to a new buffer id,
so one handed on before its first kernel launched would be allocated twice.
While a call is captured, each output there gets a buffer of its own, and the
capture is planned as a whole when it ends ([TJit Replay
Ownership](#tjit-replay-ownership)).

The rollback covers only the buffers of the realize that just ran. The
buffer of an older result whose `TTerm` wrapper the Wolfram Language has
dropped is freed by `TReclaim[]` (`thvm_wl_reclaim`,
[wl/THVMLink/CSource/thvmlink.c](../../wl/THVMLink/CSource/thvmlink.c)), the
twin of the Python bridge's `py_reclaim`: a collection, then a mark from the
pin table, the definitions, the surviving heap cells and the JIT captures,
then a table-wide free of what is unmarked. A buffer a fired kernel read
stays: the kernel's entry keeps its source graph until `TReset[]`. A dropped
wrapper releases its pin at once (the `ExternPin` manager), so the pin table
is exactly the wrappers still held.

The engine unloads the library once no `LibraryFunction` loaded from it is
left (reloading the package drops them all), freeing the heap through
`WolframLibrary_uninitialize`, and the next call loads it again, possibly at
another address. Each load therefore registers its own `ExternPin`,
`AtpSystem` and `thvm_pri_cb` managers and takes them away when it is
unloaded; a load that finds one of the names still registered fails, since
the engine would keep calling the old address.

## Metal Accounting

Metal has a different lifetime problem: command buffers can still be
using temporary storage after the C dispatcher has finished encoding.
The Metal backend therefore distinguishes four byte classes:

- `LiveBytes`: buffers with `refcount > 0`; these are visible to live
  tensor descriptors.
- `RetainedBytes`: all non-nil `MTLBuffer` storage still held by the
  backend, including freelist buffers with `refcount == 0`.
- `DeferredBytes`: bytes queued for decref after the current Metal
  batch boundary.
- `FreelistBytes`: `RetainedBytes - LiveBytes`; storage held for reuse,
  not currently referenced by tensors.

`TMetalBufTable[]` returns one row per Metal buffer:

```text
{nbytes, refcount}
```

`TMetalBufSummary[]` returns:

```text
<|"LiveBytes" -> ...,
  "RetainedBytes" -> ...,
  "DeferredBytes" -> ...,
  "DeferredCount" -> ...,
  "FreelistCount" -> ...,
  "PeakLiveBytes" -> ...,
  "PeakRetainedBytes" -> ...,
  "PeakDeferredBytes" -> ...|>
```

`TMetalMemoryProfile[]` derives a flatter profile from the summary and
table:

```text
<|"LiveBytes", "RetainedBytes", "DeferredBytes",
  "DeferredCount", "FreelistCount",
  "PeakLiveBytes", "PeakRetainedBytes", "PeakDeferredBytes",
  "BufferCount", "LiveBuffers", "RetainedBuffers",
  "FreelistBytes", "LargestLiveBytes",
  "LargestRetainedBytes"|>
```

Use `RetainedBytes` and `PeakRetainedBytes` to diagnose OS memory
pressure.  `LiveBytes` can look healthy while the backend still holds a
large freelist.

Like CPU, Metal now has a per-realize rollback boundary:

- `thvm_metal_buf_pool_begin()`
- `thvm_metal_buf_pool_rollback_with_preserve(wm)`
- `mark_gc_preserve(res)`

The root marker is backend-aware: every reachable `TAG_TEN` preserves
its owning backend buffer.  Metal rollback first flushes outstanding
dispatch, then drops or freelists unpreserved buffers allocated after
the boundary.  This is still conservative: it only reclaims storage
that is no longer rooted by the heap/result chain.

## Metal Batch Retention

Metal dispatch batching is enabled by default:

```text
THVM_METAL_BATCH=1
```

Temporary buffers released while a batch is open are queued through
`metal_buf_decref_after_batch`.  The queue is drained by
`metal_dispatch_flush()` when:

- `backend_dispatch_end_all()` closes the outermost batch;
- a host read/write needs synchronized contents;
- an allocation would exceed `THVM_METAL_DEFER_BYTES`;
- the deferred queue reaches its hard cap.

`THVM_METAL_DEFER_BYTES` defaults to `1073741824` bytes.  Set it lower
for debugging:

```bash
THVM_METAL_DEFER_BYTES=134217728 ...
```

Set it to `0` to flush as soon as a deferred decref is queued.  That is
useful for lifetime tests, but it usually hurts throughput.

Metal also caps retained freelist storage:

```text
THVM_METAL_FREELIST_BYTES=1073741824
```

The freelist stores `MTLBuffer` objects after their refcount reaches
zero so exact-size future allocations can reuse them.  When freelist
bytes exceed the cap, the backend drops the largest free buffers first.
Set this to `0` to disable retention of dead Metal buffers while
debugging memory pressure.

Alias-only kernels need special care.  A same-numel reshape can alias
the input buffer and release the preallocated output buffer without
encoding a command buffer at all.  The output buffer was allocated
speculatively and has never been submitted to the GPU, so the Metal
backend drops it directly to the freelist/free path instead of queuing
a deferred decref.  During TJit replay the captured output id can be
stale because the output tensor is already bound to the input buffer;
the backend therefore checks the output tensor's current buffer before
touching refcounts.  This is covered by
`metal-real/alias-reshape-drops-unused-output-immediately`.

## TJit Replay Ownership

TJit capture is also a memory root.  During the first call, every
recorded dispatch buffer is retained and marked preserved so the
post-realize rollback cannot free buffers that a future replay will
read.  Every record replays, as tinygrad's jit cache keeps each kernel
the capture ran, with two exceptions marked `ReplaySkip`:

- in a rootless capture, an assignment whose source is a dispatch
  output is sunk into that dispatch, which then writes the destination;
- under `prune=True` (Python) or `"Prune" -> True` (TJit), a dispatch
  that depends on no JIT input is not replayed: its output from the
  capture stands.  A kept dispatch reads such an output through a private
  copy (`jit_capture_prune`), because the output's own storage may go to
  another dispatch.  Where replay packing has already given several
  dispatches one buffer, that buffer holds the last writer's bytes once
  the capture has run, so the pruned dispatches run one more time, in
  order, and each copy is taken as its dispatch finishes.

Retained buffers stay retained until `TJitDrop` or runtime reset.

On the CPU and CUDA the realizes inside one captured call share what they
compute: the map from graph nodes to the buffers holding their values
(`MATERIALIZED_LOC_TABLE`, `schedule/materialize.c`), which otherwise lasts
one realize, stays until the capture ends, so a loss and its gradient run
one forward.  When a realize has written a buffer, the values computed from
that buffer leave the map with it.  A loss realized after the optimizer's
step therefore runs its forward again on the new parameters, as it does
without a capture; realize it before the step, or together with it
(`loss.realize(*opt.schedule_step())`), to share the gradient's.

`TJitCaptureSummary` reports `ReplayLiveDispatches` and
`ReplaySkipped` so benchmark output separates the captured IR size
from the records actually replayed.  It also reports
`ReplayPackedDispatches`: rootless Metal tile outputs whose replay
buffer id was rewritten to an earlier same-size temporary slot after
capture finalization.

On the CPU a capture's temporaries share one arena (`jit_plan`,
[src/jit/plan.c](../../src/jit/plan.c)), as tinygrad plans the memory of a
whole captured call (`engine/jit.py` `jit_lower`, `schedule/memory.py`).  The
wrapper calls it last, after it has declared the inputs and pruned.  A buffer
lives from the first captured op that touches it to the last, and buffers that
never live together share bytes, so a capture holds what lives at one time.
A temporary keeps its buffer id and only its storage moves, since every CPU
kernel looks its buffers up as it launches.  These keep their own storage:

- a buffer that a live Tensor, a pin or a definition reaches;
- the declared inputs, the arguments of a custom kernel, and a buffer that
  another capture retains;
- one whose first captured use is not the kernel that makes it, as it brings
  bytes from before the call.

A kernel that writes only part of its output finds the bytes of another value
there and not zeros, so a replay zeroes that output first.  A capture that also
runs kernels on a GPU is not planned: Metal and CUDA reuse whole buffers
instead, as follows.

Replay slot packing is deliberately conservative:

- it runs only for rootless TJit captures;
- it only packs Metal tile dispatch outputs, not alias or generic
  Metal JIT routes;
- it skips outputs whose tensor descriptor was retargeted to a
  persistent assignment destination;
- it skips any output read by a later explicit ASSIGN, because ASSIGN
  records still refer to tensor ids rather than captured buffer ids;
- it reuses only exact-size slots whose last captured dispatch read is
  before the candidate producer.
- in a capture that will be pruned, it skips every output a tensor the
  host still holds reaches (`jit_capture_hold_host`, marked from the
  host's pinned terms).  tinygrad holds the buffers of every live Tensor
  out of its planner (`engine/jit.py:161`).  A weight that a lazy loader
  prepares inside the captured forward and keeps is such a tensor: packed
  away, its buffer would hold another dispatch's bytes, and a later
  capture that reuses the weight would compute with those.  Prune then
  reads the weight in place, without a copy.

Set `THVM_JIT_REPLAY_PACK=0` to disable this rewrite when bisecting a
memory or correctness issue.

A value with several readers gets no buffer for that alone.  The schedule
stores it where its readers index it differently, and
`ru_keeps_buffer`
([src/schedule/rangeify_unified.c](../../src/schedule/rangeify_unified.c))
drops the buffer again where recomputing the value is cheap, as tinygrad's
`remove_bufferize` does (`schedule/rangeify.py:46-102`).  An expanded
broadcast view is never a buffer of its own.

`DUMP_MEMORY_PLAN=1` on `wl/Examples/beautiful-mnist/bench-train.wls`
prints the largest live Metal buffers with producer-kernel metadata.
Add `DUMP_MEMORY_IR=1` to include the producer program, scalar/tile
lowering summaries, and consumer kernel briefs for those top buffers.
For `metal-alias` reshape outputs the dump now prints both
`producer` and `origin`: `producer` is the alias dispatch that owns
the output TenDesc, while `origin` follows the alias chain to the
first real producer of the bytes.  Use `origin_ir` when choosing the
next fusion rule; the alias reshape itself does not allocate the large
buffer.
With replay slot packing and large `EXPAND` relaxation, the current
BS=32 profile is dominated by smaller conv/backward movement
intermediates:

- many `10,240,000` element f32 buffers (`40.96MB`) whose immediate
  producer is a one-op `metal-alias` RESHAPE, but whose `origin`
  producer is a large REDUCE tile kernel.  The common origin shapes
  are `MUL/PERMUTE/RESHAPE/EXPAND/REDUCE` and
  `RESHAPE/MUL/EXPAND/ADD/PERMUTE/REDUCE`; each feeds a 24-way
  PAD/ADD consumer plus a smaller reduce consumer.
- the former hot untuned tile gap was the 24-input movement fan-in:
  `RESHAPE=24, PAD=24, ADD=23`, `out_numel=460800`, with default
  axes `{LOOP, LOOP, LOOP}` and shape `{1, 25, 18432}`.  The proposer
  now skips the unsplittable leading axes and offers `LOCAL`
  candidates on the inner loop axis, so the bounded BS=32 profile no
  longer reports timed fusion gaps.  This makes the shape autotunable;
  it does not by itself reduce dispatch count or live bytes.

That points to three separate memory jobs:

- **Fusion job:** avoid materializing shared im2col-like
  movement/add producers when consumers can inline the scalar index
  expression cheaply enough, or fuse the consumers around the shared
  producer so the huge tensor is never a global buffer.
  Do not solve this by merely turning same-pass movement wrappers into
  input-slot aliases: current Metal lowering treats input slots as
  flat contiguous buffers, and a bounded probe of that approach made
  the first warmup step stall badly.  The correct fix needs scalar
  index fusion or a view-aware input contract, not a silent alias
  substitution.
- **Replay allocator job:** once a TJit capture is finalized, pack
  live temporary outputs into reusable replay slots by captured op
  lifetime.  The first rootless Metal pass reduced the BS=32 memory
  plan from about `3.62GB` peak / `5.26GB` total live bytes to about
  `1.99GB` peak / `3.56GB` total live bytes.  The remaining headroom is
  mostly blocked by true multi-consumer producers rather than simple
  non-overlapping temporaries.
- **Broadcast inlining job:** avoid materializing expanded broadcast
  views when every consumer can carry the index expression.  The first
  targeted Metal rule reduced the BS=32 memory plan further to about
  `627MB` peak / `1.93GB` total live bytes by removing the largest
  `1.31GB` expanded conv-backward buffer.

## Safety Boundary

Current policy:

- Schedule reuse through the freelist is on for Metal only; unused pushes are
  pulled back before a kernel runs.  `THVM_METAL_REUSE_BUFS=0` turns it off.
- A buffer is reused after its last reader in firing order, not in graph
  depth: a shallow kernel can fire after a deeper one.
- Every backend also reuses a buffer after its last real decref.
- Large performance sweeps stay blocked until Metal profiles prove
  retained memory is bounded under repeated steps.

## Fusion And Memory

Fusion is the largest real memory win, because an unfused chain
allocates every intermediate output.  The current direction is:

1. Let `bufferize_classify` (`src/schedule/bufferize_classify.c`) pick larger legal boundaries.
2. Let `rangeify` lower movement, elementwise, and reduction chains
   into one scalar graph.
3. Let tile/scalar renderers consume that graph.
4. Let `kernel_opts_propose` and autotune choose axis transforms.

This avoids backend-specific custom kernels as the main solution.
Metal GEMM and conv fast paths may exist as compatibility or parity
bridges, but the target path is lowered primitives plus search.

Boundary fusion policy runs in `bufferize_classify`
([src/schedule/bufferize_classify.c](../../src/schedule/bufferize_classify.c))
alongside `rangeify_unified`
([src/schedule/rangeify_unified.c](../../src/schedule/rangeify_unified.c)).
Metal direct Metal Shading Language (MSL) kernels can bind at most 30 input buffers without
argument buffers, so `ru_limit_bufs` (tinygrad's `_limit_bufs`,
`schedule/rangeify.py:176-198`) stores sources of a wider kernel until it
binds at most 31 buffers, its output included.  `THVM_MAX_KERNEL_BUFFERS`
changes that cap.

Memory diagnostics should be read with fusion diagnostics:

- `TProfileProgramGroups[TProfileDelta[before, after]]` tells which
  repeated program shapes dominate time.
- The beautiful-mnist benchmark also prints top program groups by
  dispatch count; use `DUMP_GROUP_CONSUMERS=1` to show direct
  consumer kernels for those rows.
- `TProfileFusionGaps[TProfileDelta[before, after]]` filters those
  groups to hot shapes that are not yet tile-tunable.
- `TKernelTileUops[kid]` and `TKernelTilePlan[kid]` show whether the
  tile path can consume it.
- `TMetalMemoryProfile[]` shows whether that fused/tiled path keeps
  retained Metal memory bounded.

A good fusion change should usually reduce one or more of:

- kernel count;
- repeated program-group count;
- live intermediate bytes;
- peak retained Metal bytes;
- per-step dispatch time.

Do not accept a speed win that causes unbounded `PeakRetainedBytes`.

## Diagnostic Workflow

Use small correctness and lifetime tests first:

```bash
make bin/test_metal_real
bin/test_metal_real
make wl
wolframscript -code 'PacletDirectoryLoad["wl/THVMLink"]; Get["WolframInstitute`THVMLink`"]; r=TestReport[{"wl/THVMLink/Tests/memory_plan_bridge.wlt","wl/THVMLink/Tests/metal_dtypes.wlt","wl/THVMLink/Tests/kernel_profile.wlt"}]; Print[r["TestsSucceededCount"], " passed, ", r["TestsFailedCount"], " failed"]; Exit[If[r["TestsFailedCount"] > 0, 1, 0]]'
```

Then use a small repeated-step probe.  Keep batch size and step count
small until retained memory is proven bounded:

```bash
BS=32 WARMUP_STEPS=1 N_STEPS=2 \
DEV=metal THVM_TILE=1 \
THVM_METAL_DEFER_BYTES=134217728 \
THVM_METAL_FREELIST_BYTES=1073741824 \
SHOW_MEMORY_PROFILE=1 SHOW_PROGRAM_PROFILE=1 SHOW_FUSION_GAPS=1 \
wolframscript -f wl/Examples/beautiful-mnist/bench-train.wls
```

To tune only a known hot kernel without running a broad sweep, pass a
comma-separated kid list:

```bash
POST_AUTOTUNE_KIDS=1 \
BS=32 WARMUP_STEPS=1 N_STEPS=1 \
DEV=metal THVM_TILE=1 \
wolframscript -f wl/Examples/beautiful-mnist/bench-train.wls
```

In the current bounded profile, kid 1 is the former 24-way
movement-fan-in gap.  `TKernelVariants[1]` shows `LOCAL(axis=2,
factor=64)` improving that kernel from about `328us` to `275us`, but
full-loop time remains around `800ms` because the replay still fires
about `2118` dispatch records.

Read the two benchmark memory lines:

```text
metal_memory before_timed: ...
metal_memory after_timed:  ...
```

Expected properties for a healthy small run:

- `DeferredBytes` is `0` after the timed window.
- `DeferredCount` is `0` after the timed window.
- `RetainedBytes` may exceed `LiveBytes`, but should stabilize across
  repeated steps.
- `PeakRetainedBytes` should not grow without bound when the same TJit
  replay runs repeatedly.
- BS=32 `beautiful_mnist` with one warmup and two timed steps should
  finish with live Metal storage in the hundreds of MB, not many GB.

Only after that should larger batch tests be considered.  A single
large run that spikes memory pressure is not a valid tuning result.

## LeNet CPU baseline

The LeNet probe measures one forward plus one backward target on CPU:

```text
TenDescs:      511
Buf bytes:     about 15.6 MiB
KernelEntries: 330 before view/fusion cleanup, about 280 after
```

These numbers show that conv partials and elementwise chains dominate
CPU allocation.  They are not sufficient for Metal training, where
pressure is driven by retained `MTLBuffer` storage, deferred batch
releases, and fused/tiled dispatch coverage.

The probe script:

```bash
wolframscript -f wl/Examples/lenet-mnist/memory-probe.wls
```

Use it for CPU regression context.
