# The NN layer (`src/nn/`)

tinygrad's NN-level Tensor ops ported once in C over the UOp constructors
(`src/uop/`), so the py package, THVMLink and other hosts build one graph from
one implementation.

## Values

An op takes and returns `Tensor` (src/thvm.h): the UOp term with its dtype and
shape, as tinygrad's Tensor carries them.  Ops compute shapes from their
arguments and never walk the graph under them.  A result with `t == 0` is a
failed op (bad rank, mismatched shapes, an empty window, a groups mismatch).

Each op replays py/thvm/tensor.py's construction order call for call, so a front
end that switches to an `nn_*` op keeps its kernel keys:

| C | tensor.py | tinygrad |
|---|---|---|
| `nn_move`, `nn_reshape`, `nn_permute`, `nn_expand`, `nn_shrink_to` | `reshape`, `permute`, `expand`, `pad`, `shrink`, `shrink_to` | mixin/movement.py |
| `nn_cast`, `nn_unary` | `cast`, `_unary` | |
| `nn_broadcast`, `nn_promote`, `nn_binop`, `nn_sub` | `_broadcast`, `_binop` (a mixed pair in its least upper dtype), `__sub__` | mixin/elementwise.py:24-34, dtype.py:180-194 |
| `nn_full`, `nn_scalar`, `nn_binop_f` | `_const_broadcast`, `_wrap_other`, an op with a float | uop/ops.py:603-605 |
| `nn_cmplt`, `nn_where` | `__lt__`, `where` | mixin/elementwise.py:426-438 |
| `nn_reduce`, `nn_mean` | `_reduce`, `mean` | |
| `nn_elementwise` (`NN_EXP` .. `NN_ABS`) | `exp`, `log`, `sigmoid`, `tanh`, `relu`, `gelu`, `erf`, `rsqrt`, `square`, `sign`, `abs` | mixin/elementwise.py |
| `nn_maximum`, `nn_minimum` | `maximum`, `minimum` | mixin/gradient.py:78-79 |
| `nn_softmax` | `softmax`, `log_softmax` | mixin/op.py:657-700 |
| `nn_layernorm`, `nn_batchnorm` | `layernorm`, `batchnorm` | mixin/op.py:1646-1683 |
| `nn_dot`, `nn_linear` | `__matmul__`, `linear` | mixin/op.py:387-392, 1254-1271 |
| `nn_pool`, `nn_conv2d`, `nn_max_pool2d` | `_pool`, `conv2d` (1 or 2 spatial axes), `max_pool2d` | mixin/movement.py:598-616, mixin/op.py:1335-1378, 1564-1605 |
| `nn_conv_transpose2d` | `conv_transpose2d` | mixin/op.py:1607-1645 |
| `nn_pow` | `pow`, `__pow__` (one `UOP_POW`, lowered at emit in `src/uop/sym.c`: an int pair wraps in its dtype) | mixin/elementwise.py:547-570 |
| `nn_gather` | `gather` ([gather_scatter.md](gather_scatter.md)) | mixin/op.py:1048-1066 at `3f62a5df` |
| `nn_scatter` | `scatter`, `scatter_reduce` ([gather_scatter.md](gather_scatter.md)) | mixin/op.py:1102-1202 at `3f62a5df` |
| `nn_arange`, `nn_tri` | `arange` (a host-written leaf), `triu`, `tril` | mixin/op.py:166-195, 233-280 |
| `nn_sparse_categorical_crossentropy` | `sparse_categorical_crossentropy` (the mean over the labels that are not -1) | mixin/op.py:1759-1785 at `3f62a5df` |
| `nn_scaled_dot_product_attention` | `scaled_dot_product_attention` (no dropout) | mixin/rand.py:315-329 at `3f62a5df` |

The rest of tinygrad's Tensor API (compares, div / mod, pad modes, getitem, the
cumulative, pool, sort and loss ops) is py/thvm/mixin.py, ported from tinygrad's
mixins over these ops, as tinygrad's Tensor inherits its own.

The dtypes are tinygrad's.  `nn_unary` takes an int or bool in float32 for
every op but NEG, and so does `nn_softmax`, where tinygrad's x - max wraps;
`nn_sub` promotes a mixed pair before it negates; `nn_minimum` of ints is a
select, since the lowest int and every unsigned int have no negation; `nn_mean`
and `nn_conv2d` sum ints in at least 32 bits (`nn_sum_dtype`), and `nn_mean`
divides a half's float32 sum before it rounds, so a sum past the half's largest
value still has a mean.  A Python int that the tensor's int dtype cannot hold
keeps its value in a comparison, a division, a remainder, a power's exponent
and a maximum or minimum (`_outside`, `_fit` in tensor.py), as tinygrad's weak
constants do; a sum, a product or a bit operation wraps it.  `nn_dot_in`,
`nn_conv2d_in` and `nn_softmax_in` take the result's dtype, the `dtype`
argument of `matmul`, `conv2d` and `softmax`; the operands of a wider sum widen
before the product.  py/tests/test_api_args.py compares every method's arguments
and defaults with tinygrad's, so a pin move that changes one fails there.

