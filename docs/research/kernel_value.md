# Kernel values: thvm kernels proved to compute their programs

Stage 2 of [formal_kernels.md](formal_kernels.md), after
[certificate_replay.md](certificate_replay.md) proved each rewrite of an
address. Here the claim is about a whole kernel: for every input, the kernel
writes the tensor program's value, element by element. The kernel is the
UOp graph (DAG) thvm lifts it to (`TKernelStoreRoot`, a STORE over loads,
reductions and arithmetic, the graph the CPU walker interprets and the
renderers print). The program's value is the Wolfram Language's: the same
expression evaluated on arrays of symbols. The TypeTheory kernel (the
WolframInstitute/TypeTheory paclet) checks every proof.

On twelve programs (sums along either axis and of a transpose, a sum of
squares, a matrix product before and after an UPCAST, a shifted sum, a row
of a matrix, a flip, a pad and a broadcast sum) the kernels have 97 loop
points. At each, TypeTheory proves that the store's address is the point's
output element and that the stored value is the program's element there,
for every content of the input buffers; every output element is written
once and every load is in bounds. Three kernels broken on purpose (an
addition made a product, a load one element on, the store one element on)
are refused. The run takes about a minute on two cores.

## The semantics

`KernelValue.wl` (`tests/atp/uop_rules/`) extends
[certificate_replay.md](certificate_replay.md)'s `"uop"` type of index
expressions with `"kval"`, an inductive type of a kernel's values:

| Constructor | Value at the environment g |
| --- | --- |
| `kvalConstant[c]` | the integer c |
| `kvalLoad[b, i]` | m[b][uopValue(g, i)], element of buffer b at the address's value |
| `kvalAdd[x, y]`, `kvalMultiply[x, y]` | x + y, x y |
| `kvalWhere[c, x, y]` | x where the index condition c is not 0, else y |
| `kvalReduce[r, n, x]` | the sum of x over the environments g with r set to 0, ..., n - 1 |

`"kvalValue"[m, e][g]` is that value, an integer, by recursion on e. m
gives each buffer's elements by natural-number address (buffer 0 is the
output, buffer s + 1 the kernel's input slot s), so a negative address would
read element 0; the run checks in the Wolfram Language that no load of the
proved kernels leaves its buffer. A sum is `"sumBelow"` (left to right from
0) over `"envUpdate"[g, r, v]`.

The values are exact integers. The rounding of f32 arithmetic is not
modeled here; [rounding.md](rounding.md) bounds it for sums and dot
products.

## Translating a kernel

`KernelValueTerm` turns a STORE, as `TTermExpr` reads it from the heap,
into an address (a `"uop"` term) and a value (a `"kval"` term):

- RANGE, CONST and the integer operations are the `"uop"` terms of the
  replay; INDEX_E is a load from the buffer whose BUFFER node carries the
  slot.
- ADD and MUL are `kvalAdd` and `kvalMultiply`, NEG a product with -1, an
  integer-valued f32 CONST its integer, and IWHERE in a value `kvalWhere`.
- OPT, a scheduling mark (UNROLL, UPCAST, a tensor core), is its operand.
  INVALID is 0, as the CPU walker evaluates it
  (`src/backend/cpu/uop_walk.c`): a padded load is an IWHERE whose
  condition guards both the address and the value.
- A REDUCE (SUM) sums over the axes it names and the inner halves of the
  split reduce axes it folds, the walker's rule (`uwalk_split_axes_init`):
  a RANGE under an UNROLL or UPCAST OPT in a REDUCE's body that the store
  address does not use belongs to the REDUCE that adds it to one of its own
  axes, else to the innermost REDUCE holding it.

The kernel's loop variables are the RANGEs no REDUCE sums.

## The theorem and its proof

At each point of the loops, an environment g giving each loop variable a
value below its extent, `KernelValueProve` proves two statements:

    "uopValue"[g, address] == k                                       (Decide)
    ForAll[m, "kvalValue"[m, value][g] == spec[[k + 1]]]       (Change, Ring)

The first computes: the store writes output element k. For the second,
`Change` restates the left side as the integer it computes to, with the
sums unrolled, every condition decided and every address a literal (the
kernel checks that the two are equal by computation), and `Ring` proves
that polynomial in the reads m[b][j] equal to the spec's. Every finished
proof is then declared a theorem of one environment, which the kernel
checks again. Outside TypeTheory, the run checks that the points' elements
k are 0, 1, ..., N - 1, each once, and that every load's address is inside
its buffer.

