# Rounding: the small float formats, proved and swept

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

## What is trusted

The TypeTheory kernel, which checks every proof; the probe's oracle (a
table scan of 30 lines, whose table is `floatValue` in C); and the claim
that the probe calls the functions thvm uses (`src/dtype/fp8.c`,
`src/dtype/fp_convert.c`). The FP16 builtin conversion is the compiler's
`_Float16` where it exists, so the sweep checks it on the machine that ran
the sweep (x86-64 Linux with GCC); `tests/test_fp16_convert.c` also holds it
to the F16C instructions where they exist.

## Limits

- Conversions only. The error of arithmetic, a sum or a dot product
  accumulated in f32, is the next layer: the theorems are generic in m, so
  `floatStandardModelAbove` with m = 23 is f32's standard model (TypeTheory's
  `MachineRealsSpacing.wl` proves binary64's), from which a dot product's
  bound, n u / (1 - n u) of the sum of absolute products with u = 2^-24,
  follows by induction on n.
- The library states the values and the rounding; the overflow and NaN rules
  are checked by the sweep against their documentation, not proved.
- The sweep checks the conversions on the CPU. Metal and CUDA kernels
  convert with the device's instructions or with thvm's rendered helpers;
  those are not swept.

## Reproducing

```bash
make bin/probe_float_rounding
bin/probe_float_rounding                    # every f32, every thread
cd tests/atp/float_rounding
TYPETHEORY=/path/to/TypeTheory wolframscript -f run.wls
```

Run the TypeTheory check memory-capped; it takes about a minute and checks
every theorem.
