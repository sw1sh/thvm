# Kernel values: thvm kernels proved to compute their programs

Stage 2 of [formal_kernels.md](formal_kernels.md), after
[certificate_replay.md](certificate_replay.md) proved each rewrite of an
address. Here the claim is about a whole program: for every input, the
kernels thvm made for it, run one after another, leave the tensor program's
value in the output buffer. A kernel is the UOp graph (DAG) thvm lifts it to
(`TKernelStoreRoot`, a STORE over loads, reductions and arithmetic, the graph
the CPU walker interprets and the renderers print). The program's value is
the Wolfram Language's: the same expression evaluated on arrays of symbols.
The TypeTheory kernel (the WolframInstitute/TypeTheory paclet) checks every
proof.

Thirty-seven programs are proved, 51 kernels and 207 output elements: sums,
matrix products, a shifted sum, a row of a matrix, a flip, a pad, a broadcast
sum, relu, maxima along either axis, a 2 x 2 max pool, quotients, means, `Exp`,
`Log`, sigmoid, the hyperbolic tangent, row norms, and programs of several
kernels, among them a two-layer network, layer normalization (three kernels),
softmax (three) and an attention layer (five). At every output element
TypeTheory proves the program's value for every content of the input buffers,
and every access is in bounds. Eleven programs with a kernel broken on purpose
(an addition made a product, a load one element on, the store one element on, a
sum dropped, two kernels in the wrong order, a comparison turned round, a loop
one short, a quotient turned round, the last bit of a constant changed, a
softmax whose sum leaves out the maximum) are refused.

Twenty-six more programs have one or two axes of symbolic size, which one
kernel runs at any length ([symbolic_shapes.md](../NN/symbolic_shapes.md)). Each
is proved once, for every size: see "Every size at once". Softmax over n rows
of length k and attention for n queries and k keys are among them. The whole
run takes about nine minutes.

## The semantics

`KernelValue.wl` (`tests/atp/uop_rules/`) extends
[certificate_replay.md](certificate_replay.md)'s `"uop"` type of index
expressions with `"kval"`, an inductive type of a kernel's values:

| Constructor | Value at the environment g |
| --- | --- |
| `kvalConstant[c]` | the rational number c |
| `kvalLoad[b, i]` | m[b][uopValue(g, i)], element of buffer b at the address's value |
| `kvalAdd[x, y]`, `kvalMultiply[x, y]` | x + y, x y |
| `kvalWhere[c, x, y]` | x where the index condition c is not 0, else y |
| `kvalReduce[r, n, x]` | the sum of x over the environments g with r set to 0, ..., n - 1 |
| `kvalReduceMaximum[r, n, x]` | the maximum of x over the environments g with r set to 0, ..., n - 1, and 0 where n is 0 |
| `kvalLess[x, y]` | 1 where x < y, else 0 |
| `kvalSelect[c, x, y]` | x where the value c is not 0, else y |
| `kvalApply[f, x]` | f(x), f a function from rationals to rationals |

`"kvalValue"[m, e][g]` is that value, a rational number, by recursion on e. m
gives each buffer's elements by natural-number address. A sum is
`"sumBelow"` (left to right from 0) over `"envUpdate"[g, r, v]`. A maximum
is `"maximumBelow"`, left to right from its first term. Over an empty range
it is 0 in the model, where a kernel leaves minus infinity.
`"rationalMaximum"` picks one of two numbers by TypeTheory's Boolean test of
x <= y.

A second inductive type, `"kstm"`, is the kernels themselves:

| Constructor | What it leaves in memory, from m at the environment g |
| --- | --- |
| `kstmStore[b, i, x]` | m with element uopValue(g, i) of buffer b set to x's value |
| `kstmLoop[r, n, s]` | s run with r set to 0, ..., n - 1, each run on the memory the last one left |
| `kstmThen[s, t]` | t run on the memory s leaves |

`"kstmRun"[s][m][g]` is that memory. A kernel is its store under its loops
and a schedule its kernels in the order they run, so a kernel that reads what
an earlier one wrote reads the value stored there. An address is a natural
number: a negative one would be element 0, and the run checks in the Wolfram
Language that every load and store of the proved kernels is inside its
buffer.