The spec is the program's value on symbolic arrays: element j of an input's
storage is the read m[b][j] of the kernel buffer that shares that storage
(`TTensorViewDebug`'s buffer id; a kernel over a view, a transpose or a
row, folds the view's offset and strides into its addresses). The value is
a polynomial with integer coefficients in the reads. Two such polynomials
equal for every integer m are equal as polynomials, so the kernel computes
the program's exact value over any commutative ring, the real numbers
included.

## The kernels

`KernelValueCases.wl` realizes each program with THVMLink on the CPU,
checks that it made one kernel and that the kernel's data equals the
program's value on the inputs' numbers, applies the case's kernel opts,
and proves the kernel:

| Program | Inputs | Points |
| --- | --- | --- |
| `2 x + 1` | 2 x 3 | 6 |
| `Total[x]` | 4 x 8 | 8 |
| `Total[x, {2}]` | 4 x 8 | 4 |
| `Total[Transpose[x]]` | 8 x 4 | 8 |
| `Total[x x, 2]` | 2 x 3 | 1 |
| `Dot[x, y]` | 4 x 6, 6 x 2 | 8 |
| `Dot[x, y]`, then UPCAST axis 0 by 2 | 4 x 6, 6 x 2 | 8 |
| `x[[All, 1 ;; 2]] + x[[All, 2 ;; 3]]` | 2 x 4 | 4 |
| `2 x[[2]]` | 3 x 4 | 4 |
| `TUOpFlip[x, {1}]`, spec `Reverse[x, 2]` | 2 x 3 | 6 |
| `TUOpPad[x, {{1, 1}, {0, 2}}]`, spec `ArrayPad[x, {{1, 1}, {0, 2}}]` | 2 x 3 | 20 |
| `x + v`, spec `(# + v) & /@ x` | 3 x 4, 4 | 12 |

The sums' kernels split their reduce axis and unroll the inner half, so
the split-axis rule is exercised by every reduction; the UPCAST case proves
a kernel after an optimization was applied to it.

## What the proofs found

- `TTermExpr` read a REDUCE as three cells, so its axes never showed, and
  the Wolfram Language mirror of a split (`splitRule` in
  `wl/THVMLink/Kernel/Rewrite.wl`) shifted the axis count in place of the
  axis: `rewrite.wlt`'s UPCAST and LOCAL cross-checks against
  `src/uop/apply_opt_dag.c` failed on it. `TTermExpr` now shows the axes,
  in a kernel the RANGEs the REDUCE loops, and the mirror moves them as it
  moves every other RANGE.
- `Total[t, n]` on a tensor summed axis n alone, the Wolfram Language's
  `Total[t, {n}]`; `Total[list, n]` sums levels 1 through n. The sum of
  squares kernel disagreed with `Total` of the symbolic list. The UpValues
  now take the Wolfram Language's levels.
- THVMLink's elementwise operators broadcast as tinygrad does, aligning a
  vector with the last axis, where the Wolfram Language threads it over the
  first; for a square matrix plus a vector the two disagree. The broadcast
  case states tinygrad's rule as its spec.

## What is trusted

The TypeTheory kernel checks every proof term. Outside it are the
declarations of `"kval"` and `"kvalValue"` as the meaning of a kernel, the
translation `KernelValueTerm` (OPT as its operand, INVALID as 0, the REDUCE
rule above), the heap readback of `TTermExpr`, the mapping of kernel slots
to input storage, and the Wolfram Language's evaluation of the spec.
Coverage of the output and the bounds of the loads are checked in the
Wolfram Language, not proved. That the rendered C, Metal or CUDA code
computes the DAG's value is not part of the theorem: the kernel's data is
compared with the program's value on one input, and stage 6 checks the
rendered addresses ([machine_code.md](machine_code.md)).

## Limits

- The values are exact integers with + and *. Division, `exp2`, maximum,
  comparisons on values and casts have no `"kval"` constructor, and a MAX
  REDUCE is not translated.
- The proofs hold for one compilation's shapes, point by point. Symbolic
  shapes need the statement over all points at once and the spec as a
  function of the point.
- A program must make one kernel. A schedule of several needs the
  intermediate buffers' values composed from kernel to kernel.
- The reductions are small enough that thvm does not split them across
  kernels (`src/schedule/split_reduceop.c` splits from 32,768 elements).

## Reproducing

```bash
make wl                                          # the THVMLink library of this checkout
cd tests/atp/uop_rules
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls kernels
```

The run prints, for each program, the points and the addresses and values
proved, coverage, bounds, the kernel's check and the data comparison, then
the three broken kernels, and fails unless every kernel is proved and every
broken one refused. Run it memory-capped.
