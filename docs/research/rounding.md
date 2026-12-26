# Rounding: small float formats and f32 sums, proved and swept

Stage 3 of [formal_kernels.md](formal_kernels.md). Kernels store BF16, FP16
and FP8 (E4M3, E5M2), and NVFP4 stores E2M1 elements with E4M3 block
scales. A theorem about such a kernel reads "equal within a proved error
bound", so it needs two things: the formats' rounding as mathematics, and
evidence that thvm's conversions are that rounding. Both are here:

- `tests/atp/float_rounding/SmallFloats.wl` states every format at once, for
  any mantissa width m, as TypeTheory theorems over the natural numbers: the
  values, their spacing, and the standard model, which bounds the error of
  the nearest value by 2^-(m+1) of the input in the normal range and by half
  a unit among the subnormals.
- `tests/atp/probe_float_rounding.c` holds every thvm conversion to the
  nearest value, by the same definition of the values, on every one of the
  4,278,190,080 finite f32 inputs, both signs, and on every inf and NaN; and
  every decoder on every pattern.

Together: for every finite f32 `x` in a format's normal range, thvm's
conversion `y` of `x` satisfies `|y - x| <= 2^-(m+1) |x|`, with no input
left out.

Kernels also accumulate. [Accumulation](#accumulation) proves the error of
a sum or a dot product of any length, added in any order, from the same
standard model, and checks thvm's SUM and matmul kernels against it.
[Fused dot products](#fused-dot-products) proves the error of a hardware
unit that adds several products at once, such as Vortex's.

## The formats

A format with m mantissa bits and exponent bias b has, for an exponent field
e and a mantissa field f < 2^m, the non-negative value

```
floatValue[m, 0, f]     = f                  (subnormal)
floatValue[m, k + 1, f] = (2^m + f) 2^k      (normal)
```

in units of its least subnormal, 2^(1-b-m). The sign is a separate bit, and
every conversion is symmetric in it.

| Format | m | Bias | Unit | Largest value | Relative error bound | thvm past the largest value |
| --- | --- | --- | --- | --- | --- | --- |
| BF16 | 7 | 127 | 2^-133 | 255 * 2^120 | 2^-8 | inf |
| FP16 | 10 | 15 | 2^-24 | 65504 | 2^-11 | inf |
| E4M3 | 3 | 7 | 2^-9 | 448 | 2^-4 | 448 (no inf; saturates) |
| E5M2 | 2 | 15 | 2^-16 | 57344 | 2^-3 | 57344 (saturates) |
| E2M1 | 1 | 1 | 2^-1 | 6 | 2^-2 | (no thvm conversion) |

The FP8 conversions saturate a finite input beyond the largest value, as
tinygrad's `float_to_fp8` does (`tinygrad/dtype.py:245-282`, following
NVIDIA's `cuda_fp8.hpp`); BF16 and FP16 round it to inf as IEEE 754 does.
Each format's largest value is a theorem of the library
(`floatLargestE4M3`: `floatValue[3, 15, 6] == 14 * 2^14`, that is 448 in
units of 2^-9).

## The theorems

All are proved by tactic scripts and checked by the TypeTheory kernel, for
every m, exponent and mantissa field:

| Theorem | Statement |
| --- | --- |
| `floatValueNormal` | `floatValue[m, k + 1, f] == (2^m + f) 2^k` |
| `floatGapWithin` | the next mantissa field's value is `floatGap[e]` higher: 1 for e = 0, 2^(e-1) above |
| `floatGapCarry` | from the largest mantissa field, f + 1 = 2^m, the next binade's first value is also `floatGap[e]` higher |
| `floatGapPositive` | `1 <= floatGap[e]`: the values strictly increase with the pattern |
| `floatGapNormal` | a normal value is at least 2^m times its gap |
| `floatErrorAbove` | x = n / c at or above the normal value r = (2^m + f) 2^k, at most halfway to r + 2^k: `2^m (2d) <= n`, d = n - c r |
| `floatErrorBelow` | the same below r = (2^m + f + 1) 2^k, at most halfway down to r - 2^k |
| `floatErrorBelowPower` | the same below the power of two 2^m 2^(k+1), whose gap below is half: 2^k |
| `floatNearestAbove` | x no farther from r than from r + g (squared distances) is at most halfway: `2d <= c g` |
| `floatNearestBelow` | the same toward the value below |
| `floatStandardModelAbove` | the nearest value r to x at or above it: `2^(m+1) |r - x| <= x` |
| `floatStandardModelBelow` | the same for x below r = s + 2^k, s the value below |
| `floatStandardModelBelowPower` | the same below a power of two |

The input is x = n / c in the format's units, n and c natural numbers with c
a power of two: every f32 is such a number in the units of every format
here. The proofs never enumerate values, so one proof covers BF16 and E2M1
alike; the plan expected exhaustive evaluation in the kernel, which turned
out to be needed only on the C side, where 2^32 inputs take seconds.

Among the subnormals and between the largest subnormal and the least normal
the gap is one unit (`floatGap[0] == 1`, `floatGap[1] == 1`), so
`floatNearestAbove` with g = 1 gives the absolute bound: the nearest value
is within half a unit.

## The sweep

`bin/probe_float_rounding [THREADS]` builds each format's value table from
the same definition and, for every non-negative finite f32 x in increasing
order, finds the nearest value by the midpoint of x's two neighbours, a tie
to the even pattern (all in exact double arithmetic: the values and their
midpoints are short dyadic numbers). It checks:

| Check | Inputs | Mismatches |
| --- | --- | --- |
| `f32_to_bf16`, `f32_to_fp16`, `f32_to_fp16_manual`, `f32_to_fp8e4m3`, `f32_to_fp8e5m2`, `f32_to_fp8e4m3_sat`, `f32_to_fp8e5m2_sat` on every finite f32, both signs | 4,278,190,080 each | 0 |
| the same on inf and every NaN, against each conversion's documented rule | 16,777,216 each | 0 |
| `bf16_to_f32`, `fp16_to_f32`, `fp16_to_f32_manual` on every pattern | 65,536 each | 0 |
| `fp8e4m3_to_f32`, `fp8e5m2_to_f32` on every pattern | 256 each | 0 |
| every finite pattern decoded and encoded back, each conversion | 248 to 65,280 | 0 |
| NVFP4: each E2M1 value times each finite E4M3 scale, exact in BF16 and FP16 | 1,016 each | 0 |

It takes 10 s on 16 threads. With the oracle's tie rule flipped, it reports
exactly the ties (65,280 for BF16, 252 for E4M3), so the sweep sees the
cases where conversions usually go wrong.

The round trips make the formats lossless codecs in thvm: a BF16, FP16 or
FP8 tensor widened to f32 and stored back is bit for bit the same (but -0
and the NaNs, which are not values).

## NVFP4

NVFP4 stores a block of 16 values as E2M1 elements times one E4M3 scale s.
With m = 1 the library's theorems bound each element's quantization error
by a quarter of the element for |x| >= s (the normal range of E2M1 scaled by
s) and by s/4 below it. The product of an E2M1 value and an E4M3 scale has
at most 6 significant bits and lies within both formats' range, and the
sweep checks all 1,016 products: dequantization to BF16 or FP16 adds no
error. thvm has no E2M1 conversion yet; these are the facts one would rest
on.

## Accumulation

A SUM kernel adds f32 terms and a matmul adds f32 products, each operation
rounded to the nearest f32. With m = 23, `floatStandardModelAbove` is f32's
standard model, with the unit roundoff u = 2^-24:

```
|fl(a + b) - (a + b)| <= u |a + b|        |fl(a b) - a b| <= u |a b|
```

for results in the normal range. An exact sum below the normal range is a
multiple of the least subnormal and so is itself an f32: an addition is
exact there. Overflow, and products that underflow, are outside the model.

`tests/atp/float_rounding/Accumulation.wl` proves the bound for any number
of terms from this model alone, as TypeTheory theorems over the natural
numbers. Write w = 1/u, s for the exact sum, c for the computed one and A
for the sum of the terms' magnitudes. A value is at depth d when

```
w^d |c - s| <= ((w + 1)^d - w^d) A,   that is   |c - s| <= ((1 + u)^d - 1) A
```

An exact value is at depth 0, and a rounded one at depth 1 by the standard
model itself.

| Theorem | Statement |
| --- | --- |
| `accMergeUpper`, `accMergeLower` | two values at depth d, added and rounded, give a value at depth d + 1, with the sum of their magnitudes |
| `accDeepen` | a value at depth d is at every greater depth |
| `accGammaPower` | `w (w + 1)^n <= w^(n+1) + n (w + 1)^n`, that is `(1 + u)^n - 1 <= n u / (1 - n u)` |
| `accGamma` | at depth n, `(w - n) |c - s| <= n A`: Higham's gamma(n) = n u / (1 - n u) |
| `accRunningSum` | a running sum `c[j+1] = fl(c[j] + y[j])` whose start and terms are at depth e is at depth e + n after n additions |

The merge and the deepening are the two steps of an induction on a
summation tree, so every order of the additions has the bound of its
deepest leaf. A sum of n terms is within gamma(n - 1) A, and a dot product
of n terms within gamma(n) A, since each product adds one rounding.
`accRunningSum` carries out the induction for the running sum, with e = 0
from a SUM's first term and e = 1 from a dot product's first product. The
library has no type of trees, so the induction over any other tree is
written out by hand and is not a theorem. TypeTheory's arithmetic tactics
decide inequalities of natural numbers, so a signed value is a difference
of two naturals, as TypeTheory builds the integers, and `|x| <= M` is the
pair `xa <= xb + M`, `xb <= xa + M`. The theorems are generic in w, so
`w = 2^(m+1)` gives the bound for a BF16 or FP16 accumulator too.

`bin/probe_sum_error` checks thvm's SUM and matmul kernels against these
bounds on the CPU. Its inputs are f32 with full 24-bit significands, chosen
so that every exact sum is a whole multiple of one power of two (2^-53 for
sums, 2^-70 for dot products) and fits 128 bits. The check
`(2^24 - k) |c - s| <= k A` is then integer arithmetic, with no rounding of
its own. It uses four patterns:

- mixed: random signs;
- positive: all terms positive;
- cancel: each term next to its negation, shifted by one to eight units in
  the last place;
- absorb: one large term among small ones 26 binades below it, so that the
  small ones are rounded away.

| Kernel | Shapes | Terms | Worst error, as a fraction of the bound |
| --- | --- | --- | --- |
| SUM of one row, in order | 1 x n | 2, 3, 7 | 0.705 (absorb, 7 terms) |
| SUM of one row, in 16 parts | 1 x n | 16, 100, 1000, 4096 | 0.031, 0.040, 0.025, 0.040 |
| the same, split in two | 1 x n | 65,536 and 1,048,576 | 0.00013, 0.00016 (absorb) |
| SUM along the rows, in 16 parts | 64 x 1000, 3 x 70000 | 1000 and 70,000 | 0.030, 0.00012 (absorb) |
| SUM down the columns, in order | 1000 x 64 | 1000 | 0.441 (absorb) |
| matmul | 1 x 2 x 1 to 33 x 257 x 31 | 2 to 1024 | 0.380 (positive, 2 terms) |

No output of the 72 cases exceeds its bound. The results are the same with
kernel opts off (`NOOPT=1`) and in the UOp walker instead of the JIT
(`THVM_CPU_JIT_WARMUP=1000000000`). Without BLAS (`THVM_CPU_BLAS_DISABLE=1`)
the matmuls add in another order, and stay within the bound too. Added in
order, the absorbing sums come within a factor of three of the bound: their
error grows with n, as the bound does. A float32 sum of 16 or more elements
that lie side by side is 16 partial sums ([cpu.md](../NN/cpu.md)). An element
then passes through at most ceil(n/16) + 3 rounded additions, so by the same
induction the sum is within gamma(ceil(n/16) + 3) A. The table measures
every sum against gamma(n - 1) A, and these come to a few hundredths of it.
thvm splits a reduction of 32,768 terms or more in two, as tinygrad's
`split_reduceop` does, which shortens the longest path again: their error is
below two ten-thousandths of the bound.

## Fused dot products

A tensor core adds several products in one operation. Vortex's unit, whose
RTL [rtl.md](rtl.md) proves equal to a written contract, returns `r` for
`x = c + a1 b1 + ... + an bn` with half precision factors, n = 4 at its
default size: it cuts every term at one unit g of a window that starts at
the largest exponent, adds what is left exactly, and rounds once to f32.

The term with the largest exponent is not cut, and when its factors are
normal numbers it is at least 2^24 g. `FusedDotProduct.wl` proves from this
that, with A the sum of the terms' magnitudes and u = 2^-24,

```
|r - x| <= (n + 1) u A
```

for a result in f32's normal range: n cuts of at most g each, and one
rounding of at most u A.

| Theorem | Statement |
| --- | --- |
| `fdpCut`, `fdpSize`, `fdpStart` | n cut terms change the sum by at most n g; a sum is at most A; A is at least its first term |
| `fdpError` | the bound above, and `(e n + 1) u A` when the largest term is only known to be at least 2^24 g / e |
| `fdpLanes`, `fdpLaneError` | `(e n + 1 + v) u A` when each term is itself a rounded value, off by at most v u of its magnitude: 8-bit factors, below |
| `fdpMerge` | one operation on a computed accumulator: `(1 + u)` becomes `1 + (n + 1) u` in the invariant of [Accumulation](#accumulation) |
| `fdpRunning` | k operations in a row: `|c - s| <= ((1 + (n + 1) u)^k - 1) A` |

The theorems start from the cuts and the rounding as hypotheses. That the
unit's contract meets them is the argument above, not a machine-checked
step; `evaluate.py` checks the bound itself on the unit's netlist, on some
15,000 inputs.

The bound is tight. For `c = 1 + 2^-23` and four products that together
subtract just under `5 * 2^-24`, every cut and the rounding go the same
way, and the unit returns `c` itself, with an error of 4.9976 u A.

So a half precision dot product of 4 k terms is within about 5 k u A. A
chain of f32 multiply-adds that round once each is within about 4 k u A of
the same sum (`accRunningSum` with e = 0). The unit rounds a quarter as
often, but its cuts count as much as roundings do, so its worst case is 5/4
of the chain's.

A subnormal factor breaks the hypothesis, because the unit takes a term's
exponent from the fields and not from the leading digit. The sum can then
lose far more, without any cancellation: with one product of two least
FP16 subnormals, 2^-48, and `c = 0x257fffff`, just under 2^-52, the result
is 5.9% off.

### 8-bit factors

With FP8 factors (E4M3 or E5M2) the unit adds twice as many products, in n
lanes of two. A lane first adds its two products in 24 bits: it cuts the
one with the smaller exponent 22 bits below the larger exponent k, drops
the lowest bit of the sum, and records neither loss. This costs less than
`2^(k-21)`, which is at most `8 u` of the product with exponent k. The
lane's own exponent is k + 1, so the largest term is only known to be at
least `2^24 g / 2`. With e = 2 and v = 8,

```
|r - x| <= (2 n + 9) u A
```

which is 17 u A at the default size, where A counts all eight products and
c. The unit's netlist reaches 15.41 u A with E4M3 factors and 15.12 with
E5M2, on inputs built to lose in every place at once. Eight products that
are added exactly to an f32 one at a time are within about 8 u A, so here
the fused operation has the larger worst case, about twice as large. Both
are far below the error of rounding the factors to 8 bits.

## What is trusted

The TypeTheory kernel, which checks every proof; the probe's oracle (a
table scan of 30 lines, whose table is `floatValue` in C); and the claim
that the probe calls the functions thvm uses (`src/dtype/fp8.c`,
`src/dtype/fp_convert.c`). The FP16 builtin conversion is the compiler's
`_Float16` where it exists, so the sweep checks it on the machine that ran
the sweep (x86-64 Linux with GCC); `tests/test_fp16_convert.c` also holds it
to the F16C instructions where they exist.

The accumulation theorems take the standard model of each addition and
product as a hypothesis, which holds when the machine rounds f32 arithmetic
to nearest, IEEE 754's default. A fused multiply-add rounds once where the
theorems allow two, so it stays within the bound. The probe checks the
kernels' results on the machine that ran it (x86-64 Linux with clang), not
their instructions.

## Limits

- Sums and dot products only. Other arithmetic in a kernel (exp, division,
  a softmax) has no proved error yet, and a theorem about a whole kernel
  would compose these bounds through its UOp term.
- The accumulation bound is for the running sum as a theorem and for other
  summation trees by the induction written out above. The probe sees the
  error of thvm's actual order but proves nothing about which order a
  kernel uses.
- The library states the values and the rounding; the overflow and NaN rules
  are checked by the sweep against their documentation, not proved.
- The sweeps run on the CPU. Metal and CUDA kernels convert with the
  device's instructions or with thvm's rendered helpers, and reduce in their
  own orders; neither is swept, though the accumulation theorems hold for
  every order.

## Reproducing

```bash
make bin/probe_float_rounding bin/probe_sum_error
bin/probe_float_rounding                    # every f32, every thread
bin/probe_sum_error                         # SUM and matmul kernels, about a second
cd tests/atp/float_rounding
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls
```

Run the TypeTheory check memory-capped; it takes about a minute and checks
every theorem of `SmallFloats.wl`, `Accumulation.wl` and
`FusedDotProduct.wl`.
