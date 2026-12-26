# Gather and scatter

Two native UOps index a tensor by the values of another:
`UOP_GATHER` reads, `UOP_SCATTER` writes.  They give tinygrad's
`Tensor.gather`, `scatter_reduce` and `scatter` the same values tinygrad
computes through one-hot masks, at O(|index|) cost instead of
O(|index| x |axis|): an embedding lookup over a 1e5-row table costs the
same as one over a 1e3-row table.

## Semantics

`UOP_GATHER(src, idx, dim)` ([src/uop/gather.c](../../src/uop/gather.c)) has
idx's shape and src's dtype:

```
out[i] = src[i with i_dim := idx[i]]   if 0 <= idx[i] < src.shape[dim]
       = 0                            otherwise
```

This is tinygrad `Tensor.gather` (`mixin/op.py:1023-1041`): its one-hot
sum selects nothing for an index out of range.  `uop_gather` returns 0
unless the operands have equal rank, idx has an int dtype, `dim` is in
range and `idx.shape[d] <= src.shape[d]` for every `d != dim`.

A kernel address is an int32, so both ops read their index through
`uop_index_i32` ([src/uop/index_i32.c](../../src/uop/index_i32.c)): a 64-bit
index that int32 does not hold becomes -1, which is out of range, as
tinygrad's 64-bit comparison makes it.

`UOP_SCATTER(base, idx, src, dim, kind, include_self)`
([src/uop/scatter.c](../../src/uop/scatter.c)) has base's shape and dtype.
With `t(p)` = p with `p_dim := idx[p]` and a valid p one whose index is in
range:

- `SUM`, `PROD`, `MAX`, `MIN`: `out = S (op) T`, where `S[j]` folds the
  src values of every valid p with `t(p) = j` in row-major p order (the
  kind's identity when there is none) and `T` is base, or with
  `include_self = 0` the identity at every position some p writes.  This
  is `scatter_reduce` (`mixin/op.py:1126-1134`).
- `REPLACE`: the last valid write along `dim` wins, base elsewhere
  (`scatter`, `_masked_merge`, `mixin/op.py:1170-1177`).

`scatter_identity_bits` gives tinygrad's exact identities (0, 1, the dtype
minimum or maximum, `dtype.py:69-77`): -inf / +inf for a float (-448 /
448 for fp8e4m3), the ends of the integer range, False / True for bool.
`uop_scatter` returns 0 for a MAX or MIN whose identity does not fit the
CONST's 32-bit payload (an i64, a u64 MIN).

MAX and MIN combine as tinygrad's CPU backend does: `max(acc, x)` is
`(acc < x) ? x : acc`, the CPU form of `Ops.MAX`
(`codegen/decomp/op.py:84`) that a reduce folds as `acc = MAX(acc, x)`
(`codegen/__init__.py:203`), and `min(acc, x)` is its mirror
`(x < acc) ? x : acc`, which tinygrad computes through a negated (float)
or inverted (int) MAX (`mixin/op.py:494`, `elementwise.py:404-408`).  So
among equal values the first in p order stays (-0.0 then +0.0 gives
-0.0), a NaN src never wins, a NaN base yields to `S` where it is
combined, and an untouched NaN base becomes the identity, as
`MAX(I, NaN) = I`.  tinygrad keeps a NaN base at positions outside the
index's extent along the other dims for some shapes and folds it to I for
others (its codegen folds `MAX(-inf, x)` shape by shape); thvm always
gives I there, which also agrees with tinygrad's gradient (0 to the base).

## Lowering

Both lower in `pm_apply_rangeify`; [lowering_passes.md](lowering_passes.md)
has the detail.

- A gather is a guarded indexed load: idx loads at the node's own ranges,
  src at those ranges with axis `dim` replaced by the loaded index, gated
  to 0 when it is out of range.  It creates no REDUCE and fuses into its
  consumer like an elementwise op (`gather * 2 + 1` is one kernel).  An
  index grid computed on the fly (`idx + 1`, a negative index wrapped by
  `x[idx]`) fuses too; a src that is not a view of storage realizes first.
- A scatter is always its own kernel: an AFTER chain of stores, with a
  serial read-modify-write over the index space.  An invalid index writes
  the old value back.
- Kernels holding either op are flagged `no_opts` and run on the CPU
  backend only: emit declines them on a GPU backend.
