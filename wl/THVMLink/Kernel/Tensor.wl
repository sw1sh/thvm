(* ::Package:: *)
(* Tensor.wl - tensor + UOp WL surface for THVMLink.

   Loaded from THVMLink.wl inside Begin["`Private`"]; all symbols
   stay in the main WolframInstitute`THVMLink` context so users see TTensor /
   TUOp* without a subcontext namespace.  Sibling-split purely for
   size: THVMLink.wl handles lifecycle + IC combinators +
   atomic term; Tensor.wl handles anything tensor-shaped.

   Three groups of definitions live here:
     1. TTensor constructors + inspection  (TTensor, TTensorShape,
        TTensorDType, TTensorData, TTensorRefcount).
     2. TUOp graph builders                 (TUOpConst, TUOpAdd,
        TUOpMul, ..., TUOpReduce, TUOpKind, TUOpSrcs).
     3. UpValues on TTerm that make Plus / Times / Minus over
        tensor terms build UOp graphs automatically.
*)

BeginPackage["WolframInstitute`THVMLink`", {"GeneralUtilities`"}];

SetUsage[TSet, "TSet[dst$, src$] writes the bytes of src$ into dst$'s backing buffer in place, keeping dst$'s TenDesc id so callers still holding it see the new contents; equivalent to TRealize[TAssign[dst$, src$]]; dst$.
Also installed as the WL Set UpValue on literal-TTerm left-hand sides, so Evaluate[w$] = expr$ mutates w$ rather than rebinding the symbol.
Returns dst$."];

SetUsage[TSetData, "TSetData[dst$, na$] writes the raw bytes of NumericArray (or list/PackedArray) na$ directly into dst$'s existing backing buffer in place, allocating no fresh TenDesc.
This is the fast per-step feed path: build the input tensor once, then re-feed each step via TSetData instead of TSet[dst$, TTensorCreate[na$]], which churns a new TenDesc and ASSIGN graph every step.
na$'s dtype and element count must match dst$. Returns dst$."];

(* === C-side TenDesc side-table accessors ===
   Live here (rather than MemoryPlan.wl) because they're the core
   tensor-introspection bridge.  Kernel.wl owns the parallel
   KernelEntry accessors; MemoryPlan.wl owns per-backend buf
   accessors. *)
SetUsage[TTensTable, "TTensTable[] returns a list of {producer_kid, buf_id, dtype, view_numel, view_contiguous, refcount, backend_id} per TenDesc.
backend_id is 1 for CPU, 2 for Metal, 0 for unbound."];
SetUsage[TTensCount, "TTensCount[] returns the number of allocated TenDescs, excluding the reserved slot 0."];
SetUsage[TTotalBufBytes, "TTotalBufBytes[] returns the sum of live CPU buffer bytes (refcount greater than 0)."];

SetUsage[TRealToFP16, "TRealToFP16[reals$] packs a list of Reals into a NumericArray of UnsignedInteger16 raw fp16 bytes.
Pair with TFP16ToReal to round-trip; see TTensor[shape$, na$, \"f16\"] for the tensor surface."];
SetUsage[TRealToBf16, "TRealToBf16[reals$] packs a list of Reals into a NumericArray of UnsignedInteger16 raw bfloat16 bytes."];
SetUsage[TFP16ToReal, "TFP16ToReal[na$] unpacks a UnsignedInteger16 NumericArray of raw fp16 bytes into a Real list."];
SetUsage[TBf16ToReal, "TBf16ToReal[na$] unpacks a UnsignedInteger16 NumericArray of raw bfloat16 bytes into a Real list."];

SetUsage[TRealToFP8E4M3, "TRealToFP8E4M3[reals$] packs a list of Reals into a NumericArray of UnsignedInteger8 raw fp8e4m3 bytes.
Pair with TFP8E4M3ToReal to round-trip."];
SetUsage[TRealToFP8E5M2, "TRealToFP8E5M2[reals$] packs a list of Reals into a NumericArray of UnsignedInteger8 raw fp8e5m2 bytes."];
SetUsage[TFP8E4M3ToReal, "TFP8E4M3ToReal[na$] unpacks a UnsignedInteger8 NumericArray of raw fp8e4m3 bytes into a Real list."];
SetUsage[TFP8E5M2ToReal, "TFP8E5M2ToReal[na$] unpacks a UnsignedInteger8 NumericArray of raw fp8e5m2 bytes into a Real list."];

SetUsage[TTensorViewDebug, "TTensorViewDebug[tid$] returns the TenDesc's View internals as {ndim, dims$$, strides$$, offset, contiguous, nviews, buf_id, producer_kid}.
Returns {-1} when THVM_WL_TENSOR_VIEW_DEBUG is unset. Diagnostic only."];

SetUsage[TPackInt4, "TPackInt4[ints$] packs a list of Integers in [-8, 7] into a UnsignedInteger8 NumericArray of packed nibbles (2 elements per byte, low nibble first)."];
SetUsage[TPackUInt4, "TPackUInt4[ints$] packs a list of Integers in [0, 15] into a UnsignedInteger8 NumericArray of packed nibbles."];
SetUsage[TUnpackInt4, "TUnpackInt4[na$, numel$] unpacks numel$ signed nibbles from a packed-byte NumericArray into a list of Integers."];
SetUsage[TUnpackUInt4, "TUnpackUInt4[na$, numel$] unpacks numel$ unsigned nibbles into a list of Integers."];

SetUsage[TUOpCast, "TUOpCast[src$, dtype$] returns a UOP node that value-preservingly casts src$ to the named dtype$.
Backward gradient (under TGrad) casts back to src$'s dtype, matching tinygrad's Ops.CAST rule."];
SetUsage[TUOpBitcast, "TUOpBitcast[src$, dtype$] returns a UOP node that bit-level reinterprets src$ as the named dtype$; source and destination must share itemsize.
Backward gradient is zero (BITCAST has no value-preserving gradient)."];

(* Forward-decl: these are defined in NN.wl (loads alphabetically
   after Tensor.wl).  Without this, the UpValues below resolve to
   phantoms in `WolframInstitute`THVMLink`Private`* with no DownValue. *)
{TTanh, TMatMul, TDot, TSoftmax};

Begin["`Private`"];

TTensTable[] := (ensureInit[]; Partition[Normal @ $tensTableFn[], 7])
TTensCount[] := (ensureInit[]; $tensCountFn[])
TTotalBufBytes[] := (ensureInit[]; $totalBufBytesFn[])

(* === predicates ===
   tensorTermQ[t]: true iff t is a TTerm whose tag makes it a
   tensor-shaped value (TAG_TEN, TAG_UOP, TAG_DP0/DP1 with the
   DUP_GRAD_FLAG bit set on its ext, a chain-rule projection from
   TUOpGradWithTarget that fires to a tensor, or a TAG_VAR carrying a
   TLamShape shape annotation, i.e. the bound variable of a tensor
   lambda).  The VAR case is what lets the numeric UpValue sugar
   (Plus / Dot / Transpose / ...) build a UOP graph inside a TLamShape
   body, so the APP-LAM interaction can JIT-materialize the forward;
   without it `x + 1` over a bound `x` falls through to the generic IC
   OP2, which strands at realize because OP2 is numeric, not tensor.
   A plain TLam binder (no annotation) stays non-tensor so ordinary IC
   combinators (LAM, APP, regular DUP, ...) follow IC reduction. *)

tensorTermQ[t_TTerm] := With[{raw = ttermRaw[t], tag = $termTagFn[ttermRaw[t]]},
    Or[
        tag === $TagTEN, tag === $TagUOP,
        And[Or[tag === $TagDP0, tag === $TagDP1], BitAnd[$termExtFn[raw], $DupGradFlag] =!= 0],
        And[tag === $TagVAR, TTermShape[t] =!= {}]
    ]
]
tensorTermQ[_] := False

(* A TUOpConst wraps a plain numeric.  Used to lift a scalar on the
   right-hand side of Plus / Times against a tensor term. *)
liftNumeric[n_ ? NumericQ | n : DirectedInfinity[1 | -1], dtype_String] := TUOpConst[n, dtype]
liftNumeric[t_TTerm, _] := t

(* A tensor term's dtype is the runtime's (tUopDType, Shape.wl: term_dtype_in), so the ones
   seed of a gradient and a scalar lifted beside a tensor take that tensor's dtype, where an f32
   default would bit-misread an f64 / f16 / bf16 kernel buffer. *)
broadcastDType[a_, b_] := First[Select[{tUopDType[a], tUopDType[b]}, StringQ], "f32"]

(* tinygrad dtype promotion (dtype.py least_upper_dtype): a Python float scalar against an integer
   tensor is default_float, and an elementwise op mixing integer and float operands computes in
   float, the integer operands cast by value first. *)
intDTypeQ[d_] := MemberQ[{"bool", "i4", "u4", "i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64"}, d]
scalarDType[t_, r : Except[_Integer | _TTerm]] /; intDTypeQ[tUopDType[t]] := "f32"
(* tinygrad's reciprocal and sqrt cast an integer tensor to the default float first
   (mixin/elementwise.py, reciprocal: self._ensure_float()), so integer division is true division. *)
ensureFloat[t_] := If[intDTypeQ[tUopDType[t]], TUOpCast[t, "f32"], t]
scalarDType[t_, r_] := broadcastDType[t, r]
(* The integers an int dtype holds, and whether n is one that t's int dtype cannot hold: tinygrad
   keeps such a number untyped, where a TUOpConst wraps it. *)
intRange["bool"] = {0, 1};
intRange[d_String] := With[{b = FromDigits[StringDrop[d, 1]]}, If[StringStartsQ[d, "u"], {0, 2^b - 1}, {-2^(b - 1), 2^(b - 1) - 1}]]
outsideDTypeQ[t_, n_Integer] := With[{d = tUopDType[t]}, intDTypeQ[d] && ! Between[n, intRange[d]]]
outsideDTypeQ[_, _] := False
(* a and b as Less compares them: a number takes the tensor's dtype, except that a Real beside an int
   tensor makes both f32 and an integer its dtype cannot hold makes both i64. *)
besideNumber[t_, n_] := With[{x = If[outsideDTypeQ[t, n], TUOpCast[t, "i64"], t]}, {x, liftNumeric[n, scalarDType[x, n]]}]
comparePair[a_TTerm, b_TTerm] := promoteMixed[{a, b}]
comparePair[a_TTerm, b_] := promoteMixed[besideNumber[a, b]]
comparePair[a_, b_TTerm] := promoteMixed[Reverse[besideNumber[b, a]]]
lessThan[a_, b_] := With[{pair = comparePair[a, b]}, TUOpCmplt @@ (broadcastTo[#, broadcastShapes[tUopShape /@ pair]] & /@ pair)]
promoteMixed[terms_List] := If[
    AnyTrue[terms, intDTypeQ[tUopDType[#]] &] && AnyTrue[terms, ! intDTypeQ[tUopDType[#]] &],
    If[intDTypeQ[tUopDType[#]], TUOpCast[#, "f32"], #] & /@ terms,
    terms]

(* === TTensor constructors === *)

TTensor[shape_List] := TTensor[shape, "f32"]
TTensor[shape_List, dtype_String] := (
    ensureInit[];
    TTerm[$tensorAllocFn[dtypeCode[dtype], shape]]
)
TTensor[shape_List, data_List] := TTensor[shape, data, "f32"]
TTensor[shape_List, data_List, dtype_String] := With[{t = TTensor[shape, dtype]},
    If[ dtype === "f32",
        $tensorWriteFn[TTermVal[t], N @ Flatten[data]],
        $tensorWriteIFn[TTermVal[t], Round @ Flatten[data]]
    ];
    t
]

(* Reading a tensor: only valid once `t` is actually a TAG_TEN.
   If `t` is a UOp or IC term, we return a typed Missing rather
   than read random memory, so test failures surface cleanly
   instead of crashing WL. *)

tensorIdQ[t_] := TTermTag[t] === $TagTEN

TTensorShape[t_ ? tensorIdQ] := $tensorShapeFn[TTermVal[t]]
TTensorShape[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

(* TTermShape: runs the C-side `term_shape_in` resolver, which
   handles TEN, UOP (shape-inferred from children), and TVAR
   (consults the lam_shape side table).  Returns {} when the
   shape can't be determined; otherwise a list of dim extents.
   Use this when you want shape inference, not just "is this a
   concrete TEN". *)
TTermShape[t_TTerm] := Normal @ WolframInstitute`THVMLink`Private`$termShapeInFn[ttermRaw[t]]
TTermShape[i_Integer] := Normal @ WolframInstitute`THVMLink`Private`$termShapeInFn[i]

TTensorDType[t_ ? tensorIdQ] := dtypeName[TTermExt[t]]
TTensorDType[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

TTensorRefcount[t_ ? tensorIdQ] := $tensorRcFn[TTermVal[t]]
TTensorRefcount[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

(* markGradLeaf / gradLeafQ: INTERNAL grad-leaf mark on TenDesc, NOT a
   user-facing flag.  TGrad auto-marks every reachable float leaf right
   before the walk (tinygrad spec: no requires_grad anywhere; .grad is
   filled for every in-scope non-CONST float leaf, and the optimizer's
   param list decides what updates).  The C leaf rule (grad_leaf_sup,
   target == 0 path) consults this mark to drive the accumulation walk;
   TGrad sets/clears it transiently and never exposes it on the surface. *)
markGradLeaf[t_ ? tensorIdQ, on_ : True] := ($tensorSetReqGradFn[TTermVal[t], If[on, 1, 0]]; t)
markGradLeaf[t_TTerm, ___] := t

gradLeafQ[t_ ? tensorIdQ] := $tensorReqGradFn[TTermVal[t]] === 1
gradLeafQ[t_TTerm] := False

(* TGradOf[t]: read TenDesc.grad (the walk-once chain-rule
   accumulator).  Returns a TTerm wrapping the lazy grad term, or
   Missing["NoGrad"] when nothing has accumulated.  TClearGrad[t]
   zeros it (PyTorch zero_grad). *)
TGradOf[t_ ? tensorIdQ] := With[{g = $tensorGradFn[TTermVal[t]]},
    If[g === 0, Missing["NoGrad"], TTerm[g]]]
TGradOf[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

TClearGrad[t_ ? tensorIdQ] := ($tensorClearGradFn[TTermVal[t]]; t)
TClearGrad[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

(* Debug-only: dump View internals as {ndim, dims..., strides..., offset,
   contiguous, nviews, buf_id, producer_kid}.  No-ops (returns {-1}) when
   THVM_WL_TENSOR_VIEW_DEBUG is unset.  Used to isolate output-view
   stride bugs from kernel-body bugs. *)
TTensorViewDebug[t_ ? tensorIdQ] := Normal @ $tensorViewDbgFn[TTermVal[t]]
TTensorViewDebug[t_Integer] := Normal @ $tensorViewDbgFn[t]

(* TTensorData returns a NumericArray whose type matches the
   tensor's dtype (Real32 for DT_F32, Integer32 for DT_I32).  Callers
   that want a plain List can wrap in `Normal`.  Inside a function TJit
   records, a value that differs between its calls is reported (Jit.wl). *)
TTensorData[t_ ? tensorIdQ] := (
    jitCheckRead[t];
    tensorRead[TTermVal[t]]
)
TTensorData[t_TTerm] := Missing["NotATensor", TTagName[TTermTag[t]]]

tensorRead[id_Integer] := realArray[$tensorReadFn[id], dtypeName[$tensorDTypeFn[id]]]

(* LibraryLink returns no infinity and no NaN among reals, so the library gives an array that holds one as its
   bits, unsigned integers: the same bytes under the type code of the reals in the binary format (WXF) are the reals. *)
realArray[na_NumericArray, dtype : "f32" | "f64"] /; StringStartsQ[NumericArrayType[na], "Unsigned"] :=
    BinaryDeserialize[Join[ByteArray[{56, 58, 194, If[dtype === "f32", 34, 35]}], BinarySerialize[na][[5 ;;]]]]
realArray[na_, _] := na

(* === UOp graph constructors === *)

(* A term-like argument is anything ttermRaw packs (a TTerm, an internal TKernel); a bare integer
   would be read as a raw packed word, so it is not one. *)
termLikeQ[_Integer] := False
termLikeQ[x_] := IntegerQ[Quiet[ttermRaw[x]]]
General::term = "`1` is not a THVMLink term or tensor.";

TUOpConst[value_ ? NumericQ, dtype_String : "f32"] /; IntegerQ[dtypeCode[dtype]] := (
    ensureInit[];
    TTerm[$uopConstFn[dtypeCode[dtype], N[value]]]
)
(* a machine real passes to the library as a finite number: thvm_wl_uop_const makes an f32 past its range the infinity *)
TUOpConst[DirectedInfinity[sign : 1 | -1], dtype_String : "f32"] /; IntegerQ[dtypeCode[dtype]] && ! StringMatchQ[dtype, "bool" | (("i" | "u") ~~ DigitCharacter ..)] := (
    ensureInit[];
    TUOpCast[TTerm[$uopConstFn[$DTFp32, sign $MaxMachineNumber]], dtype]
)
TUOpConst[value_, dtype_String : "f32"] := Null /; (Message[TUOpConst::args, value, dtype]; False)
TUOpConst::args = "TUOpConst takes a number and a THVMLink dtype name; `1` with `2` is not one.";

TUOpCast[src_, dtype_String] := (ensureInit[]; TTerm[$uopCastFn[ttermRaw[src], dtypeCode[dtype]]])
TUOpBitcast[src_, dtype_String] := (ensureInit[]; TTerm[$uopBitcastFn[ttermRaw[src], dtypeCode[dtype]]])

(* The library refuses operands whose shapes do not broadcast together, and a reshape, permute or
   expand that does not fit the source: each would read past a buffer.
   The refusal is a message, and the expression stays unevaluated. *)
uopChecked[head_, args_List, raw_] := If[ IntegerQ[raw], raw,
    Message[MessageName[head, "shape"], Sequence @@ (shapeOrArg /@ args)]; $Failed]
shapeOrArg[t_TTerm] := Replace[tUopShape[t], $Failed -> t]
shapeOrArg[x_] := x
General::shape = "`1` and `2` do not fit together: an elementwise operation needs shapes that broadcast together, and a movement operation a shape the source can take.";

(* The src/nn ops (nn_call, docs/NN/nn.md) by name over TTerms (None: an absent bias or weight),
   with their integer and real arguments.  A failed op is head::nn and a Failure.  Empty
   argument lists go as {0} and {0.}: LibraryLink vectors must be typed, and the ops that take
   none ignore them. *)
nnOpId[name_String] := nnOpId[name] = $nnOpFn[name]
nnCall[head_, name_String, ts_List, ints_List : {}, reals_List : {}] := Module[{raw},
    ensureInit[];
    raw = Quiet[$nnFn[nnOpId[name], Replace[ts, {None -> 0, t_ :> ttermRaw[t]}, {1}],
        If[ints === {}, {0}, Round[ints]], If[reals === {}, {0.}, N[reals]]]];
    If[ IntegerQ[raw],
        TTerm[raw],
        thvmFailure[MessageName[head, "nn"], name, shapeOrArg /@ DeleteCases[ts, None]]]
]
General::nn = "The `1` operation does not take arguments of shapes `2`.";

TUOpAdd[a_, b_] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpAdd, {a, b}, Quiet[$uopBinaryFn[$UopAdd, ttermRaw[a], ttermRaw[b]]]]; IntegerQ[r])]
TUOpMul[a_, b_] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpMul, {a, b}, Quiet[$uopBinaryFn[$UopMul, ttermRaw[a], ttermRaw[b]]]]; IntegerQ[r])]
TUOpCmplt[a_, b_] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpCmplt, {a, b}, Quiet[$uopBinaryFn[$UopCmplt, ttermRaw[a], ttermRaw[b]]]]; IntegerQ[r])]
TUOpCmpeq[a_, b_] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpCmpeq, {a, b}, Quiet[$uopBinaryFn[$UopCmpeq, ttermRaw[a], ttermRaw[b]]]]; IntegerQ[r])]

TUOpNeg[a_] := (ensureInit[]; TTerm[$uopUnaryFn[$UopNeg, ttermRaw[a]]])
TUOpRecip[a_] := (ensureInit[]; TTerm[$uopUnaryFn[$UopRecip, ttermRaw[a]]])
TUOpExp2[a_] := (ensureInit[]; TTerm[$uopUnaryFn[$UopExp2, ttermRaw[a]]])
TUOpLog2[a_] := (ensureInit[]; TTerm[$uopUnaryFn[$UopLog2, ttermRaw[a]]])
TUOpSqrt[a_] := (ensureInit[]; TTerm[$uopUnaryFn[$UopSqrt, ttermRaw[a]]])

(* tUopShape gives {} both for a scalar and for a graph over lambda variables, whose shape is unknown
   until application, so only an axis outside a known non-empty shape is refused. *)
TUOpReduce[src_, axis_Integer, kind_String] /; termLikeQ[src] && IntegerQ[reduceKindCode[kind]] &&
        With[{s = tUopShape[src]}, ! ListQ[s] || s === {} || 0 <= axis < Length[s]] := (
    ensureInit[];
    TTerm[$uopReduceFn[reduceKindCode[kind], axis, ttermRaw[src]]]
)
TUOpReduce[src_, axis_Integer, kind_String] := Null /; (Message[TUOpReduce::args, axis, kind, tUopShape[src]]; False)
TUOpReduce::args = "TUOpReduce reduces a tensor along an existing axis with \"SUM\" or \"MAX\"; axis `1` with `2` does not fit shape `3`.";

(* sum_acc_dtype (tinygrad dtype.py:274 + mixin/reduce.py:43): a SUM
   accumulates in least_upper_dtype(dt, float32), i.e. a bf16/f16 input
   is upcast to f32 for the running sum - otherwise a long reduce
   (cIn*kh*kw up to 512*9 on the FLUX VAE) rounds to death in 8-bit
   mantissa - then cast back to the input dtype (mixin/reduce.py:44, the
   half/fp8 result-dtype clause).  f32 / integer inputs are unchanged, so
   an all-f32 reduce (GPT-2 / MNIST default) gets no extra CAST UOP.

   This is `.sum()`'s acc-dtype rule, applied ONCE around a (possibly
   multi-axis) SUM - never per single-axis fold step (that would thrash
   the dtype between every axis).  tSumAxes is the faithful `.sum(axes)`. *)
sumAccDType["bf16" | "f16"] := "f32"
(* An int narrower than 32 bits sums in 32, and the sum stays there. *)
sumAccDType["bool" | "i4" | "i8" | "i16"] := "i32"
sumAccDType["u4" | "u8" | "u16"] := "u32"
sumAccDType[dt_String] := dt
widenInt[t_] := With[{dt = tUopDType[t]}, If[intDTypeQ[dt] && sumAccDType[dt] =!= dt, TUOpCast[t, sumAccDType[dt]], t]]

(* The operands of a product that is summed: an int pair multiplies in 32 bits too. *)
widenPair[a_, b_] := If[intDTypeQ[tUopDType[a]] && intDTypeQ[tUopDType[b]], widenInt /@ {a, b}, {a, b}]

tSumAxes[t_TTerm, axes : {___Integer}] := tSumAxes[t, axes, tUopDType[t]]
(* sum_acc_dtype: accumulate a bf16/f16 SUM in f32 then cast back (tinygrad
   mixin/reduce.py:43, dtype.py:274).  `dt` is the dtype to upcast-from +
   cast-back-to.  The 2-arg form queries `t`, which resolves for a leaf but
   returns a NON-string for a lazy compute term whose dtype the WL-build-time
   query can't resolve (a captured JIT graph - e.g. the conv product xB*wB) -
   pass an explicit RESOLVABLE leaf dtype (the conv weight) in that case.  An
   unresolvable `dt` accumulates in f32 and returns f32 (no bogus cast). *)
tSumAxes[t_TTerm, axes : {___Integer}, dt_] := Module[{acc, body},
    acc = If[StringQ[dt], sumAccDType[dt], "f32"];
    body = If[acc === dt, t, TUOpCast[t, acc]];
    (* reduce high axis first so the lower axis ids stay valid *)
    body = Fold[TUOpReduce[#1, #2, "SUM"] &, body, Reverse @ Sort @ axes];
    If[StringQ[dt] && acc =!= dt && ! intDTypeQ[dt], TUOpCast[body, dt], body]
]

(* === Symbolic-shape (kvar) surface ===
   Build a forward over a runtime-variable dimension so a single materialized
   graph runs at any length without re-lift (tinygrad symbolic shapes).  The
   axis is sized at its upper bound `hi` (buffers / dispatch shape are worst
   case); TKVarSet binds the actual loop bound before TRealize.  Usage messages
   are declared public in THVMLink.wl. *)
TKVarAlloc[lo_Integer, hi_Integer] := (ensureInit[]; $kvarAllocFn[lo, hi])
TKVarHi[vid_Integer] := (ensureInit[]; $kvarHiFn[vid])
TKVarSet[vid_Integer, v_Integer] := (ensureInit[]; $kvarSetRuntimeFn[vid, v])
TSymbolicAxis[t_, axis_Integer, vid_Integer] := (ensureInit[]; TTerm[$markSymbolicAxisFn[ttermRaw[t], axis, vid]])

TUOpReshape[src_, shape_List] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpReshape, {src, shape}, Quiet[$uopReshapeFn[ttermRaw[src], shape]]]; IntegerQ[r])]
TUOpPermute[src_, axes_List] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpPermute, {src, axes}, Quiet[$uopPermuteFn[ttermRaw[src], axes]]]; IntegerQ[r])]
TUOpExpand[src_, shape_List] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TUOpExpand, {src, shape}, Quiet[$uopExpandFn[ttermRaw[src], shape]]]; IntegerQ[r])]
TUOpPad[src_, ranges_List] := (ensureInit[]; TTerm[$uopPadFn[ttermRaw[src], Flatten[ranges]]])
TUOpShrink[src_, ranges_List] := (ensureInit[]; TTerm[$uopShrinkFn[ttermRaw[src], Flatten[ranges]]])

TUOpFlip[src_, axes_List] := With[{mask = Total[2^# & /@ axes]},
    ensureInit[];
    TTerm[$uopFlipFn[ttermRaw[src], mask]]
]

(* Build the BWD projection over a fresh dup-like grad cell holding
   [y, gy].  Returns a TAG_DP1 term with DUP_GRAD_FLAG set on its ext.
   The companion FWD projection (TAG_DP0) at the same loc just reads
   y; the BWD fires the gy-threaded chain rule.  gy must match y's
   shape; TGrad below builds a default ones-at-y.shape seed. *)
TUOpGrad[y_, gy_] := (ensureInit[]; TTerm[$uopGradFn[ttermRaw[y], ttermRaw[gy]]])
TUOpGradWithTarget[y_, gy_, target_] := (ensureInit[]; TTerm[$uopGradWithTargetFn[ttermRaw[y], ttermRaw[gy], ttermRaw[target]]])
TUOpFwd[y_, gy_] := (ensureInit[]; TTerm[$uopFwdFn[ttermRaw[y], ttermRaw[gy]]])

(* Build {fwd, bwd} pair sharing one cell [y, gy].  The dup-like
   discipline: both projections reference the same heap loc, so the
   forward subgraph isn't duplicated. *)
TGradPair[y_, gy_] := With[{bwd = TUOpGrad[y, gy]},
    With[{loc = TTermVal[bwd]},
        {packTerm[0, $TagDP0, $DupGradFlag, loc], bwd}
    ]
]

TUOpLoad[src_] := (ensureInit[]; TTerm[$uopLoadFn[ttermRaw[src]]])

(* Generic transfer to the realize backend (device -1): the legacy
   device-agnostic COPY.  TUOpCopy[src, "metal"|"cpu"] carries an EXPLICIT
   target device in the graph (tinygrad's `.to(device)` / Ops.COPY with a
   DEVICE src), so the node records where its data lives regardless of the
   realize backend. *)
TUOpCopy[src_TTerm] := (ensureInit[]; TTerm[$uopCopyFn[ttermRaw[src], -1]])
TUOpCopy[src_TTerm, device_String] := (ensureInit[]; TTerm[$uopCopyFn[ttermRaw[src], deviceCode[device]]])

(* TDevice[t]: the device t's data lives on ("cpu"/"metal"/...) or None
   for the default.  Ported from tinygrad's UOp.device (uop/ops.py:756). *)
TDevice[t_TTerm] := (ensureInit[]; deviceName[$termDeviceFn[ttermRaw[t]]])

(* TToDevice[t, "metal"|"cpu"]: move t to a device, tinygrad's
   Tensor.to(device).  A lazy graph "lives on" a device iff it is COMPUTED
   there, so this pushes a device-targeted UOP_COPY down to every tensor leaf
   (weights, host inputs, realized tensors); TRealize then routes the whole
   realize to that device and computes the forward there, uploading each leaf
   once.  A single COPY around the root would instead compute the whole graph
   on CPU and move only the result, so to run an imported forward on the GPU
   you just write TToDevice[net[x], "metal"] (no need to wrap the input
   separately).  A bare realized tensor is the degenerate one-leaf upload.
   Mirrors tinygrad's model.to(device) moving the parameters.
   A device whose backend cannot compute (Metal without its default.metallib, a
   device this build lacks) is refused, as tinygrad raises when a device fails to
   open, rather than handing back a tensor that reads zeros. *)
TToDevice::nodev = "Device `1` cannot compute: `2`";
TToDevice[t_TTerm, device_String] := (
    ensureInit[];
    With[{why = $deviceUnavailableFn[deviceCode[device]]},
        If[ why =!= "",
            thvmFailure[TToDevice::nodev, device, why],
            TTerm[$uopToDeviceFn[ttermRaw[t], deviceCode[device]]]]]
)

(* === INDEX-layer UOp constructors ===
   INDEX layer + BUFFER/STORE/AFTER/OPT.  Used by Rewrite.wl and the
   cross-validation .wlt suite to build canonical DAGs (RANGE-based
   matmul, softmax-shape reduces) directly in WL without going
   through Python. *)
TUOpRange[axisId_Integer, axisType_Integer, extent_Integer] := (ensureInit[]; TTerm[$uopRangeFn[axisId, axisType, extent]])

TUOpBuffer[scope_Integer, dtype_Integer, dims_List, instance_Integer : 0] := (ensureInit[]; TTerm[$uopBufferFn[scope, dtype, dims, instance]])

TUOpIndexE[buf_, addr_] := (ensureInit[]; TTerm[$uopIndexEFn[ttermRaw[buf], ttermRaw[addr]]])

(* Wraps the various integer-binary opcodes (UOP_IADD..UOP_IAND).
   Match the names used by py_uop_int_binary callers. *)
TUOpIAdd[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopIAdd, ttermRaw[a], ttermRaw[b]]])
TUOpISub[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopISub, ttermRaw[a], ttermRaw[b]]])
TUOpIMul[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopIMul, ttermRaw[a], ttermRaw[b]]])
TUOpIDiv[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopIDiv, ttermRaw[a], ttermRaw[b]]])
TUOpIMod[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopIMod, ttermRaw[a], ttermRaw[b]]])
TUOpILt[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopILt, ttermRaw[a], ttermRaw[b]]])
TUOpIAnd[a_, b_] := (ensureInit[]; TTerm[$uopIntBinaryFn[$UopIAnd, ttermRaw[a], ttermRaw[b]]])