The values are exact fractions, and an f32 constant is the fraction its bits
hold: `x / 3` multiplies by 11184811 / 33554432, not by 1/3. The rounding of f32
arithmetic is not modeled here; [rounding.md](rounding.md) bounds it for sums
and dot products.

Division is the rationals' own: a RECIP applies `"rationalInverse"`, which is 0
at 0, where f32 gives an infinity. EXP2, LOG2 and SQRT have no exact value in
the rationals, and a kernel computes each to f32's accuracy. They apply
functions that are variables of the program, `"program"[exp2]`, and the theorem
holds for every such function: the kernels apply `exp2` to the arguments the
program does and combine its values as the program does. A kernel that relied on
a law of `exp2`, such as exp2(x + y) = exp2(x) exp2(y), would be refused.

## Translating a kernel

`KernelValueTerm` turns a STORE, as `TTermExpr` reads it from the heap,
into an address (a `"uop"` term) and a value (a `"kval"` term):

- RANGE, CONST and the integer operations are the `"uop"` terms of the
  replay; INDEX_E is a load from the buffer whose BUFFER node carries the
  slot.
- ADD and MUL are `kvalAdd` and `kvalMultiply`, NEG a product with -1, an
  f32 CONST the fraction it holds, RECIP, EXP2, LOG2 and SQRT `kvalApply`, and
  CMPLT `kvalLess`. IWHERE in a value is `kvalWhere` on an index condition (a
  pad) and `kvalSelect` on a condition that reads a buffer (a relu).
- OPT, a scheduling mark (UNROLL, UPCAST, a tensor core), is its operand.
  INVALID is 0, as the CPU walker evaluates it
  (`src/backend/cpu/uop_walk.c`): a padded load is an IWHERE whose
  condition guards both the address and the value.
- A REDUCE sums (SUM) or takes the maximum (MAX) over the RANGEs in its
  slots, where the runtime keeps the ranges a kernel's reduction loops
  (`uop_reduce_ranges` in `src/uop/reduce.c`); a split axis has both halves
  there. A REDUCE without a RANGE in every slot is refused.

The kernel's loop variables are the RANGEs no REDUCE folds.

## The theorem and its proof

A program is a `"kstm"`, declared as the definition `"program"`. Its buffers
are the arguments and then the output of each kernel. For each element k of
the output buffer, `KernelValueProve` proves

    ForAll[{f, m}, "kstmRun"["program"[f]][m][zeros][output][k] == spec[[k + 1]]]

f being the unknown functions the program applies, if any. `Change` restates
the left side as the number it computes to, with the loops run, the sums
unrolled, every condition decided and every address a literal (the TypeTheory
kernel checks that the two are equal by computation), and
`Ring` proves that polynomial in the reads m[b][j] equal to the spec's. Every
finished proof is then declared a theorem, which the kernel checks again. An
element that no kernel wrote would still be m[output][k], and no spec entry
is a read of the output buffer, so the theorems also say that the kernels
write the whole output.

