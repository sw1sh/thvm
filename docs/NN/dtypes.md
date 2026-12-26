# Dtypes

THVM mirrors tinygrad's full dtype set (15 concrete dtypes) plus
packed `int4` / `uint4` for modern quantization, which the scheduler
turns into bytes (see ALU strategy).  Every dtype runs end to end on
the CPU and through the WL bridge.  The CPU JIT compiles kernels of
all of them but fp8: a kernel with an fp8 buffer or a CAST to fp8 runs
in the UOp walker instead.  BLAS and Metal cover narrower sets (see
Backend coverage).

Reference:
- enum + DTypeInfo:    [src/dtype/info.c](../../src/dtype/info.c)
- dtype primitives:    [src/dtype/lane.c](../../src/dtype/lane.c) · [src/dtype/fp_convert.c](../../src/dtype/fp_convert.c) · [src/dtype/fp8.c](../../src/dtype/fp8.c) · [src/dtype/nibble.c](../../src/dtype/nibble.c)
- enum:                [src/thvm.h:167](../../src/thvm.h#L167)
- WL surface:          [wl/THVMLink/Kernel/Tensor.wl](../../wl/THVMLink/Kernel/Tensor.wl) (`naTypeFor`, `TTensorCreate[..., dtype_String]`, `TUOpCast`, `TUOpBitcast`)

## Table

| ID | Name        | itemsize | kind     | signed | NumericArray carrier | ALU             |
|----|-------------|----------|----------|--------|----------------------|-----------------|
|  0 | `bool`      | 1        | bool     | n      | UnsignedInteger8     | logical OR/AND  |
|  1 | `i8`        | 1        | sint     | y      | Integer8             | native          |
|  2 | `u8`        | 1        | uint     | n      | UnsignedInteger8     | native          |
|  3 | `i16`       | 2        | sint     | y      | Integer16            | native          |
|  4 | `u16`       | 2        | uint     | n      | UnsignedInteger16    | native          |
|  5 | `i32`       | 4        | sint     | y      | Integer32            | native          |
|  6 | `u32`       | 4        | uint     | n      | UnsignedInteger32    | native          |
|  7 | `i64`       | 8        | sint     | y      | Integer64            | native          |
|  8 | `u64`       | 8        | uint     | n      | UnsignedInteger64    | native          |
|  9 | `fp8e4m3`   | 1        | fp8      | y      | UnsignedInteger8 *   | promote -> f32  |
| 10 | `fp8e5m2`   | 1        | fp8      | y      | UnsignedInteger8 *   | promote -> f32  |
| 11 | `f16`       | 2        | fp16     | y      | UnsignedInteger16 *  | promote -> f32  |
| 12 | `bf16`      | 2        | bf16     | y      | UnsignedInteger16 *  | promote -> f32  |
| 13 | `f32`       | 4        | float    | y      | Real32               | native          |
| 14 | `f64`       | 8        | float    | y      | Real64               | native          |
| 15 | `i4`        | packed   | int4     | y      | UnsignedInteger8 *   | bytes, wrapped  |
| 16 | `u4`        | packed   | uint4    | n      | UnsignedInteger8 *   | bytes, wrapped  |

`*` - raw-bytes carrier.  The NumericArray bytes do not represent
their numeric value directly; the WL surface decodes via the dtype-
specific helper (`TFP16ToReal`, `TFP8E4M3ToReal`, `TUnpackInt4`,
etc.), and TTensorCreate accepts these dtypes by packing the input
through the inverse helper before allocating the tensor.

For packed nibble dtypes (`i4`, `u4`) the storage byte count is
`ceil(numel / 2)`; logical numel is carried on `TenDesc.view.numel`.
The WL surface receives the raw byte buffer and reconstructs the
logical shape via `TTensorShape[]`.

## ALU strategy

Native lanes - f32, f64, the integer family.  The kernel reads /
writes the dtype's storage directly and runs typed arithmetic.  On the
CPU JIT a reduce accumulates in its dtype, as tinygrad allocates the
accumulator like the reduce (reduce_ranges_to_acc,
codegen/__init__.py:197-204): an f64 reduce in a double and an int or
bool reduce in its own C type (below), and so do the loads the legacy
C emit hoists next to the accumulator.  A lane-invariant value it
hoists is an `__auto_type` local, which keeps the type of its
expression, so hoisting never converts a value.

The CPU UOp walker
([src/backend/cpu/uop_walk.c](../../src/backend/cpu/uop_walk.c)) gives
each subterm the C type the C emit renders for it and computes
in that type, so it agrees with the CPU JIT.  An f32 value is a
`float`, as are f16, bf16 and fp8 values, their CONSTs and the EXP2 /
LOG2 / SQRT of one; an f64 value, and the EXP2 / LOG2 / SQRT of an f64
or an int (math.h's double functions), are `double`s.  The float evaluator carries each
value in a double and rounds every float result to f32, which gives
the float operation's result.  An op over mixed types converts as C's
usual arithmetic conversions do: an int operand of a float op reaches
f32 rounded once, and an int compared with a float compares in float.
A float reduce accumulates in a `float` (a `double` for f64).  An int
or bool value walks in an i64 evaluator: two ints compare exactly past
2^53, a u64 unsigned, and an index (RANGE or I-op arithmetic) as an
int.  An IWHERE condition is true when nonzero in its own type.  An int
kernel whose body is float-typed (py's int32 true division, `a *
(1.0f/b)`, builds one) computes that body in float and converts it as C
converts `acc = acc + v` or `out[i] = v`: 1312 / 41 is 31.999998 in
float and stores 31.  An 8- or 16-bit ADD, MUL or NEG wraps to its
dtype, as PyTorch's and NumPy's do: C and the GPU languages compute it
in an int, so a kernel casts it back (`rmu_int_wrap`), where tinygrad's
C kernels leave the carry to a cast or a compare fused with it; the
walker computes in i64 and wraps where the value is read.  An int
divided by zero is 0 and its remainder is the dividend, tinygrad's
guard_zero_divisor (codegen/__init__.py:242-245 at 3f62a5df); a
divisor that is a nonzero CONST carries no test.  One gap remains.  A
compiler that fuses `a * b + c` into one multiply-add (clang does on
arm64 by default) rounds once where the walker rounds twice.

Promote-to-f32 lanes - f16, bf16, fp8e4m3, fp8e5m2.  No native ALU
on the CPU: a load decodes to f32, the ALU computes in floats, and a
store, a CAST and a REDUCE round to the dtype.  Arithmetic between them
keeps a float's precision, as in CUDA's kernels: `(a * b).float()` is the
unrounded product.  A compiled kernel holds an f16 or bf16 buffer as
unsigned shorts and converts them with the functions of
[src/dtype/fp_convert.c](../../src/dtype/fp_convert.c), one text for the
runtime and the kernels (`THVM_HALF_SRC`); clang converts a vector of f16
in one instruction on arm64 and on x86-64 with F16C.  C has no fp8
conversions: the CPU JIT declines a kernel with an fp8 buffer
(`cpu_jit_is_fp8` in
[src/backend/cpu/jit.c](../../src/backend/cpu/jit.c)), and the UOp
walker runs it.  bf16 and fp8 round-trip exact for their representable
values, and f16 overflow saturates to inf.

fp8 has two encodings, as in tinygrad.  Host-side encoding is
tinygrad's `float_to_fp8` (dtype.py:245-268), in `f32_to_fp8e4m3` /
`f32_to_fp8e5m2` and `from_fp32_lane`.  It covers CONST payload
truncation, CAST / BITCAST constant folds, and WL tensor writes.
Finite overflow saturates to MAXNORM: 448 for fp8e4m3, 57344 for
fp8e5m2.  fp8e5m2 keeps inf (0x7c, or 0xfc when negative).  fp8e4m3
has no inf, so inf encodes to NaN.  NaN encodes to 0x7f in both
formats, or 0xff when its sign bit is set.

A kernel store saturates instead, as tinygrad's emulated fp8 kernels
do.  tinygrad's CPU and Metal renderers have no fp8
(renderer/cstyle.py:307-308, 398-400), so their kernels emulate it
through `f2f_clamp(sat=True)` and `f2f`
(codegen/decomp/dtype.py:115-134).  The walker's STORE into an fp8
buffer ports that rule in `f32_to_fp8e4m3_sat` / `f32_to_fp8e5m2_sat`,
and so does the fill of a realized CONST (`const_to_tendesc` in
[src/schedule/materialize.c](../../src/schedule/materialize.c)), because
tinygrad realizes a constant in a kernel: `Tensor.full`, a 0-d Tensor
and a CAST that folds to a constant all store it.  inf stores as
MAXNORM (0x7e / 0xfe for fp8e4m3, 0x7b / 0xfb for fp8e5m2), so a
realized cast of inf reads back as +/-448 or +/-57344, a realized
fp8e5m2 inf constant reads back as +/-57344 although its CONST payload
is inf, and a kernel that only negates or adds to fp8e5m2 data turns
its inf into MAXNORM as well.  A NaN keeps its sign and the top
mantissa bits of its f32 pattern (codegen/decomp/dtype.py:120-121):
0x7f for fp8e4m3, and 0x7e for the default quiet NaN in fp8e5m2.
Finite values store as in `float_to_fp8`.

thvm differs from tinygrad's fp8 kernels outside the finite normal
range:

- tinygrad flushes fp8 subnormals to zero on load and on store
  (codegen/decomp/dtype.py:114, 119); thvm keeps them.  A cast of 2^-9
  to fp8e4m3 stores 0x01 in thvm and 0x00 in tinygrad.
- tinygrad's kernels carry a NaN's bits through; the walker does not.
  It evaluates in f64, which quiets a signaling NaN, and its fp8
  decoders return one canonical positive NaN.  An f32 0x7f800001 cast
  to fp8e5m2 stores 0x7c (inf) in tinygrad and 0x7e in thvm; negating
  fp8e5m2 0x7e gives 0xfe in tinygrad and 0xff in thvm.
- An fp8e5m2 NaN constant fills as 0x7f in thvm, whose CONST payload
  is the decoder's canonical NaN with both top mantissa bits set, and
  as 0x7e in tinygrad, whose renderer spells it as the default quiet
  NaN.
- A BITCAST or CAST of a broadcast fp8e5m2 inf constant folds on the
  host, as for a 0-d tinygrad Tensor and `Tensor.full(...,
  buffer=False)`: the bitcast reads 0x7c and the cast to f32 reads inf.
  tinygrad's default `Tensor.full` (`buffer=True`,
  mixin/creation.py:64-86) stores the fill first, so the same ops read
  0x7b and 57344 there.

The devectorized MAX reduce starts its accumulator at the dtype's
minimum (tinygrad `identity_element`, uop/ops.py:61, and `DType.min`,
dtype.py:70-72): -448 for fp8e4m3, since an fp8e4m3 CONST of -inf is
NaN; -inf for the other float dtypes; -2^(bits-1) for a signed int, 0
for an unsigned int and False for bool.  An i64 minimum does not fit
the CONST's 32-bit payload, so an i64 MAX reduce stays unlowered and
the linearized renderers decline it.

An int or bool reduce is exact in its own dtype, as tinygrad allocates
the accumulator like the reduce (reduce_ranges_to_acc,
codegen/__init__.py:197-204).  The CPU UOp walker accumulates it in
i64, reads each body value and wraps the sum in the dtype, and compares
a u64 MAX unsigned; a bool SUM or MAX is an OR (uop/symbolic.py:163-166).
The C emit declares the accumulator and the hoisted loads of a
register-blocked reduce in the dtype's C type, and a hoisted
lane-invariant value in its expression's own type (`__auto_type`); an
int MAX starts at `INT<n>_MIN` or 0 and compares, as tinygrad lowers
MAX (codegen/decomp/op.py:84).  An f32 reduce keeps a float
accumulator and an f64 one a double, on the C emit and in the walker;
the GPU targets keep a float accumulator for every dtype.  The
devectorizer types each accumulator from the reduce's body, a STACK of
lanes and a lowered inner reduce included, and combines a bool SUM as
it does a MAX, which is an OR on {0, 1}.

Packed nibble lanes - i4, u4.  Storage is 2 nibbles per byte, low
nibble first ([src/dtype/nibble.c](../../src/dtype/nibble.c)).  No
backend has a 4-bit value, so before the scheduler reads a graph
`lower_packed`
([src/schedule/lower_packed.c](../../src/schedule/lower_packed.c))
rewrites it over bytes, as tinygrad rewrites a dtype its renderer lacks
(codegen/decomp/dtype.py): the kernels and their buffers are u8 and i8,
on every backend.

- Element i of a tensor is byte i / 2 shifted right by 4 (i mod 2), cut
  to 4 bits; an i4's sign bit carries up.
- An ADD, MUL, NEG, POW, IDIV, left shift, SUM or PROD, and a CAST to
  i4 or u4, is cut back to 4 bits where it stands: i4 7 + 1 is -8 to a
  CAST or a compare that reads it.  A float reaches 4 bits through
  int32.
- A packed result is computed as its bytes, two values each; the unused
  half of an odd count's last byte is 0.

A BITCAST between i4 and u4 keeps the 4 bits.  One between a packed
dtype and a dtype of whole bytes has another element count and stops
the realize with a `thvm fatal`.

## CAST and BITCAST

CAST is value-preserving across any dtype pair.  Heap layout
`[src, NUM(dst_dtype)]`.  Implementation: the kernel converts the
source value as a C cast does, which is what the C emit renders: a
float truncates toward zero into an int, an int wraps into a narrower
int, a cast to bool is `!= 0` (tinygrad's bool(x)), an int reaches f32
rounded once and an f64 value cast to f32 rounds.  The walker
evaluates the source in its own C type first, to match.  A CAST to
f16, bf16 or fp8 rounds to it, also inside a kernel, as tinygrad's
does; an fp8 destination takes the store rule above.  A CAST of a float
CONST folds on the host (below).

BITCAST is bit-level reinterpret; source and destination must share
itemsize.  Implementation is a memcpy.  Width mismatch is caught at
the constructor (`uop_bitcast` returns the source unchanged with a
warning).  Backward gradient is undefined (returns CONST(0) of
src.dtype), matching tinygrad/gradient.py:42.

CAST backward is `cast(gy, src.dtype)`, matching
tinygrad/gradient.py:17.

ASSIGN copies the source's storage bytes into the destination when
the dtypes match, for every dtype, so NaN payloads, subnormals and
packed nibbles survive; a destination view of packed nibbles that
starts or ends inside a byte keeps the byte's other nibble.  A
destination view that is not one run of its buffer (a column, a block,
a transpose, a flip) takes each element where the view's strides put
it and leaves the rest, as tinygrad's STORE through a view.  When they
differ it stores the source values
at the destination dtype as a CAST kernel would (`tensor_assign` in
[src/tensor/assign.c](../../src/tensor/assign.c)): it reads each value in
the source's lane, so a float stored into a bool is x != 0 and an int
reaches a float rounded once.  This is the runtime's rule, and
Wolfram's; the Python `Tensor.assign` raises on a mismatch before it
gets there, as tinygrad's does (tensor.py:298-299 at 3f62a5df), and
only a Python number takes the destination's dtype.  The optimizers
cast each update to its parameter's dtype.

In Wolfram, `TAdam` refuses f16 and bf16 moment buffers, and `TOptim`
makes its own in f32, or in f64 for an f64 weight.  The normalizing
functions (`TLayerNorm`, `TRMSNorm`, `TGroupNorm`, `TBatchNormTrain`)
compute an f16 argument in f32, since the square of 256 is past f16's
range; Python's follow tinygrad, whose f16 variance is inf there.

A CONST's payload is a u32, or a u64 for an int64, uint64 or f64 CONST,
whose second heap cell holds the high 32 bits.  `uop_const_of(dtype, v)`
builds one from a value; `uop_const_float` and `uop_const_int` read the
value back, and `uop_const_payload` the bits.  A reader of the first
cell alone takes an f64 1.0 for 0, since its low 32 bits are.  An f64
payload is the value's 64 bits; a narrower float's is the f32 bits of
the value truncated to the CONST's dtype: f16 / bf16 / fp8 round
through their storage encoding, as tinygrad's `DType.const` truncates in
every `UOp.const` (dtype.py:79-84).  A 64-bit integer payload is the
whole value, rendered with tinygrad's `ll` / `ull` suffix
(renderer/cstyle.py:36-37).  A narrower integer payload is the low 32
bits of the value, so a signed narrow int is sign-extended, and an
unsigned int payload zero-extends: a u32 0xFFFFFFFF reads as 4294967295
in `const_to_tendesc`, in the C emit (`4294967295u`, as tinygrad
renders it, renderer/cstyle.py:29-30) and in the UOp walker.  A fold of
two narrow integer CONSTs wraps to their dtype; an index fold
(`uop_index_const`) is exact, int32 while the value fits and int64
past it.

An index node renders in int64 where its bounds leave int32, as in
tinygrad's `select_dtype` (uop/ops.py:1655-1659).  On Metal a descending
index (a difference, or a negative factor or offset, over ranges alone)
is int64 too: Metal's compiler drops loads from a loop whose int32 index
goes down.

Folding rules, all at the constructor level:
- `CAST(x, x.dtype) -> x`
- `CAST(CONST(v, src), dst) -> CONST(v, dst)` when src and dst are
  floats: tinygrad's `root.const_like(c.val)` (uop/symbolic.py:151-155).
  Integer CONST casts stay nodes.
- `BITCAST(x, x.dtype) -> x`
- `BITCAST(BITCAST(x, mid), dst) -> BITCAST(x, dst)`
- `BITCAST(CONST(v, src), dst) -> CONST(w, dst)`, where `w` is v's
  storage bits at src's width read back at dst's: tinygrad's
  `fold_bitcast` (uop/symbolic.py:23-26).  A bf16 1.0 bitcasts to u16
  16256, an f16 -1.0 to i16 -17408, an f64 1.0 to i64
  0x3FF0000000000000.  Packed i4 / u4 stay a node.

## Quantization

The dequantization pattern composes through CAST + arithmetic.  No
dedicated UOP_DEQUANT / UOP_QUANT primitives, as in tinygrad.

```mathematica
(* Dequantize an int4 tensor: (raw - zp) * scale *)
weights_int4 = TTensorCreate[{1, -2, 3, -4}, "i4"];
zp           = TTensorCreate @ NumericArray[{-3.0}, "Real32"];
sc           = TTensorCreate @ NumericArray[{0.5}, "Real32"];
out = TRealize[(TUOpCast[weights_int4, "f32"] - zp) * sc];
(* {2.0, 2.5, 3.0, 3.5} *)
```

For symmetric quantization (zp = 0), the subtract drops out:
`out = TUOpCast[weights, "f32"] * sc`.

For per-channel quantization, broadcast scale via reshape (which is
a view-only no-op when contiguous-compatible).

## Backend coverage

| Path        | Wired dtypes |
|-------------|--------------|
| CPU UOp walker (`uop_walk.c`) | all |
| CPU JIT (`jit.c`, any C compiler) | all but fp8 buffers (`cpu_jit_is_fp8`) and casts to or from fp8 (`cg_render_uop_kernel_c_root`) |
| CPU BLAS (Accelerate, OpenBLAS / BLIS) | f32 and f64 matmuls, batched ones and convolutions, f16 and bf16 ones as f32 (`blas_slices.c`); matvec and dot run in the JIT |
| Metal generated MSL | the types `rmu_msl_type_name` maps: f32, f16 (`half`), bf16 (`bfloat`), fp8 (bytes decoded to float), i8 / u8 / i32 / i64 |
| Metal shader library (DAG encoder) | f32 / i32 (`metal_kernel_supported`) |

An i4 / u4 graph reaches every path as u8 and i8 kernels (see ALU
strategy).

A CPU kernel goes down the ladder in `cpu_dispatch_kernel`
([src/backend/cpu/interpret.c](../../src/backend/cpu/interpret.c)):
BLAS, then the JIT, then the UOp walker, which takes whatever the
first two decline.

## WL surface examples

```mathematica
(* Native NumericArray carriers: just create with the matching type *)
a = TTensorCreate @ NumericArray[{1.5, 2.5, 3.5}, "Real64"];   (* f64 *)
b = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "Integer8"];    (* i8 *)
c = TTensorCreate @ NumericArray[{1, -1, 0, 1}, "UnsignedInteger8"]; (* u8 *)

(* Raw-bytes carrier dtypes - pack from a Real / Integer list *)
d = TTensorCreate[{1.5, 2.5, 3.5}, "f16"];          (* fp16: packed bf16 raw bytes inside *)
e = TTensorCreate[{1.0, 2.0, 4.0, 8.0}, "fp8e4m3"]; (* fp8 *)
f = TTensorCreate[{1, -2, 3, -4}, "i4"];            (* packed nibbles *)

(* Read back: native carriers go through Normal directly; raw-bytes
   carriers need the dtype helper *)
Normal @ TTensorData[a]                 (* {1.5, 2.5, 3.5} *)
Normal @ TTensorData[b]                 (* {1, 2, 3, 4} *)
TFP16ToReal @ TTensorData[d]            (* {1.5, 2.5, 3.5} *)
TFP8E4M3ToReal @ TTensorData[e]         (* {1.0, 2.0, 4.0, 8.0} *)
TUnpackInt4[TTensorData[f], 4]          (* {1, -2, 3, -4} - numel passed since
                                           bytes / 2 is ambiguous on odd-numel *)

(* Cast across dtypes - value-preserving *)
TRealize @ TUOpCast[a, "f32"]
TRealize @ TUOpCast[b, "i32"]

(* Bitcast same-itemsize - bit-level reinterpret *)
TRealize @ TUOpBitcast[
    TTensorCreate @ NumericArray[{1.0, 2.0}, "Real32"],
    "i32"
]   (* {1065353216, 1073741824} = {0x3F800000, 0x40000000} *)
```

## Test coverage

| File                                         | Tests | Focus                                          |
|----------------------------------------------|-------|------------------------------------------------|
| `wl/THVMLink/Tests/dtype_int8.wlt`           | 12    | i8 add/mul/neg/cmpeq/cmplt/reduce/wrap/move    |
| `wl/THVMLink/Tests/dtype_int_family.wlt`     | 14    | bool/u8/i16/u16/u32/i64/u64 wrap + 8B movement |
| `wl/THVMLink/Tests/dtype_f64.wlt`            | 9     | f64 native ALU + 8B movement                    |
| `wl/THVMLink/Tests/dtype_f16.wlt`            | 11    | f16 IEEE half conversion + arithmetic          |
| `wl/THVMLink/Tests/dtype_bf16.wlt`           | 8     | bfloat16 round-trip + arithmetic               |
| `wl/THVMLink/Tests/dtype_fp_convert.wlt`     | 8     | direct unit tests for f16 / bf16 helpers       |
| `wl/THVMLink/Tests/dtype_fp8.wlt`            | 19    | fp8e4m3 + fp8e5m2 round-trip + arithmetic      |
| `wl/THVMLink/Tests/cast.wlt`                 | 15    | CAST across int / float / bool / fp8           |
| `wl/THVMLink/Tests/bitcast.wlt`              | 11    | BITCAST 1B / 2B / 4B / 8B + folding            |
| `wl/THVMLink/Tests/dtype_int4.wlt`           | 17    | packed int4 / uint4 + dequant via CAST         |

Total: 124 dtype-specific VerificationTests.

C side: `tests/test_packed_int4.c` checks i4 / u4 kernels against plain
C; `tests/test_uop_const_fold_dtype.c` covers CONST payload
truncation and CAST / BITCAST folding; `tests/test_fp8_nonfinite.c`
covers fp8 inf / NaN encoding on the host, at realized kernel stores
and in realized constant fills, and the MAX reduce identity of the
fp8, f32, int and bool dtypes; `tests/test_int_reduce_exact.c` covers
int and bool SUM / MAX past 2^24 and 2^53 on the CPU routes;
`tests/test_uop_walk_domain.c` covers the walker's evaluator choice
for comparisons, IWHERE conditions, CASTs and float bodies in int
kernels.  `tests/test_fp16_convert.c` holds the f16 conversions,
builtin and manual, to exact references (all 65536 decodes; every
encode in the boundary binades).  `tests/test_assign_dtypes.c` covers
ASSIGN for every dtype, and `tests/test_cpu_jit_nonfinite.c` checks
that f64 kernels with inf, NaN, negative and -0 constants compile on
the CPU JIT and keep their values.  `tests/test_cpu_jit_f64_reduce.c`
holds f64 sums and maxes to f64 precision in every C emit
reduce shape and on the realized CPU JIT route,
`tests/test_uop_walk_cast.c` holds the walker's CAST to the C emit's,
and `tests/test_uop_walk_c_types.c` holds its float arithmetic, float
and int accumulators, mixed-type conversions and index ops over float
values to the C emit's, whose register-blocked reduces hoist a
lane-invariant value unconverted.