TUOpIWhere[cond_, t_, e_] := (ensureInit[]; TTerm[$uopIWhereFn[ttermRaw[cond], ttermRaw[t], ttermRaw[e]]])

TUOpInvalid[] := (ensureInit[]; TTerm[$uopInvalidFn[]])

TUOpOpt[target_, kind_Integer, factor_Integer] := (ensureInit[]; TTerm[$uopOptFn[ttermRaw[target], kind, factor]])

TUOpStore[buf_, addr_, value_] := (ensureInit[]; TTerm[$uopStoreFn[ttermRaw[buf], ttermRaw[addr], ttermRaw[value]]])

TUOpAfter[node_, afterNode_] := (ensureInit[]; TTerm[$uopAfterFn[ttermRaw[node], ttermRaw[afterNode]]])

(* Integer constant atom for stride coefficients.  The DAG-side
   classifiers (uop_dag_classify_matmul_shape) pattern-match on
   UOP_CONST(DT_INT32, bits) for IMUL stride coefficients; bare
   TAG_NUM atoms won't match. *)
TUOpIConst[v_Integer] := (ensureInit[]; TTerm[$termIConstFn[v]])

(* TAssign[dst_TEN, src_UOP_or_TEN]: in-place buffer write.  Wnf
   fires it once `src` reduces to a TAG_TEN: backend memcpy of
   src.buf into dst.buf, returns dst.  Used by optimizer loops to
   mutate weight tensors without allocating fresh tids per step.
   Both children share the binary heap layout; reuses $uopBinaryFn
   under opcode $UopAssign. *)
TAssign[dst_, src_] := Module[{r}, TTerm[r] /; (ensureInit[]; r = uopChecked[TAssign, {dst, src}, Quiet[$uopBinaryFn[$UopAssign, ttermRaw[dst], ttermRaw[src]]]]; IntegerQ[r])]

(* TConv2D[input, weights, bias] is defined in NN.wl alongside the
   other neural-network layers. *)

(* TGrad[y, target] / TGrad[y, target, gy]: the user-facing VJP.

   The chain rule threads gy down to each TEN leaf, emitting
   SUP^{leaf_tid}(zero_at_leaf.shape, gy_at_leaf.shape).  To extract
   the per-target gradient we need ONE DUP per distinct leaf-tid in y,
   projecting:
     - MATCH side  for the target's leaf SUP   (= gy, the per-element grad)
     - MISMATCH side for every other leaf SUP  (= zero, no contribution)

   We discover leaf tids by walking y once at construction time and
   nest the DUPs: TDup[t1, ..., TDup[t2, ..., TUOpGrad[y, gy]]] each
   projecting the appropriate side based on whether ti == target.tid.

   Default gy = ones at y's shape.  For scalar y (shape {1}) this is
   just CONST(1.0); for tensor y we EXPAND CONST(1.0) to y's shape so
   the chain rule's adjoint shape transforms (RESHAPE/PERMUTE/etc.)
   land at well-defined ranks. *)
(* uop_leaf_tids (src/uop/leaf_tids.c) is a generic UOP-DAG walk
   that returns the distinct TAG_TEN-leaf tids reachable from a
   root term.  Iterative + visited bitmap, sub-ms even for deep
   graphs.  TGrad / TGradMany are the callers. *)
uopLeafTids[t_TTerm] := (ensureInit[]; Normal @ $uopLeafTidsFn[ttermRaw[t]])
uopLeafTids[_] := {}

(* Default cotangent seed for TGrad: ones at y's shape and dtype.
   CONST is a scalar (shape {1}); EXPAND lifts it to y.shape when
   y is non-scalar.  Dtype matches y's so f64 / f16 / bf16 kernels
   read the seed buffer with the right itemsize; a plain f32 seed
   would bit-misinterpret under f64 (giving e-314 garbage from the
   chain rule's gy * src multiply). *)
gradOnesSeed[y_TTerm] := Module[{shape = tUopShape[y], one},
    one = TUOpConst[1.0, tUopDType[y]];
    If[ListQ[shape] && Length[shape] > 0 && shape =!= {1}, TUOpExpand[one, shape], one]
]

(* Float-dtype TEN leaves reachable from `y`, as TTerms.  thvm TEN
   leaves are buffers (never UOP_CONST), so the tinygrad "non-CONST
   float leaf" filter is just the float-dtype test here.  uopLeafTids
   gives the in-scope leaf tids; the TenDesc table maps each tid to its
   dtype so we can pack the TAG_TEN term and drop the integer ones. *)
$gradFloatCodes := $gradFloatCodes = dtypeCode /@ {"f16", "bf16", "f32", "f64", "fp8e4m3", "fp8e5m2"}
gradFloatLeafTerms[y_TTerm] := Module[{tids, tbl, n},
    tids = uopLeafTids[y];
    tbl = TTensTable[];
    n = Length[tbl];
    Select[Map[packTerm[0, $TagTEN, tbl[[#, 3]], #] &, Select[tids, 1 <= # <= n &]], MemberQ[$gradFloatCodes, TTermExt[#]] &]
]

(* TGrad[y]: PyTorch loss.backward().  Auto-mark every reachable float
   leaf, fire ONE backward walk seeded with ones-at-y (no explicit
   target), and let the C leaf rule (grad_leaf_sup, target == 0 path)
   accumulate each leaf's summed cotangent into its TenDesc.grad.  Read
   back per-tensor with TGradOf (the param.grad analogue).  No
   requires_grad flag: .grad is filled for EVERY in-scope non-CONST
   float leaf (tinygrad spec).  Unmark afterward so a later TGrad over a
   different loss starts from a clean mark set.  Returns y for chaining. *)
TGrad[y_TTerm] := Module[{leaves = gradFloatLeafTerms[y]},
    markGradLeaf /@ leaves;
    TWnf[TUOpGrad[y, gradOnesSeed[y]]];
    markGradLeaf[#, False] & /@ leaves;
    y
]

TGrad[y_ ? termLikeQ, target_TTerm] := TGrad[y, target, gradOnesSeed[y]]
TGrad[y_ ? termLikeQ, target_TTerm, gy_TTerm] := tGradWithLeaves[y, target, gy, uopLeafTids[y]]

(* Shared-leaves form: caller supplies leafTids so the list-form TGrad
   can compute them ONCE per forward graph instead of once per target.
   uopLeafTids walks the full UOP DAG; for an 8-weight LeNet
   that's the dominant per-step cost (13s -> sub-second). *)
tGradWithLeaves[y_, target_TTerm, gy_TTerm, leafTids_List] := (
    (* Target-aware chain rule: leaf rule emits gy at matching tids
       and scalar zero elsewhere: no SUPs, no DUP-nest projection.
       Avoids the exponential cell blow-up in deep DAGs (LeNet:
       10 leafTids x deep forward DAG would require 10 nested
       DUP-SUP commute fires per leaf and cross-product fires).
       Shape padding (when chain rule yields a scalar/sub-shape
       result) lives in C-side interact_grad so the EXPAND+ADD
       wrap is elided when the result already matches target.shape.
       leafTids retained in the signature for caller compatibility
       (the list-form TGrad) but no longer consulted. *)
    TUOpGradWithTarget[y, gy, target]
)

(* List form: d(y)/d(target_i) for every target, returned as a List of
   TTerms in `targets` order.  A single-element list delegates to the
   target-aware unary TGrad; the multi-element form below is the
   requires_grad single walk. *)
TGrad[y_ ? termLikeQ, {target_TTerm}] := {TGrad[y, target]}

(* Multi-target VJP via the auto-grad-all-float-leaves single walk.
   Mark every reachable float leaf, fire ONE target-free backward
   (TUOpGrad, the target==0 cell), and let interact_grad's leaf rule
   accumulate each leaf's summed cotangent into TenDesc.grad (uop_grad.c
   grad_leaf_sup target==0 path).  Read the per-target accumulator back
   via TGradOf for exactly the requested `targets` (tinygrad
   Tensor.gradient[targets]: .grad is filled for all leaves, the
   caller picks which to return).

   The single walk computes every shared intermediate cotangent ONCE and
   threads it to all leaves: a forward value reached by multiple
   backward consumers is one node (grad_fwd_of shares it in non-SUP/DUP
   mode), so the backward stops re-deriving the upstream stack per
   consumer.

   The float leaves are unmarked afterward so the global GRAD_REQ_NCOUNT
   mark state is restored for any later TGrad. *)
TGrad[y_ ? termLikeQ, targets : {__TTerm}] := Module[{leaves, grads},
    leaves = gradFloatLeafTerms[y];
    markGradLeaf /@ leaves;
    TClearGrad /@ leaves; (* fresh grad per walk *)
    TWnf[TUOpGrad[y, gradOnesSeed[y]]]; (* single backward walk *)
    grads = Map[With[{g = TGradOf[#]}, If[MissingQ[g], TZeros[TTensorShape[#], TTensorDType[#]], g]] &, targets];
    markGradLeaf[#, False] & /@ leaves; (* restore global state *)
    grads
]
TGrad[y_, ___] := Null /; (Message[TGrad::args, y]; False)
TGrad::args = "TGrad differentiates a term with respect to a tensor term or a list of them; the arguments with `1` are not that.";

(* TRealize: heap-walk materialize (in-place rewrite UOPs to UOP_KERNELs)
   then TWnf to beta-reduce and fire the kernels.  No UOP_MATERIALIZE
   wrapper; thvm_materialize is invoked directly.  Equivalent to
   TWnf[TMaterialize[expr]] except every CPU buffer alloc'd during
   materialize+wnf that ISN'T reachable from the result tensor's
   producer chain gets freed at exit (per-step buffer-pool boundary).

   Single root: TRealize[expr]      -> one realized TTerm
   Multi-root:  TRealize[{t1, ...}] -> List of realized TTerms
   The list form bundles every root into ONE materialize+wnf pass
   (thvm_realize_many walks the whole bundle in a single thvm_materialize),
   so kernels shared across roots dedup: bufferize_classify sees a node
   reached by multiple roots as multi-consumer and emits it ONCE.  It
   returns the list of N realized roots (pinned TEN handles, via
   term_ctr_n/at), so callers can thread each into downstream expressions.
   Looping TRealize per root instead (TRealize /@) re-emits every shared
   sub-DAG per root: each isolated pass sees its upstream as single-
   consumer and inlines it, paying ~N x the kernels (e.g. the N param
   gradients of one backward, which share the upstream cotangent chain).

   Roots realize in data order, not list order: a root that reads a
   buffer's prior state realizes before another root's TAssign overwrites
   it (tinygrad schedule/__init__.py WAR edges), so in
   TRealize[{TAssign[b, beta * b], f[b]}] f reads the OLD b.  Roots that
   each read what the other overwrites read copies of the old buffers,
   taken first. *)
TRealize[{}] := {}
TRealize[exprs_List] /; AllTrue[exprs, termLikeQ] := Module[{raw, n},
    ensureInit[];
    raw = $realizeManyFn[Developer`ToPackedArray[ttermRaw /@ exprs, Integer]];
    If[raw === 0, Return @ realizeFailure[]];
    n = $termCtrNFn[raw];
    Table[TTerm[$termCtrAtFn[raw, i]], {i, 0, n - 1}]
]
TRealize[expr_] /; termLikeQ[expr] := (ensureInit[]; realizeResult[$realizeFn[ttermRaw[expr]]])
TRealize[expr_] := Null /; (Message[TRealize::term, expr]; False)

realizeResult[0] := realizeFailure[]
realizeResult[raw_] := TTerm[raw]

realizeFailure[] := Failure["TRealize", <|"MessageTemplate" -> $realizeErrorFn[]|>]

(* TMaterialize = direct schedule + kernelize + linearize rewrite,
   no firing.  Useful for inspection (visualize the scheduled DAG
   before dispatch).  The return value is a UOP_KERNEL term whose
   first heap cell is the pre-allocated output TAG_TEN (empty) and
   second cell is a TAG_NUM carrying the KernelEntry id.  Subsequent
   TWnf fires the kernels bottom-up. *)
TMaterialize[expr_] /; termLikeQ[expr] := (ensureInit[]; TTerm[$materializeFn[ttermRaw[expr]]])
TMaterialize[expr_] := Null /; (Message[TMaterialize::term, expr]; False)

(* TKernelCount / TKernelProgramCacheSize / TKernelInfo are defined
   in Kernel.wl alongside the rest of the kernel-introspection surface. *)

(* === TTensorCreate: implicit shape from data ===

   - If `data` is a NumericArray of supported dtype, share its buffer
     via the Shared-NumericArray passing mode (zero copy on CPU).
   - If `data` is a PackedArray or nested list of reals, we can't
     share directly (Mathematica's PackedArray isn't exposed via the
     NumericArray ABI); lift it to a NumericArray first.  The
     conversion is one internal copy; once in NumericArray form the
     subsequent C-side wrap is zero copy.
   - Shape and dtype are inferred from `data`; callers who want to
     override either should use the explicit `TTensor[shape, data,
     dtype]` form. *)

(* Detect the NumericArray subtype we can consume directly. *)
$sharedNATypes = {
    "Real32",
    "Real64",
    "Integer8",
    "UnsignedInteger8",
    "Integer16",
    "UnsignedInteger16",
    "Integer32",
    "UnsignedInteger32",
    "Integer64",
    "UnsignedInteger64"
};

asSharableNA[na_NumericArray] /; MemberQ[$sharedNATypes, NumericArrayType[na]] := na
asSharableNA[na_NumericArray] := NumericArray[Normal[na], "Real32"]

(* A list (possibly nested), shape kept: integers are i32, anything else f32.  The list is packed
   first: NumericArray copies a packed array in one pass, where a kernel may convert an unpacked list
   element by element (15 s for 512 by 2560 on the v2 kernel).  A list that does not pack, as one
   with a rational, goes as it is. *)
asSharableNA[data_List] := With[{packed = Developer`ToPackedArray[data]},
    NumericArray[packed,
        If[ If[Developer`PackedArrayQ[packed], IntegerQ[Min[packed]], AllTrue[Flatten[{data}], IntegerQ]],
            "Integer32",
            "Real32"
        ]]
]

(* dtype label -> NumericArray storage type.  Default (no dtype
   given) means "infer from data": IntegerQ -> i32, otherwise f32.
   Byte-aligned integer dtypes map directly; the float and FP8
   families ride on raw-bytes carriers. *)
naTypeFor["bool"] := "UnsignedInteger8"
naTypeFor["i8"] := "Integer8"
naTypeFor["u8"] := "UnsignedInteger8"
naTypeFor["i16"] := "Integer16"
naTypeFor["u16"] := "UnsignedInteger16"
naTypeFor["i32"] := "Integer32"
naTypeFor["u32"] := "UnsignedInteger32"
naTypeFor["i64"] := "Integer64"
naTypeFor["u64"] := "UnsignedInteger64"
naTypeFor["f16"] := "UnsignedInteger16" (* raw bytes carrier *)
naTypeFor["bf16"] := "UnsignedInteger16" (* raw bytes carrier *)
naTypeFor["f32"] := "Real32"
naTypeFor["f64"] := "Real64"
naTypeFor[_] := "Real32"

(* f16 / bf16 round-trip helpers.  Use TRealToFP16 / TRealToBf16 to
   pack a Real list into a NumericArray of raw narrow-float bytes;
   the inverse TFP16ToReal / TBf16ToReal unpacks back to Reals. *)
TRealToFP16[xs_List] := (ensureInit[]; $fp16PackFn[N @ xs, $DTFp16])
TRealToBf16[xs_List] := (ensureInit[]; $fp16PackFn[N @ xs, $DTBf16])
TFP16ToReal[na_NumericArray] := (ensureInit[]; Normal[realArray[$fp16UnpackFn[na, $DTFp16], "f32"]])
TBf16ToReal[na_NumericArray] := (ensureInit[]; Normal[realArray[$fp16UnpackFn[na, $DTBf16], "f32"]])
TRealToFP8E4M3[xs_List] := (ensureInit[]; $fp8PackFn[N @ xs, $DTFp8E4M3])
TRealToFP8E5M2[xs_List] := (ensureInit[]; $fp8PackFn[N @ xs, $DTFp8E5M2])
TFP8E4M3ToReal[na_NumericArray] := (ensureInit[]; Normal[realArray[$fp8UnpackFn[na, $DTFp8E4M3], "f32"]])
TFP8E5M2ToReal[na_NumericArray] := (ensureInit[]; Normal[realArray[$fp8UnpackFn[na, $DTFp8E5M2], "f32"]])
TPackInt4[xs_List] := (ensureInit[]; $int4PackFn[Round @ Flatten[{xs}], $DTInt4])
TPackUInt4[xs_List] := (ensureInit[]; $int4PackFn[Round @ Flatten[{xs}], $DTUInt4])
TUnpackInt4[na_NumericArray, numel_Integer] := (ensureInit[]; $int4UnpackFn[na, $DTInt4, numel])
TUnpackUInt4[na_NumericArray, numel_Integer] := (ensureInit[]; $int4UnpackFn[na, $DTUInt4, numel])

(* Tensor data is a nonempty rectangular array of numbers (a list or a NumericArray). *)
tensorDataQ[na_NumericArray] := Length[Dimensions[na]] >= 1 && Times @@ Dimensions[na] > 0
tensorDataQ[data_] := ArrayQ[data, _, NumericQ] && Length[Dimensions[data]] >= 1 && FreeQ[Dimensions[data], 0]
TTensorCreate::data = "`1` is not tensor data: give a nonempty rectangular array of numbers.";
TTensorCreate::dtype = "`1` is not a THVMLink dtype name.";

TTensorCreate[data_] /; tensorDataQ[data] := (ensureInit[]; TTerm[$tensorFromNAFn[asSharableNA[data]]])

(* Host-pinned tensor: ALWAYS CPU-resident (zero-copy NA wrap) even
   when the active backend is non-CPU.  Pair with TUOpCopy to defer the
   device upload to materialize time.  Used by the TFromNet token-LM
   lift so weights stay host leaves and only the realize device upload
   is lazy. *)
TTensorCreateHost[data_] := (ensureInit[]; TTerm[$tensorFromNAHostFn[asSharableNA[data]]])

TTensorCreate[data_, dtype_String] /; tensorDataQ[data] && IntegerQ[dtypeCode[dtype]] := (
    ensureInit[];
    Module[{na, useTyped, normalized, shape, flatNa, t, logicalShape},
        useTyped = MemberQ[{"f16", "bf16", "fp8e4m3", "fp8e5m2", "i4", "u4", "bool"}, dtype];
        logicalShape = Dimensions[data];
        If[logicalShape === {}, logicalShape = {Length @ Flatten[{data}]}];
        Which[
            (* f16 / bf16: data may already be a packed UnsignedInteger16
               NumericArray, OR a nested list of Reals to be packed
               first.  Packing flattens, so we capture the source
               shape and re-impose it after the round-trip. *)
            (dtype === "f16" || dtype === "bf16") && MatchQ[data, _NumericArray] && NumericArrayType[data] === "UnsignedInteger16",
                na = data,
            dtype === "f16" || dtype === "bf16",
                normalized = If[MatchQ[data, _NumericArray], Normal[data], data];
                shape = Dimensions[normalized];
                flatNa = If[dtype === "f16", TRealToFP16[N @ Flatten[normalized]], TRealToBf16[N @ Flatten[normalized]]];
                na = If[shape === {}, flatNa, NumericArray[ArrayReshape[Normal[flatNa], shape], "UnsignedInteger16"]],
            dtype === "fp8e4m3" || dtype === "fp8e5m2",
                normalized = If[MatchQ[data, _NumericArray], Normal[data], data];
                shape = Dimensions[normalized];
                flatNa = If[dtype === "fp8e4m3", TRealToFP8E4M3[N @ Flatten[normalized]], TRealToFP8E5M2[N @ Flatten[normalized]]];
                na = If[shape === {}, flatNa, NumericArray[ArrayReshape[Normal[flatNa], shape], "UnsignedInteger8"]],
            dtype === "i4" || dtype === "u4",
                normalized = If[MatchQ[data, _NumericArray], Normal[data], data];
                shape = Dimensions[normalized];
                (* Storage: ceil(numel / 2) bytes packed, 1D. *)
                na = If[dtype === "i4", TPackInt4[Round @ Flatten[normalized]], TPackUInt4[Round @ Flatten[normalized]]];
                (* Stash logical shape on the tensor; tensor_from_na_typed
                   keeps the byte-flat NA shape, but TTensorShape returns
                   the logical shape we set after alloc.  Re-impose by
                   reshaping the freshly-allocated tensor's view below. *)
                ,
            (* Default int / float path: coerce through the NA carrier. *)
            True,
                normalized = If[MatchQ[data, _NumericArray], Normal[data], Developer`ToPackedArray[data]];
                na = NumericArray[normalized, naTypeFor[dtype]]
        ];
        If[ useTyped,
            TTerm[$tensorFromNATypedFn[na, dtypeCode[dtype], logicalShape]],
            TTerm[$tensorFromNAFn[na]]
        ]
    ])

TTensorCreate[data_, dtype_String] /; tensorDataQ[data] := Null /; (Message[TTensorCreate::dtype, dtype]; False)
TTensorCreate[data_, ___] /; ! tensorDataQ[data] := Null /; (Message[TTensorCreate::data, data]; False)

(* The op of a UOP term; a grad projection (DP0/DP1 with DUP_GRAD_FLAG) is "GRAD", and any other
   term is named by its tag ("TEN" for a tensor leaf), not by its ext field read as an opcode. *)
TUOpKind[u_] := With[{tag = TTermTag[u], ext = TTermExt[u]},
    Which[
        tag === $TagUOP, Lookup[$uopNames, ext, "UOP?" <> ToString[ext]],
        MemberQ[{$TagDP0, $TagDP1}, tag] && BitAnd[ext, $DupGradFlag] =!= 0, "GRAD",
        True, TTagName[tag]]]

TUOpSrcs[u_] := With[{loc = TTermVal[u], op = TTermExt[u]},
    With[{n = Switch[op, $UopKernel, 2, $UopAdd | $UopMul | $UopCmplt | $UopCmpeq, 2, _, 1]},
        Table[THeapRead[loc + i], {i, 0, n - 1}]
    ]
]

(* === numerical UpValues ===

   Let users write ordinary WL arithmetic against tensor terms and
   have it build UOp graphs without any manual TUOpAdd/TUOpMul
   sprinkling.  Only fires when at least one side is a
   tensor-shaped TTerm (tensorTermQ); IC combinator terms are left
   alone.

   Scalars on the other side get lifted to UOP_CONST with the
   broadcasting dtype.  Variadic Plus/Times folds pairwise so
   an `a + b + c` becomes `TUOpAdd[TUOpAdd[a, b], c]`. *)

pairFold[op_, args_List] := Fold[op, First[args], Rest[args]]

(* Frontend pre-broadcast: each operand of an elementwise binop is reshaped to the common rank
   (leading 1s) and EXPAND'd to the common shape BEFORE the binop UOP is constructed, scalars
   lifted from a host-side numeric included.  Same architectural slot as tinygrad's
   `Tensor._broadcasted` (tinygrad/tensor.py:3554-3571): both
   operands of an elementwise binop are normalised to a common
   shape at term-construction time, so the UOP graph downstream
   is rank-matched from the start.

   Without it, MUL[t:{N}, scalar:{1}] would fall to the
   elementwise numel-cycle broadcast, which produces a DIFFERENT
   KProgOp[] than the rank-matched form.  The kernel-program-
   cache hashes on KProgOp[] bytes, so the unbroadcasted form
   misses on every call (~60 ms cold-clang-JIT cost) while the
   pre-broadcasted form caches to ~0.1 ms.

   Why frontend, not a UOP-rewriting pass: a rewriter would walk
   every elementwise op + insert EXPAND post-hoc; the frontend
   does it once at construction.  Why not in the kernel codegen
   itself: same KProgOp[] hash divergence; the cache would still
   need a frontend-level normalisation upstream.  Tinygrad makes
   the same choice. *)
broadcastTo[t_TTerm, target_List] := With[{s = tUopShape[t]},
    Which[
        ! ListQ[s] || s === target, t,
        Times @@ s === 1, TUOpExpand[t, target],
        True, With[{p = PadLeft[s, Length[target], 1]},
            With[{reshaped = If[p === s, t, TUOpReshape[t, p]]},
                If[p === target, reshaped, TUOpExpand[reshaped, target]]]]]]
broadcastTo[other_, _] := other

(* numpy-style broadcast of a set of shapes (tinygrad tensor.py _broadcast_shape): right-align,
   pad missing leading axes with 1; on each axis the sizes are equal or 1, and the common size
   is their maximum.  Incompatible shapes give General::bcast and $Failed.  The common shape of
   an elementwise binop; using the FIRST operand's shape is wrong when a later operand outranks
   it (e.g. a rank-0 scalar reduce result like TDot combined with a shape-{1} target). *)
broadcastShapes[shapes : {___List}] := Module[{maxr, padded, target},
    maxr = Max[Append[Length /@ shapes, 0]];
    If[ maxr === 0,
        {},
        padded = (s |-> PadLeft[s, maxr, 1]) /@ shapes;
        target = MapThread[Max, padded];
        If[ AllTrue[padded, p |-> And @@ MapThread[#1 === 1 || #1 === #2 &, {p, target}]],
            target,
            Message[General::bcast, shapes]; $Failed]]
]
General::bcast = "Shapes `1` cannot be broadcast together: on each axis, counted from the last, the sizes must be equal or 1.";

(* dtype precision rank for the Plus/Times operand ordering below. *)
dtypePrecRank[dt_String] := Replace[dt, {"f64" -> 4, "f32" -> 3, "f16" -> 2, "bf16" -> 2, _ -> 1}]

(* Order the operands of a commutative binop so the highest-precision operand is
   folded first.  Plus/Times are Orderless, so WL canonicalises the TTerm
   operands before this UpValue fires; the per-op output dtype inherits from
   src[0] (term_dtype_in), so without a reorder a mixed f32 * bf16 would take the
   dtype of whichever TTerm happened to sort first and could come out bf16,
   silently bit-misinterpreting the bf16-native path.  Folding the highest
   precision first promotes the result to that dtype (numpy / tinygrad type
   promotion): f32 * bf16 -> f32, with the bf16 operand read and up-promoted in
   the kernel.  Reordering is safe because the op is commutative. *)
precOrder[terms_List] := SortBy[terms, -dtypePrecRank[tUopDType[#]] &]

TTerm /: Plus[t_TTerm ? tensorTermQ, rest__] := Module[{lifted, allTerms, targetShape},
    lifted = (r |-> liftNumeric[r, scalarDType[t, r]]) /@ {rest};
    allTerms = precOrder[promoteMixed[Prepend[lifted, t]]];
    targetShape = broadcastShapes[tUopShape /@ allTerms];
    pairFold[TUOpAdd, (x |-> broadcastTo[x, targetShape]) /@ allTerms] /; targetShape =!= $Failed
]

TTerm /: Times[t_TTerm ? tensorTermQ, rest__] := Module[{lifted, allTerms, targetShape},
    lifted = (r |-> liftNumeric[r, scalarDType[t, r]]) /@ {rest};
    allTerms = precOrder[promoteMixed[Prepend[lifted, t]]];
    targetShape = broadcastShapes[tUopShape /@ allTerms];
    pairFold[TUOpMul, (x |-> broadcastTo[x, targetShape]) /@ allTerms] /; targetShape =!= $Failed
]

TTerm /: Minus[t_TTerm ? tensorTermQ] := TUOpNeg[t]

TTerm /: Power[t_TTerm ? tensorTermQ, Rational[1, 2]] := TUOpSqrt[ensureFloat[t]]
TTerm /: Power[t_TTerm ? tensorTermQ, -1] := TUOpRecip[ensureFloat[t]]
(* Integer exponent n >= 1: expand to repeated multiplication.  Required
   so plain WL `t^3` (e.g. inside an ElementwiseLayer's GELU function
   body) lowers to a TTerm chain rather than staying as Power[TTerm, 3].
   No bespoke UOP_POW; the chain is folded MUL ops the existing path
   already handles. *)
TTerm /: Power[t_TTerm ? tensorTermQ, n_Integer ? Positive] := Fold[TUOpMul[#1, t] &, t, ConstantArray[t, n - 1]]

TTerm /: Sqrt[t_TTerm ? tensorTermQ] := TUOpSqrt[ensureFloat[t]]
TTerm /: Tanh[t_TTerm ? tensorTermQ] := TTanh[t]

(* Exp / Log: route through the EXP2 / LOG2 primitives via the
   constant log2(e) / ln(2) factors.  Mirror the tExp / TLog helpers
   in NN.wl but exposed on the standard WL function names so callers
   write `Exp[x]` / `Log[x]` against a TTerm naturally. *)
TTerm /: Exp[t_TTerm ? tensorTermQ] := With[{x = ensureFloat[t]}, TUOpExp2[TUOpMul[x, TUOpConst[N[Log2[E]], tUopDType[x]]]]]
TTerm /: Log[t_TTerm ? tensorTermQ] := With[{x = ensureFloat[t]}, TUOpMul[TUOpLog2[x], TUOpConst[N[Log[2]], tUopDType[x]]]]

(* Total's levels as the Wolfram Language's: Total[t] sums the outermost
   level, Total[t, n] the levels 1 through n, Total[t, {n}] level n
   alone and Total[t, {m, n}] levels m through n (the runtime's axes
   count from 0).  Total[t, All] sums every axis to a scalar via
   repeated reductions. *)
TTerm /: Total[t_TTerm ? tensorTermQ] := TUOpReduce[widenInt[t], 0, "SUM"]
TTerm /: Total[t_TTerm ? tensorTermQ, 1] := TUOpReduce[widenInt[t], 0, "SUM"]
TTerm /: Total[t_TTerm ? tensorTermQ, n_Integer ? Positive] := tSumAxes[t, Range[0, Min[n, Length[tUopShape[t]]] - 1]]
TTerm /: Total[t_TTerm ? tensorTermQ, {n_Integer ? Positive}] := TUOpReduce[widenInt[t], n - 1, "SUM"]
TTerm /: Total[t_TTerm ? tensorTermQ, {m_Integer ? Positive, n_Integer ? Positive}] := tSumAxes[t, Range[m - 1, n - 1]]
(* Total[t, All] sums every axis to a scalar - a `.sum()` over all axes,
   so it carries the sum_acc_dtype f32 accumulation (tSumAxes). *)
TTerm /: Total[t_TTerm ? tensorTermQ, All] := tSumAxes[t, Range[0, Length[tUopShape[t]] - 1]]

TTerm /: Less[a_TTerm ? tensorTermQ, b_] := lessThan[a, b]
TTerm /: Less[a_, b_TTerm ? tensorTermQ] := lessThan[a, b]

(* === Movement / linalg UpValues =============================
   Idiomatic WL forms route to existing TUOp* / T* primitives so
   user code reads as ordinary Mathematica rather than a soup of
   T-prefixed builders.

   - Transpose[t]        -> reverse-axis permute
   - Transpose[t, perm]  -> general permute (1-indexed -> 0-indexed)
   - Dot[a, b]           -> TDot (vec.vec) / TMatVec (mat.vec, vec.mat) /
                            TMatMul (mat.mat + batched)
   - ArrayReshape[t, sh] -> TUOpReshape *)

TTerm /: Transpose[t_TTerm ? tensorTermQ] := With[{rank = Length @ tUopShape[t]},
    TUOpPermute[t, Reverse @ Range[0, rank - 1]]]
TTerm /: Transpose[t_TTerm ? tensorTermQ, perm_List] := TUOpPermute[t, perm - 1]

TTerm /: Dot[a_TTerm ? tensorTermQ, b_TTerm ? tensorTermQ] := With[{ra = Length @ tUopShape[a], rb = Length @ tUopShape[b]},
    Which[
        ra === 1 && rb === 1, TDot[a, b], (* inner product -> scalar *)
        ra === 2 && rb === 1, TMatVec[a, b], (* matrix . vector -> {m} *)
        ra === 1 && rb === 2, TMatVec[Transpose[b], a], (* vector . matrix -> {n} *)
        True, TMatMul[a, b]]] (* matrix . matrix (+ batched) *)

TTerm /: ArrayReshape[t_TTerm ? tensorTermQ, shape_List] := TUOpReshape[t, shape]

(* Part[t, specs..]: numpy-style slicing of a TTerm, routed to TUOpShrink
   (0-indexed half-open ranges) plus a reshape that drops the axes indexed by a
   bare integer.  Each per-axis spec is All (whole axis), an integer k (1-indexed
   like WL, or negative from the end; the axis is dropped), or a span a;;b /
   a;; / ;;b / ;; (1-indexed inclusive, negative-from-end, All = end).  Fewer
   specs than the rank leave trailing axes whole.  Stepped spans (a;;b;;c) are
   not supported.  This is what lets slicing read as t[[All, 1;;h, ;;d/2]]
   instead of a raw TUOpShrink. *)
partAxisRange[spec_, dim_] := Replace[spec, {
    All :> {{0, dim}, False},
    k_Integer :> With[{lo = If[k < 0, dim + k, k - 1]}, {{lo, lo + 1}, True}],
    Span[a_, b_, 1] | Span[a_, b_] :> {
        {Replace[a, {All | 1 -> 0, ai_Integer :> If[ai < 0, dim + ai, ai - 1]}],
         Replace[b, {All -> dim, bi_Integer :> If[bi < 0, dim + bi + 1, bi]}]},
        False
    },
    _ :> (Message[Part::partw, spec, dim]; {{0, dim}, False})
}]

TTerm /: Part[t_TTerm ? tensorTermQ, specs__] := Module[
    {shape = tUopShape[t], sp = {specs}, padded, perAxis, ranges, keep, shr},
    padded = Join[sp, ConstantArray[All, Length[shape] - Length[sp]]];
    perAxis = MapThread[partAxisRange, {padded, shape}];
    ranges = perAxis[[All, 1]];
    keep = ! # & /@ perAxis[[All, 2]]; (* drop integer-indexed axes *)
    shr = TUOpShrink[t, ranges];
    If[And @@ keep, shr, TUOpReshape[shr, Pick[#2 - #1 & @@@ ranges, keep]]]
]

(* Concatenate equal-rank TTerms along a 1-indexed axis.  thvm has no CAT
   opcode, so each operand is placed in its slice of the output via TUOpPad and
   the slices summed (the headStitch idiom).  This is what TUOpPad/fold-add
   concatenation should read as. *)
tCatAxis[xs_List, ax_Integer] := Module[{rank, widths, offsets, total},
    rank = Length @ tUopShape @ First @ xs;
    widths = tUopShape[#][[ax]] & /@ xs;
    offsets = Prepend[Accumulate[Most[widths]], 0];
    total = Total[widths];
    pairFold[TUOpAdd, MapThread[{t, off, w} |-> TUOpPad[t, Table[If[a === ax, {off, total - off - w}, {0, 0}], {a, rank}]], {xs, offsets, widths}]]
]

(* Join[a, b, ..]: concatenate TTerms along axis 1 (WL's Join level), or along a
   trailing integer level: Join[a, b, 2] joins on axis 2.  Mirrors WL Join over
   the lazy graph. *)
TTerm /: Join[a_TTerm ? tensorTermQ, rest___] := With[{args = {a, rest}},
    If[IntegerQ[Last[args]], tCatAxis[Most[args], Last[args]], tCatAxis[args, 1]]]

(* ArrayReduce[Total, t, axes]: SUM-reduce the given 1-indexed axes,
   highest first so the remaining axis indices stay valid as each one
   collapses.  Total[t] / Total[t, axis] above cover the all-axis and
   single-axis cases; this is the explicit multi-axis form. *)
TTerm /: ArrayReduce[Total, t_TTerm ? tensorTermQ, axes_] := Fold[TUOpReduce[#1, #2 - 1, "SUM"] &, widenInt[t], Reverse @ Sort @ DeleteDuplicates @ Flatten @ {axes}]

(* Normal[t]: read the realized tensor's data back as an ordinary nested
   list of VALUES, so `Normal @ TRealize @ expr` stands in for
   `Normal @ TTensorData @ TRealize @ expr`.  TTensorData returns the raw
   storage NumericArray (Real32 for f32, but raw UBit16 words for bf16/f16
   and raw bytes for fp8, which WL has no native type for); Normal decodes
   those narrow float dtypes to Reals via the TBf16ToReal / TFP16ToReal /
   TFP8*ToReal unpackers so the readback yields the actual values, not the
   storage words.  f32/f64/int dtypes pass through Normal[TTensorData[t]]
   unchanged.  Callers that genuinely want the raw words (the safetensors
   round-trip, a host-side embedding gather) call TTensorData explicitly. *)
TTerm /: Normal[t_TTerm ? tensorTermQ] := decodeReadback[TTensorDType[t], TTensorData[t]]

decodeReadback["bf16", na_NumericArray] := ArrayReshape[TBf16ToReal[na], Dimensions[na]]
decodeReadback["f16", na_NumericArray] := ArrayReshape[TFP16ToReal[na], Dimensions[na]]
decodeReadback["fp8e4m3", na_NumericArray] := ArrayReshape[TFP8E4M3ToReal[na], Dimensions[na]]
decodeReadback["fp8e5m2", na_NumericArray] := ArrayReshape[TFP8E5M2ToReal[na], Dimensions[na]]
decodeReadback[_, na_] := Normal[na]

(* Dimensions[t]: the lazy (graph-time) shape - the same list tUopShape
   returns, on the standard WL name so callers write `Dimensions[t]` instead
   of reaching for the internal shape helper.  Works on an unrealized graph
   (no realize), kvar-dim aware. *)
TTerm /: Dimensions[t_TTerm ? tensorTermQ] := tUopShape[t]

(* Layer-call UpValues: `Layer[opts][t_TTerm]` is still a TTerm
   UpValue, TagSetDelayed on TTerm, with the layer bound as
   `l_SoftmaxLayer` so we can read its options.  WL's "Level"
   parameter is 1-indexed; thvm's TSoftmax is 0-indexed. *)
TTerm /: l_SoftmaxLayer[t_TTerm ? tensorTermQ] := TSoftmax[t, NetExtract[l, "Parameters"]["Level"] - 1]

(* Set on a literal-TTerm LHS rewrites in place: realises src into a
   fresh TenDesc, memcpys those bytes into dst's backing buffer.  dst
   keeps its TenDesc id (so any caller still holding it sees the new
   contents).  Only fires when the LHS is the literal TTerm form:
   `Set[m, src]` where m is a Symbol whose VALUE is a TTerm doesn't
   match, because Set holds the LHS unevaluated.  Use one of:

       TSet[dst, src]                  (* preferred: short, evaluates dst *)
       Evaluate[dst] = src             (* forces dst to its TTerm value *)

   to invoke this without literally typing out the TTerm form. *)
TTerm /: Set[t_TTerm, src_] := TSet[t, src]

(* TSet[dst, src]: in-place buffer write.  Evaluates dst (so callers
   can pass a Module-bound symbol) before dispatching the literal-form
   TAssign + TRealize.  Returns dst so chains compose. *)
(* The source is a term with dst's element count. *)
tSetSourceOkQ[dst_, src_] := termLikeQ[src] && With[{sd = tUopShape[dst], ss = tUopShape[src]},
    ! ListQ[sd] || ! ListQ[ss] || Times @@ ss === Times @@ sd]
TSet[dst_TTerm, src_] /; tSetSourceOkQ[dst, src] := (TRealize[TAssign[dst, src]]; dst)
TSet[dst_TTerm, src_] := Null /; (Message[TSet::src, src, tUopShape[dst]]; False)
TSet::src = "TSet writes a term with the destination's number of elements (shape `2`); `1` is not one.";

(* TSetData[dst, na]: in-place host upload.  Writes the NumericArray's
   bytes straight into dst's existing buffer via tensor_write_na, with
   NO fresh TenDesc and no ASSIGN graph: the fast per-step feed path.
   `asSharableNA` lifts a plain list / PackedArray to a NumericArray
   first (one copy), matching TTensorCreate's input handling so dtype
   inference is consistent.  Returns dst. *)
TSetData[dst_TTerm, na_] := (
    ensureInit[];
    $tensorWriteNAFn[TTermVal[dst], asSharableNA[na]];
    dst
)

End[];

EndPackage[];