The spec is the program's value on symbolic arrays: element j of argument
b's storage is the read m[b][j] (a kernel over a view, a transpose or a row,
folds the view's offset and strides into its addresses). A kernel's input
slot is the output of the kernel that made it, else the argument whose
storage it shares (`TTensorViewDebug`'s producer and buffer ids). A constant of
the program that is no integer is the f32 nearest it, and `Exp[x]` is
`exp2` of x times the f32 nearest Log2[E], which is how thvm lowers them
(`Log[x]` is the f32 nearest Log[2] times `log2` of x).

Where the value is a polynomial in the reads, two such polynomials equal for
every rational m are equal as polynomials, so the kernels compute the program's
exact value over the real numbers too. With a function, a maximum or a select
it is no polynomial, and the theorem is about rational inputs and functions.

A function's value, a maximum or a select is an atom to `Ring`. So the proof
first rewrites the polynomials inside each to one form, sums of products in the
Wolfram Language's order (`Have`, by `Ring`, then `Rewrite`), the inner ones
first. An unrolled MAX REDUCE computes a maximum of maxima, and the kernel may
read the terms in another order than the spec lists them. A maximum's terms are
taken left to right by `"rationalMaximumAssociativity"`, then sorted by
exchanges of neighbors (`"rationalMaximumExchange"`). Both are proved for all
rationals from the order's transitivity, totality and antisymmetry.

## The programs

`KernelValueCases.wl` schedules each program with THVMLink on the CPU and
fires its kernels, checks how many there are and that their data equals the
program's value on the inputs' numbers, applies the case's kernel opts, and
proves the kernels. The graphs are read after the kernels fired, so with the
opts thvm applies to a kernel on its first dispatch (`src/codegen/hand_opts.c`).
A realize would free the graph of a kernel whose output nothing keeps, as an
intermediate's; the cases evaluate the scheduled term instead
(`TWnf[TMaterialize[...]]`), which fires the same kernels and frees none.

| Program | Inputs | Loops of each kernel | Elements |
| --- | --- | --- | --- |
| `2 x + 1` | 2 x 3 | LOOP 6 | 6 |
| `Total[x]` | 4 x 8 | LOOP 8, REDUCE 4 | 8 |
| `Total[x, {2}]` | 4 x 8 | LOOP 4, REDUCE 1, UNROLL 8 | 4 |
| `Total[x, {2}]` | 2 x 48 | LOOP 2, REDUCE 48 | 2 |
| `Total[x, {2}]`, then UNROLL by 4 | 2 x 48 | LOOP 2, REDUCE 12, UNROLL 4 | 2 |
| `Total[Transpose[x]]` | 8 x 4 | LOOP 8, REDUCE 1, UNROLL 4 | 8 |
| `Total[x x, 2]` | 2 x 3 | REDUCE 1, UNROLL 6 | 1 |
| `Dot[x, y]` | 4 x 6, 6 x 2 | LOOP 4, LOOP 2, REDUCE 1, UNROLL 6 | 8 |
| `Dot[x, y]`, then UPCAST axis 0 by 2 | 4 x 6, 6 x 2 | LOOP 2, UPCAST 2, LOOP 2, REDUCE 1, UNROLL 6 | 8 |
| `x[[All, 1 ;; 2]] + x[[All, 2 ;; 3]]` | 2 x 4 | LOOP 2, LOOP 2 | 4 |
| `2 x[[2]]` | 3 x 4 | LOOP 1, UPCAST 4 | 4 |
| `TUOpFlip[x, {1}]`, spec `Reverse[x, 2]` | 2 x 3 | LOOP 2, LOOP 3 | 6 |
| `TUOpPad[x, {{1, 1}, {0, 2}}]`, spec `ArrayPad[x, {{1, 1}, {0, 2}}]` | 2 x 3 | LOOP 1, UPCAST 4, LOOP 1, UPCAST 5 | 20 |
| `x + v`, spec `(# + v) & /@ x` | 3 x 4, 4 | LOOP 3, LOOP 1, UPCAST 4 | 12 |
| `x . y . z` | 2 x 3, 3 x 2, 2 x 2 | LOOP 2, LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, LOOP 2, REDUCE 1, UNROLL 2 | 4 |
| `4 x - Total[x]`, spec `(4 # - Total[x]) & /@ x` | 4 x 3 | LOOP 3, REDUCE 1, UNROLL 4; LOOP 4, LOOP 3 | 12 |
| `Transpose[h] . h`, h = `x . y` realized | 2 x 3, 3 x 2 | LOOP 2, LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, LOOP 2, REDUCE 1, UNROLL 2 | 4 |
| `TReLU[x]`, spec `Ramp` | 2 x 3 | LOOP 1, UPCAST 6 | 6 |
| `TReLU[x . y]` | 2 x 3, 3 x 2 | LOOP 2, LOOP 2, REDUCE 1, UNROLL 3; LOOP 1, UPCAST 4 | 4 |
| `TUOpReduce[x, 1, "MAX"]`, spec `Max /@ x` | 3 x 8 | LOOP 3, REDUCE 1, UNROLL 8 | 3 |
| `TUOpReduce[x, 0, "MAX"]`, spec `Max /@ Transpose[x]` | 4 x 8 | LOOP 8, REDUCE 4 | 8 |
| `TUOpReduce[x, 1, "MAX"]` | 2 x 40 | LOOP 2, REDUCE 10, UNROLL 4 | 2 |
| `TUOpReduce[TUOpFlip[x, {1}], 1, "MAX"]`, spec `Max /@ x` | 2 x 4 | LOOP 2, REDUCE 1, UNROLL 4 | 2 |
| `TMaxPool2d[x, 2]`, spec the maxima of the 2 x 2 blocks | 1 x 4 x 4 | LOOP 2, LOOP 2, REDUCE 1, UNROLL 2, REDUCE 1, UNROLL 2 | 4 |
| `TReLU[x . w1] . w2` | 2 x 2, 2 x 3, 3 x 1 | LOOP 2, LOOP 3, REDUCE 1, UNROLL 2; LOOP 1, UPCAST 2, REDUCE 1, UNROLL 3 | 2 |
| `x / y` | 2 x 3, 2 x 3 | LOOP 6 | 6 |
| `x / 3` | 2 x 3 | LOOP 6 | 6 |
| `Total[x, {2}] / 4` | 3 x 4 | LOOP 3, REDUCE 1, UNROLL 4 | 3 |
| each row over its sum | 2 x 3 | LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, LOOP 3 | 6 |
| `Exp[x]` | 2 x 3 | LOOP 6 | 6 |
| `Log[x]` | 2 x 3 | LOOP 6 | 6 |
| `TSigmoid[x]`, spec `1 / (1 + Exp[-x])` | 2 x 3 | LOOP 6 | 6 |
| `TTanh[x]`, spec `2 / (1 + Exp[-2 x]) - 1` | 2 x 3 | LOOP 6 | 6 |
| `Sqrt[Total[x^2, {2}]]` | 2 x 3 | LOOP 2, REDUCE 1, UNROLL 3 | 2 |
| layer normalization: each row less its mean, over the root of its variance plus 0.00001 | 2 x 3 | LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, LOOP 3 | 6 |
| `TSoftmax[x]`, spec e / Total[e] of each row, e = `Exp[row - Max[row]]` | 2 x 3 | LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, REDUCE 1, UNROLL 3; LOOP 2, LOOP 3 | 6 |
| `TSoftmax[q . Transpose[k] / 2] . v` | 2 x 4, 2 x 4, 2 x 2 | LOOP 2, LOOP 2, REDUCE 1, UNROLL 4; LOOP 2, REDUCE 1, UNROLL 2; LOOP 2, REDUCE 1, UNROLL 2; LOOP 2, LOOP 2; LOOP 2, LOOP 2, REDUCE 1, UNROLL 2 | 4 |

The loops are thvm's plan for the kernel (`TKernelOpts`), LOOP over the output
and REDUCE in a sum; UPCAST and UNROLL are the inner halves of a split,
written out. Most sums are unrolled whole (REDUCE 1). The column sums and the
48-element row sums keep a plain loop, and the UNROLL case proves a sum split
into a loop and an unrolled part.

## Every size at once

A tensor axis marked with `TSymbolicAxis` becomes a RANGE whose extent is a
variable's id. `KernelValueSizes.wl` reads the program as a function of its
sizes, one or two natural numbers: `"program"[n, k]` is a `"kstm"` with n and
k in the place of the extents. The theorem depends on where the sizes are. A
loop over n, with rows of a fixed width w, gives one theorem per column j:

    ForAll[{m, n, i}, i < n \[Implies]
      "kstmRun"["program"[n]][m][zeros][output][i w + j] == spec]

A sum over n, with `"sumBelow"[n, f]` in the spec:

    ForAll[{m, n}, "kstmRun"["program"[n]][m][zeros][output][j] == spec]

A loop over k inside a loop over n makes the column a variable too, so one
theorem covers the whole output. Rows are as far apart as the sizes' upper
bound, 16, which the buffers are sized at:

    ForAll[{m, n, k, i, j}, k <= 16 \[Implies] i < n \[Implies] j < k \[Implies]
      "kstmRun"["program"[n, k]][m][zeros][output][16 i + j] == spec]

A loop of n turns does not compute, so these need an induction, done once for
all kernels in `"runBelowElement"`:

- turn i leaves the value in the element, whatever memory it starts from, as
  long as the buffers the kernel reads are unchanged;
- no other turn writes that element: i w + j and v w + k with j and k below w
  are the same only when i is v (`"rowApart"`);
- no turn writes another buffer: `"kstmFrame"`, by induction on statements;
- then the loop leaves the value there, by induction on n.

With two loops, turn i of the outer one is itself a loop, and the same lemma
shows that it leaves the value. Another turn's inner loop never comes to the
element, since its columns are below k and k is at most the distance between
rows (`"runBelowFrameWithin"`). Without the hypothesis k <= 16 the theorem is
false: rows would overlap.

A sum over a size is compared term by term (`"sumBelowCongruence"`), and so is
a maximum (`"maximumBelowCongruence"`): the two sides take the same terms in the
same order, so neither proof needs a law of maxima. Where a
program has several kernels that loop over the same size, each has its theorem
for the value its own graph gives, and the last kernel's reads of an earlier
output are replaced by what that kernel's theorem says is stored there. In a
sum or a maximum over k, that theorem is used at every column below k.

| Program | Inputs | Loops of each kernel | Theorems |
| --- | --- | --- | --- |
| `2 x + 1` | n x 4 | LOOP n, LOOP 1, UPCAST 4 | 4 |
| `Total[x, {2}]` | n x 4 | LOOP n, REDUCE 1, UNROLL 4 | 1 |
| `Dot[x, y]` | n x 4, 4 x 3 | LOOP n, LOOP 3, REDUCE 1, UNROLL 4 | 3 |
| `TReLU[x]`, spec `Ramp` | n x 4 | LOOP n, LOOP 1, UPCAST 4 | 4 |
| `TReLU[x . w1] . w2` | n x 2, 2 x 3, 3 x 2 | LOOP n, LOOP 3, REDUCE 1, UNROLL 2; LOOP n, LOOP 1, UPCAST 3; LOOP n, LOOP 2, REDUCE 1, UNROLL 3 | 2 |
| `Total[x]` | n x 4 | LOOP 1, UPCAST 4, REDUCE n | 4 |
| `Dot[x, y]` | 2 x n, n x 3 | LOOP 2, LOOP 3, REDUCE n | 6 |
| `Total[x, {2}]` | n x k | LOOP n, REDUCE k | 1 |
| `Total[x]` | n x k | LOOP k, REDUCE n | 1 |
| `Total[x, 2]` | n x k | REDUCE n, REDUCE k | 1 |
| `Dot[x, y]` | n x k, k x 3 | LOOP n, LOOP 3, REDUCE k | 3 |
| `2 x + 1` | n x k | LOOP n, LOOP k | 1 |
| `TReLU[x]`, spec `Ramp` | n x k | LOOP n, LOOP k | 1 |
| `2 Transpose[x]` | n x k | LOOP k, LOOP n | 1 |
| `x + v`, spec `(# + v) & /@ x` | n x k, k | LOOP n, LOOP k | 1 |
| `Dot[x, y]` | n x 4, 4 x k | LOOP n, LOOP k, REDUCE 1, UNROLL 4 | 1 |
| `x . Transpose[x]` | n x 4 | LOOP n, LOOP n, REDUCE 1, UNROLL 4 | 1 |
| `TReLU[x . w1] . w2` | n x k, k x 3, 3 x 2 | LOOP n, LOOP 3, REDUCE k; LOOP n, LOOP 1, UPCAST 3; LOOP n, LOOP 2, REDUCE 1, UNROLL 3 | 2 |
| `TReLU[x . w1] . w2` | n x 2, 2 x k, k x 2 | LOOP n, LOOP k, REDUCE 1, UNROLL 2; LOOP n, LOOP k; LOOP n, LOOP 2, REDUCE k | 2 |
| `TSigmoid[x]` | n x k | LOOP n, LOOP k | 1 |
| each row over its sum | n x k | LOOP n, REDUCE k; LOOP n, LOOP k | 1 |
| `TSoftmax[x]` | n x 4 | LOOP n, REDUCE 1, UNROLL 4; LOOP n, REDUCE 1, UNROLL 4; LOOP n, LOOP 1, UPCAST 4 | 4 |
| `TSoftmax[q . Transpose[k] / 2] . v` | n x 4, 2 x 4, 2 x 2 | LOOP n, LOOP 2, REDUCE 1, UNROLL 4; LOOP n, REDUCE 1, UNROLL 2; LOOP n, REDUCE 1, UNROLL 2; LOOP n, LOOP 2; LOOP n, LOOP 2, REDUCE 1, UNROLL 2 | 2 |
| `TUOpReduce[x, 1, "MAX"]`, spec `Max /@ x` | n x k | LOOP n, REDUCE k | 1 |
| `TSoftmax[x]` | n x k | LOOP n, REDUCE k; LOOP n, REDUCE k; LOOP n, LOOP k | 1 |
| `TSoftmax[q . Transpose[k] / 2] . v` | n x 4, k x 4, k x 2 | LOOP n, LOOP k, REDUCE 1, UNROLL 4; LOOP n, REDUCE k; LOOP n, REDUCE k; LOOP n, LOOP k; LOOP n, LOOP 2, REDUCE k | 2 |

The program's value as a formula in the sizes is written by hand for each
case. It is compared with the Wolfram Language's value of the program on
symbolic arrays, every size being 1, 2 or 3, before anything is proved. Fourteen
programs with a kernel broken on purpose are refused, each at a false
equation, among them a sum over the wrong size, a softmax whose maximum runs
over the number of rows in place of their length, a transpose that exchanges
nothing, a vector added by rows in place of columns, and a sum that runs to
the size's upper bound whatever the size, a mistake a backend makes when it
does not pass the size to the kernel.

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
to the program's buffers, and the Wolfram Language's evaluation of the spec.
That every access is inside its buffer is checked in the Wolfram Language,
not proved; for a symbolic size at its upper bound, which the buffers are
sized at. Each buffer is its own memory in the model: that the memory
planner never puts two buffers in use at once in the same bytes is not part
of the theorem. That the rendered C, Metal or CUDA code
computes the DAG's value is not part of the theorem: the kernel's data is
compared with the program's value on one input, and stage 6 checks the
rendered addresses ([machine_code.md](machine_code.md)).

## Limits

- The values are exact, with +, *, division, maximum, comparison and unknown
  functions of one argument. Casts, POW and SIN have no `"kval"` term, and a
  PROD REDUCE is not translated. An infinite constant is no rational number, so
  a kernel with one, such as the minus infinity of a causal mask, is refused.
- Two constants are not combined: a kernel that multiplies by 0.25 where the
  program divides by 2 twice would be refused.
- Division by zero is 0 in the theorem and an infinity in f32, so at an input
  where a denominator is 0 the theorem says nothing about the kernel.
- The proofs at fixed shapes hold for those shapes, element by element. A
  program proved for every size has one or two symbolic sizes. Its kernels
  all loop over the same size outermost, with the other size as the loop
  directly inside or as a sum; or it is a single kernel that only sums over
  its sizes. A loop of fixed length around a size's, a condition on a size's
  index (a pad, a causal mask) and a sum over the rows an earlier kernel stored
  are refused.
- A read of an intermediate buffer is expanded to the polynomial stored
  there, so a chain of kernels that each read an element many times grows
  as the product of those counts.
- The reductions are small enough that thvm does not split them across
  kernels (`src/schedule/split_reduceop.c` splits from 32,768 elements).

## Reproducing

```bash
make wl                                          # the THVMLink library of this checkout
cd tests/atp/uop_rules
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls kernels
```

The run prints, for each program, its kernels, the elements proved, the
bounds, the TypeTheory kernel's check and the data comparison, then the
programs with a broken kernel and how many of their elements are still
proved, and after them the same for the programs of symbolic size. It fails
unless every program is proved and every broken one refused; a broken one that
stops before its proofs does not count as refused. Run it memory-capped.