- The index is read from its buffer at run time, so a JIT capture replays
  with the index rewritten in place or rebound (TinyJit's fresh inputs).
  An index view's offset, by contrast, is a constant of the kernel: a
  decode loop that slices `allpos[:, p:p+1]` gets one kernel per position,
  like every other shape or offset thvm cannot keep symbolic.

## Gradients

The chain rule ([grad.md](grad.md)) follows the one-hot formulations:

- `GATHER`: src gets the cotangent scatter-added into zeros of its shape,
  accumulated in float32 for 16- and 8-bit floats (`sum_acc_dtype`).
- `SCATTER(SUM)`: src gets the cotangent gathered back; base gets it as
  is, or without `include_self` with every written position zeroed (a
  `REPLACE` scatter, tinygrad's `_inv_mask`).
- `SCATTER(MAX)` and `SCATTER(MIN)`: tinygrad's gradient of its dense
  `M.maximum(T)` (`mixin/gradient.py:10-13, 78-79, 81`).  Tied maxima split
  the cotangent evenly, a tie between the src maximum and the base gives
  each side half, an untouched base equal to the identity keeps half (its
  src maximum is the identity too), and an invalid index gets 0.  The src
  maximum is recomputed by a scatter; the tie count is one more scatter-add
  and every other step a gather or an elementwise op, so the backward stays
  O(|base| + |idx|).
- `SCATTER(PROD)`: src gets the product of the other factors times the
  cotangent (`mixin/gradient.py:14-18`), base the product of what landed on
  it.
- `REPLACE`: the last write gets the cotangent, a write another one replaced
  gets 0, and base keeps it where nothing landed.
- The index gets no gradient.

## `nn_gather`

Python and Wolfram both gather through `nn_gather`
([src/nn/gather.c](../../src/nn/gather.c)), which picks the form: on the CPU
one `UOP_GATHER`; on a GPU backend, and over an axis of symbolic length,
tinygrad's one-hot mask summed along a new axis, which codegen folds to one
load ([lowering_passes.md](lowering_passes.md)).  The two give the same
values; the gradient of the second reads the whole axis for each index.

## `nn_scatter`

`nn_scatter` ([src/nn/scatter.c](../../src/nn/scatter.c)) takes a `SCATTER_*`
kind or `NN_SCATTER_MEAN`, and is behind Python's `scatter` and
`scatter_reduce` and Wolfram's verbs.  On the CPU it is one `UOP_SCATTER`,
two for a mean; on a GPU backend, over an axis of symbolic length, and for the
maximum or minimum of a 64-bit int, whose identity a kernel's 32 bits do not
hold, it folds src beside a one-hot mask of the index, as tinygrad does.

- `SUM` adds in tinygrad's `sum_acc_dtype`: float32 for a half, which keeps
  its dtype, and at least 32 bits for an int, which the result keeps.
- `NN_SCATTER_MEAN` divides that sum by a second one that counts, as
  tinygrad's `mask.where(1, 0).sum(-1)` plus 1 (or plus 1 only where
  nothing lands, without include_self) does (`:1131-1133`): a `SUM` of ones
  onto ones.  It has x's float dtype, float32 for an int.
- src is cut to the index's shape first, as in tinygrad's `_pre_scatter`.

## Wolfram

- `TGather[x, axis, index]` takes one position for every slice along the axis.
  Its result has x's dtype, and a list's positions outside the axis read 0.
- `TEmbeddingMatrix[table, ids]`, `TEinGetAt` and `t[[{3, 1, 1}]]` (a list with
  no even step) take whole slices.  The first two also take an int tensor of any
  shape, read when the graph runs; in a list, an id outside the axis is a
  Failure.
- `TEinSetAt`, `TEinAddAt` and `TEinSubAt` put whole slices in, add or subtract
  them by `nn_scatter`, at a list or an int tensor of positions along the
  bracketed axis.  The result has x's dtype.

## Python

On the CPU backend (`Device.DEFAULT == "CPU"`):

- `Tensor.gather(dim, index)` is `nn_gather` with tinygrad's
  checks and exception types (RuntimeError for a rank mismatch or a
  non-int index, IndexError for `dim`, AssertionError for the shape rule).
- `Tensor.embedding(idx)` and `nn.Embedding` gather rows: shape
  `(*idx.shape, embed)`, a zero row for an id outside `[0, vocab)`,
  negative ids included, as tinygrad's one-hot embedding reads them.
  `nn.Embedding` raises TypeError for a non-int index.
- `x[idx]` with one Tensor, list or ndarray index selects rows along axis
  0: a negative index counts from the end, one still out of range reads
  a zero row, a non-int index raises IndexError.  Every other form
  is tinygrad's `_getitem`: one index tensor reads through `gather`, several
  through one linear index or a one-hot mask.
- All three are differentiable: the weight's gradient is a scatter-add.
- `Tensor.scatter_reduce(dim, index, src, reduce, include_self=True)`
  is `nn_scatter` with reduce `"sum"`, `"prod"`, `"mean"`, `"amax"` or
  `"amin"`, after `_pre_scatter`'s checks and exception types
  (`mixin/op.py:1077-1093`).  Every form is differentiable (a mean's gradient
  goes through the division).  An index outside `[0, self.shape[dim])` is
  dropped, so -1 padding is inert.
- `Tensor.scatter(dim, index, src, reduce=None)` is a `REPLACE` scatter:
  the last write along `dim` wins (`:1136-1168`).  A scalar src fills
  index's shape in self's dtype; `reduce="add"` is scatter_reduce `"sum"`
  and `"multiply"` is `"prod"`.

On another device all of them build tinygrad's one-hot form, which carries
its gradient.

## Deviations from tinygrad

- `USE_ATOMICS` is accepted and changes nothing.  tinygrad's atomic
  embedding backward clips an out-of-range id into `[0, vocab)`
  (`nn/__init__.py:356`), so padding with -1 would dump the padded
  positions' gradient into row 0; thvm drops it, as the forward reads it
  as 0 and tinygrad's default path does.
- Native gather and scatter run on the CPU backend only.
- Off it, `REPLACE` finds the last write as the largest position of the index
  that lands, one maximum and one sum.  tinygrad chains a select for each
  position (`_masked_merge`), a graph as deep as the index is long.
- A NaN src never wins an amax / amin scatter in thvm, which folds every
  position serially.  tinygrad's CPU kernels unroll the one-hot axis by a
  shape-dependent factor and fold each unrolled chunk left to right
  (`expand_horizontal_reduce`, `codegen/__init__.py:206-209`), so a NaN at
  the head of a chunk wins that chunk: with [nan, 1, 2] landing on one
  position, master gives nan among 8 ids and -inf among 40 ids with
  include_self, and 2.0 without it, where thvm gives 2.0.  Without a NaN
  src, and without a NaN base outside the index's extent (see above), the
  values match tinygrad bit for bit.
- A position or offset in an index view is compiled into the kernel (see
  Lowering); tinygrad keeps a bound Variable symbolic.
- A scatter_reduce mean divides as every thvm division does, `sum *
  (1/count)`.  tinygrad's CPU renderer turns `a * (1/b)` into a true
  division (`codegen/decomp/op.py:122-125`), so a mean can land one ulp
  away: 59 / 3 is 19.666668 in thvm and 19.666666 in tinygrad.

## Performance

Measured on the Linux CPU pod (C JIT):

| Case | Time |
|---|---|
| gather, V = 1e4, N = 1024, D = 64 | ~1.2 ms (the one-hot formulation: 0.89 s) |
| embedding forward + backward, N = 1e5, D = 64, V = 1e3 | 17 ms |
| same, V = 1e4 | 17 ms |
| same, V = 1e5 | 32 ms (the extra V x D gradient init) |
| 2-layer GraphSAGE, mean aggregation, N = 1000, E = 1e4, D = 32: one TinyJit replay of forward + backward + Adam | 8-23 ms |

## Tests

- [tests/test_uop_gather_scatter_ir.c](../../tests/test_uop_gather_scatter_ir.c):
  constructors, checks, hash-consing, rewrite and GC round trips.
- [tests/test_uop_gather.c](../../tests/test_uop_gather.c),
  [tests/test_uop_scatter.c](../../tests/test_uop_scatter.c): forward values
  against host loops on both CPU backends, operand forms and views,
  fusion, loop bounds, JIT replay.
- [tests/test_uop_scatter_max.c](../../tests/test_uop_scatter_max.c): MAX
  and MIN forward on both CPU backends: ties, signed zeros, identity hits,
  NaN, the exact identity bytes of ten dtypes, BEAM=2, JIT replay and a
  GC of live graphs.
- [tests/test_grad_gather_scatter.c](../../tests/test_grad_gather_scatter.c):
  gradients in every chain-rule mode, finite differences, second order, and
  the one-hot form of `nn_scatter` against `UOP_SCATTER`.
- [tests/test_grad_scatter_max.c](../../tests/test_grad_scatter_max.c): MAX
  and MIN gradients in every chain-rule mode: a case pinned to tinygrad
  master's own gradients, tie-rich data, finite differences, a computed
  src, linear backward kernels under JIT capture and replay, half, and a GC
  between firing the chain rule and realizing it.
- [tests/test_nn_ops.c](../../tests/test_nn_ops.c): both forms of `nn_gather`
  and `nn_scatter` on the CPU, by dtype, and a symbolic axis.
- [py/tests/test_gather_parity.py](../../py/tests/test_gather_parity.py):
  ports of tinygrad's gather, embedding and index tests.
- [py/tests/test_gather_scale.py](../../py/tests/test_gather_scale.py): the
  table size barely moves an embedding step.
- [py/tests/test_scatter_reduce_parity.py](../../py/tests/test_scatter_reduce_parity.py):
  ports of tinygrad's scatter, scatter_add and scatter_reduce (sum, mean)
  tests, with gradients against tinygrad's autograd, numpy and finite
  differences; -1 padded indices; the ATP aggregation; TinyJit replays
  with fresh index buffers; both CPU routes.
- [py/tests/test_scatter_amax_parity.py](../../py/tests/test_scatter_amax_parity.py):
  scatter_reduce amax and amin, forward bit for bit and gradients against
  tinygrad master and its dense formulation in float64 numpy: ties,
  include_self, dims 0 / 1 / -1, -inf bases, -1 padded ids, int32, both CPU
  routes.
- [py/tests/test_segment_log_softmax.py](../../py/tests/test_segment_log_softmax.py):
  the ATP listwise loss (amax shift, sum mass) against tinygrad master and
  float64 numpy, and 10 TinyJit Adam steps whose parameters track
  tinygrad's step by step, on both CPU routes.
- [py/tests/test_graphsage_train.py](../../py/tests/test_graphsage_train.py):
  10 TinyJit Adam steps of a mean-aggregation GraphSAGE on fresh -1
  padded edge buffers, against a float64 numpy run.
