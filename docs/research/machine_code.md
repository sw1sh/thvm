# Machine code: the rendered index arithmetic checked against C

Stage 6 of [formal_kernels.md](formal_kernels.md). Stage 2
([certificate_replay.md](certificate_replay.md)) proved that each address
the index simplifier leaves has the exact integer value of the address the
program asked for. What runs is not that node but its text: the C, CUDA or
Metal expression `src/codegen/render_uop.c` prints, which a compiler then
evaluates by C's rules, in fixed-width types where signed overflow is
undefined. This stage validates the translation from node to text, for
every address of the kernels thvm compiles, in three pieces:

- `tests/atp/probe_index_render.c` realizes sixteen programs and writes
  every address of every kernel as its node table and as the text each of
  the three renderers prints for it.
- `tests/atp/machine_code/IndexRender.wl` parses each text back, checks it
  is the node (faithful) and that C evaluates it exactly at every point of
  the loop box (exact).
- `src/codegen/render_uop.c` computes an index node in 64 bits when its
  bounds leave int32, as tinygrad's `select_dtype` does
  (`uop/ops.py:1655-1659`). The check found the renderer printing every
  index node as `int`, which overflowed.

## The claim

For an address node `n` whose ranges `r` run over `[0, extent_r)`, and its
rendered text `s`: if `s` is faithful to `n` and exact, then at every point
of the loop box C evaluates `s` without undefined or implementation-defined
behavior, and the result is `uopValue[n]`, the value Stage 2's semantics
gives the node. The steps, by induction over the tree of `s`:

- Faithful: with its casts erased, `s` parses to the node's tree, so each
  operation of `s` is the node's operation on the corresponding operands.
  A guarded division `(b == 0 ? 0 : a / b)` counts as the division.
- Every subexpression gets an interval from the loop extents by the bound
  rules of `tests/atp/uop_rules/IndexRules.wl` (`th.b.add`, `th.b.mul`,
  `th.b.div`, `th.b.mod`, ..., proved in stage 1), and a C type: `uint` for
  a loop variable, the cast's type, a decimal literal's type (int, long or
  long long by value), and for an operation the type of the integer
  promotions and usual arithmetic conversions (C11 6.3.1.1, 6.3.1.8).
- Exact: each conversion's target type holds the operand's interval, so the
  value is kept (6.3.1.3p1); each operation's exact result lies in the
  range of the type it is computed in, so no signed overflow (6.5p5) and no
  unsigned wrap; no divisor's interval holds 0; a shift count lies in
  `[0, width)` (6.5.7p3); `&`, `|` and `^` join values in `[0, 1]`.
- Then each operation computes the exact result: `/` truncates (6.5.5p6),
  which is Stage 2's `cQuotient`; `%` is `cRemainder`; `<` gives 0 or 1
  (6.5.8p6); `&` on conditions is the product; `?:` is IWHERE (6.5.15).

C's `long` is taken as 64 bits (LP64, as on Linux and macOS) and Metal's
`long` is 64 bits. CUDA C follows C here.

## Results

The probe's programs are Stage 2's twelve (five conv2d configurations,
conv_transpose2d, max_pool2d, a matmul of transposed operands, softmax,
layernorm, tri, a movement chain), a 96x80x64 matmul, and three windows of
4096 elements of a 4096-element tensor expanded to `(2^19 + 1) x 4096` and
flattened: at the start, ending at `2^31 - 1`, and across `2^31`. That is
21 kernels with 33 distinct addresses of 273 operations.

| Renderer | Faithful | Exact | 64-bit operations |
| --- | --- | --- | --- |
| before (`int` everywhere) | 33 of 33 | 32 of 33 | 0 |
| after (`select_dtype`) | 33 of 33 | 33 of 33 | 2 |

The same in C, CUDA and Metal. The address that failed is the window
across `2^31`:

```
(((((int)(a0) * (int)(4)) + (int)(a1)) + (int)(2147481600)) % (int)(4096))
```

whose sum reaches `2^31 + 2047`: signed overflow, which on the CPU wrapped
to a negative index and loaded before the buffer of a 4096-element input.
It now renders as