The ops follow tinygrad where tensor.py did not: `nn_linear` multiplies by a
1-D weight, `nn_batchnorm` scales by weight before invstd, and `abs` is
x * sign(x).  One difference stays: softmax's max is not detached, since a
DETACH under a nested reduce's backward hits an open scheduler bug
(py/tests/test_detach_reduce_bwd_parity.py); its gradient is zero either way.

`nn_arange` takes a symbolic dimension (a packed `KVAR_BASE | id` extent) as its
stop with start 0 and step 1, as tinygrad's arange of a Variable does: the ramp
runs to the variable's upper bound and is shrunk to its value.  So `triu`,
`tril` and causal attention work over a symbolic length
([symbolic_shapes.md](symbolic_shapes.md)).  An op that cannot be built
gives 0, and every op passes an operand of 0 on, so a mask that failed fails
the attention rather than leaving it unmasked.

## Flat ABI

Every op goes through one function, `nn_call` (src/nn/call.c), which checks its
arguments at the boundary.  Hosts reach it through one export each:

```c
// py/csource/thvm_py.c, libthvm_py (Python's ctypes, any FFI)
uint64_t py_nn(uint32_t op, uint64_t const *terms, uint32_t *desc, uint32_t nt,
               int32_t const *ints, uint32_t ni, double const *reals, uint32_t nr);
uint32_t py_nn_op(char const *name);       // the op id of "conv2d", "relu", ...
```

A tensor crosses as its term plus a descriptor `desc[2 + MAX_DIM] = [dtype, ndim,
dims...]`, the nt descriptors back to back (term 0: an absent bias or weight); the
result's descriptor is written over the first.  A failed op returns 0.  THVMLink's
`thvm_wl_nn(op, {terms}, {ints}, {reals})` and `thvm_wl_nn_op(name)` take the same
arguments as LibraryLink integer and real vectors, reading each tensor's shape and
dtype from its graph.

| op | tensors | ints | reals |
|---|---|---|---|
| `move` | x | a `UOP_RESHAPE` / `PERMUTE` / `EXPAND` / `PAD` / `SHRINK` / `FLIP`, then its dims, perm, (begin, end) per axis or axes bitmask | |
| `cast` | x | dtype | |
| `full` | | dtype, dims... | value |
| `binop` | a, b | a binary UOp | |
| `exp`, `log`, `sigmoid`, `tanh`, `relu`, `gelu`, `gelu_erf`, `erf`, `rsqrt`, `square`, `sign`, `abs` | x | | |
| `reduce` | x | `REDUCE_SUM` or `REDUCE_MAX`, keepdim, mean, axes... | |
| `where` | cond, x, y | | |
| `maximum` | a, b | [1 for the minimum] | |
| `softmax` | x | axis, [1 for log_softmax] | |
| `layernorm` | x | axes... | eps |
| `batchnorm` | x, weight, bias, mean, invstd | axes... (none: axis 1) | |
| `dot` | x, w | [1 + the dtype to sum in, or 0 for the operands' own] | |
| `linear` | x, w[, b] | | |
| `arange` | | dtype | start, stop, step |
| `tri` | x | diagonal, [1 for tril] | |
| `sparse_categorical_crossentropy` | logits, int labels | axis | |
| `scaled_dot_product_attention` | q, k, v, an additive or bool mask | causal | |
| `pool`, `max_pool2d` | x | kernel[nk], stride[nk], dilation[nk] | |
| `conv2d` | x, w, b | groups, stride[n], dilation[n], (begin, end)[n] of padding, a negative side shrinking | |
| `conv_transpose2d` | x, w (C_in, C_out / groups, *kernel), b | the same, then output_padding[n] | |
| `pow` | base, exponent | | |

n is rank(w) - 2, the spatial axes; a negative axis counts from the end.

A host other than Python (an FFI such as WolframKernel's) needs three more
pieces, all in the same library:

- **Lifetime.** A term is a heap word that a collection moves.  The host
  holds a pin handle instead: `py_pin_set(id, term)` roots the term under an id
  the host picks, `py_pin_get(id)` reads its current term (read it right before
  an op, then pin the result), `py_pin_drop(id)` releases it.  Collections run
  only in `py_gc_collect(roots, n)`, which the host calls after a realize when
  `py_gc_pending()` is nonzero; with every live term pinned, `n` is 0.
- **Buffers in.** `py_ten_external(dtype, ndim, dims, data, nbytes, release,
  handle)` makes a CPU tensor over the host's bytes without a copy; the
  buffer's last release calls `release(handle)`.
- **Buffers out.** `py_ten_data(t, &offset, strides)` gives a CPU tensor's
  buffer, its view's element offset and its strides (in elements, 0
  broadcasts); the pointer stays valid while the tensor is pinned.

Tests: tests/test_nn_ops.c and tests/test_nn_conv.c (values against host loops),
py/tests/test_flat_abi.py (the host-facing exports through ctypes).