```
(((long long)((((int)(a0) * (int)(4)) + (int)(a1))) + (long long)(2147481600)) % (long long)(4096))
```

with the `int` subtree, which stays below `2^12`, converted once. `tests/test_index_wide.c` checks the
rendering per target and the three windows' values on the CPU.

To show the faithfulness check rejects wrong texts, every C text is mutated
twice (a constant one larger, a `+` turned into `-`): all 64 mutants are
found unfaithful.

## How the probe sees every kernel

The probe reads each kernel's root after the realize. The kernel GC strips
the lift of a kernel whose output died, an intermediate, so the probe
rebuilds the root the kernel fired from what the strip keeps: its
materialize-time root and the log of opts its fire applied
(`kernel_apply_opt`). On the 16 kernels whose lift survives, the rebuilt
root prints the same addresses as the fired one. An OPT node (an upcast or
unroll axis after a split, `outer*k + OPT(inner)`) is its target, as the
renderers print it.

The renderer's widening needs bounds through OPT, so `uop_int_bounds`
(`src/uop/index_simplify.c`) now bounds an OPT by its target. The
simplifier shares those bounds and folds more in kernels with opts: Stage
2's certificate grows from 149 to 176 distinct rewrites, all proved
([certificate_replay.md](certificate_replay.md)).

Two probe bugs surfaced on the way. Both probes passed conv_transpose2d a
padding of two values where it reads a (begin, end) pair per spatial axis,
so two values came from the stack; about half the runs then asked for a
16 GB buffer. And the Stage 2 certificate wrote an OPT as an unbounded leaf,
which left the new bound-based rewrites through it unprovable by
enumeration.

## What is trusted

The checker itself: its parser, the C typing rules it encodes and its
interval evaluator, which follows the stage 1 bound rules but is not
extracted from them. The mutants and the overflow it found are evidence,
not proof. The claim that the probe's texts are what a kernel's source
contains (both come from `rmu_emit_term`). The C compiler, which must
implement C11's integer semantics; `ptxas` and Metal's compiler likewise.

## Limits

- Addresses only. Values, loads and stores, reductions and the loop
  structure itself (each range's bounds, the mapping of GPU threads to
  ranges) are not checked. The kernel-level theorem needs them.
- Index constants, extents and slice offsets are exact past int32: the
  index builders (`src/schedule/indexing.c`,
  `src/schedule/rangeify_unified.c`) compute in 64 bits and build each
  constant with `uop_index_const`, an int64 CONST past int32, and a
  symbolic dimension is marked by the top `2^28` values of the extent
  (`KVAR_BASE`), not by bit 31. A lazy graph past `2^31` elements indexes
  exactly, and so does a realized buffer: a view's strides and offset are
  `i64` (`View`, `src/thvm.h`). The Metal strided gather and the tiled
  convolution take `int` strides, so they decline a view past int32 and the
  general path runs it. Dims are `u32`: a shape of `2^32 - 2^28` elements or
  more is refused where it is built (`nn_call`, THVMLink, py) instead of
  wrapping.
- An address with an unknown bound (a symbolic shape's variable, a loaded
  value, a tree deeper than the 64 levels `uop_int_bounds` walks) keeps
  `int`; tinygrad widens on the variable's declared range.
- The CUDA prologue computes the thread index in `uint`
  (`blockIdx.x * blockDim.x + threadIdx.x`), which wraps past `2^32`
  threads.
- The checker runs per compilation, on the extents of that compilation;
  symbolic extents need the bound rules as hypotheses.
- TypeTheory's machine libraries, which match compiled arm64 and x86-64
  code, are not yet connected: the step from C text to instructions is the
  compiler's.

## Reproducing

```bash
make bin/test_index_wide && bin/test_index_wide
make bin/probe_index_render
bin/probe_index_render probe.wl
wolframscript -f tests/atp/machine_code/index_render.wls probe.wl
```

The checker prints, per target, the addresses, operations, 64-bit
operations, faithful and exact counts, then every address that is not both,
and the mutants rejected; it exits 1 unless every address is faithful and
exact and every mutant is rejected. It takes seconds; run it
memory-capped.
