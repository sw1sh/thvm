(* ::Package:: *)
(* Builtins.wl - the Wolfram Language's own functions on a tensor, beside the sums, products and
   reshapes of Tensor.wl: powers, elementwise functions, comparisons, statistics and list
   operations.  Each builds a lazy graph, by the formula of tinygrad's method where it has one
   (citations are to 3f62a5df).

   A TTerm is an expression of three arguments, and a list function without a form here acts on
   those: Take[t, 2] gave t itself, First[t] gave 0.  So every list function either has a form or
   is in $firstArgument / $secondArgument, which give a message and a Failure.

   The form of f is tensorForm[f][args], here and in Tensor.wl.  One rule of TTerm applies them all
   (installTensorForms): the kernel tries every rule of TTerm on every call with a TTerm among its
   arguments, this paclet's own calls included, and a rule for each function here made a graph 1.6
   times as slow to build. *)

BeginPackage["WolframInstitute`THVMLink`", {"GeneralUtilities`"}];

Begin["`Private`"];

TTerm::nofun = "`1` has no form for a tensor; apply it to the values, Normal[TRealize[t]].";
TTerm::spec = "`1` of a tensor of shape `2` does not take `3`.";
refuseSpec[f_, t_, args___] := thvmFailure[TTerm::spec, f, tUopShape[t], {args}]

(* What may stand beside a tensor in a comparison or a maximum. *)
operandQ[_TTerm | DirectedInfinity[1 | -1]] := True
operandQ[x_] := realNumberQ[x] || arrayOperandQ[x]
realNumberQ[x_] := NumericQ[x] && Head[N[x]] =!= Complex

constLike[t_, v_] := broadcastTo[TUOpConst[v, tUopDType[t]], tUopShape[t]]
tensorRank[t_] := Length[tUopShape[t]]

(* f[x], an int x in f32, and a half-precision x computed in f32 and rounded once. *)
inFloat32[f_][x_] := With[{d = tUopDType[x]},
    If[ MemberQ[{"f16", "bf16", "fp8e4m3", "fp8e5m2"}, d],
        TUOpCast[f[TUOpCast[x, "f32"]], d],
        f[ensureFloat[x]]]]

(* === powers === *)

tensorForm[Power][t_TTerm ? tensorTermQ, r_] /; realNumberQ[r] := numberPower[t, r]
tensorForm[Power][t_TTerm ? tensorTermQ, u_TTerm ? tensorTermQ] := tensorPower[t, u]
tensorForm[Power][E, t_TTerm ? tensorTermQ] := Exp[t]
tensorForm[Power][b_, t_TTerm ? tensorTermQ] /; realNumberQ[b] := With[{x = ensureFloat[t]}, tensorPower[TUOpConst[b, tUopDType[x]], x]]

(* A whole power is repeated multiplication, in the tensor's own dtype; the reciprocal of one is
   taken in float, where an int base would overflow. *)
numberPower[t_, 0] := constLike[t, 1]
numberPower[t_, 1/2] := TUOpSqrt[ensureFloat[t]]
numberPower[t_, -1/2] := nnCall[Power, "rsqrt", {ensureFloat[t]}]
numberPower[t_, -1] := TUOpRecip[ensureFloat[t]]
numberPower[t_, n_Integer ? Positive] := Fold[TUOpMul[#1, t] &, t, ConstantArray[t, n - 1]]
numberPower[t_, n_Integer] := TUOpRecip[numberPower[ensureFloat[t], -n]]
numberPower[t_, r_] := With[{x = ensureFloat[t]}, tensorPower[x, TUOpConst[r, tUopDType[x]]]]
tensorForm[Surd][t_TTerm ? tensorTermQ, n_Integer ? Positive] := If[OddQ[n], Sign[t] * Abs[t]^(1 / n), t^(1 / n)]
tensorPower[b_, e_] := nnCall[Power, "pow", ensureFloat /@ {b, e}]

(* === elementwise === *)

floatUnary[op_, x_] := TTerm[$uopUnaryFn[op, ttermRaw[ensureFloat[x]]]]

(* Toward zero through an int cast; a float past 2^mantissa is whole already, and an infinity or
   NaN is itself (mixin/elementwise.py:469-477). *)
$mantissaBits = <|"f64" -> 52, "f32" -> 23, "bf16" -> 7, "f16" -> 10, "fp8e4m3" -> 3, "fp8e5m2" -> 2|>
towardZero[x_] := With[{d = tUopDType[x]},
    If[ intDTypeQ[d],
        x,
        With[{bits = $mantissaBits[d]},
            TWhere[Abs[x] < 2.^bits, TUOpCast[TUOpCast[x, If[bits > 30, "i64", "i32"]], d], x]]]]
floorOf[x_] := If[intDTypeQ[tUopDType[x]], x, With[{b = towardZero[x]}, TWhere[x < b, b - 1, b]]]
(* Half to even, mixin/elementwise.py:888-897; a whole x is itself, where x + 0.5 may round. *)
roundEven[x_] := If[ intDTypeQ[tUopDType[x]],
    x,
    With[{whole = towardZero[x]},
        With[{half = whole / 2},
            TWhere[equalTo[whole, x], x,
                TWhere[equalTo[x > 0, equalTo[towardZero[half], half]], Ceiling[x - 1/2], floorOf[x + 1/2]]]]]]

(* Abramowitz and Stegun 4.4.46, mixin/elementwise.py:929-940: within 2.*^-8. *)
$arcSinCoefficients = {-0.0012624911, 0.0066700901, -0.0170881256, 0.0308918810, -0.0501743046, 0.0889789874, -0.2145988016, N[Pi / 2]}
arcSin[x_] := With[{s = TWhere[x >= 0, constLike[x, 1], -1]},
    With[{a = s * x},
        s * (Pi / 2 - Sqrt[1 - a] * Fold[#1 * a + #2 &, constLike[x, First[$arcSinCoefficients]], Rest[$arcSinCoefficients]])]]

$elementwise = <|
    Abs -> (nnCall[Abs, "abs", {#}] &),
    Sign -> (nnCall[Sign, "sign", {#}] &),
    Sin -> (floatUnary[$UopSin, #] &),
    Cos -> inFloat32[Sin[Pi / 2 - #] &],
    Tan -> inFloat32[Sin[#] / Cos[#] &],
    ArcSin -> inFloat32[arcSin],
    ArcCos -> inFloat32[Pi / 2 - arcSin[#] &],
    ArcTan -> inFloat32[arcSin[# / Sqrt[1 + # * #]] &],
    Sinh -> inFloat32[(Exp[#] - Exp[-#]) / 2 &],
    Cosh -> inFloat32[(Exp[#] + Exp[-#]) / 2 &],
    ArcSinh -> inFloat32[x |-> With[{s = TWhere[x < 0, constLike[x, -1], 1]}, s * Log[s * x + Sqrt[x * x + 1]]]],
    ArcCosh -> inFloat32[Log[# + Sqrt[# * # - 1]] &],
    ArcTanh -> inFloat32[Log[(1 + #) / (1 - #)] / 2 &],
    Erf -> inFloat32[nnCall[Erf, "erf", {#}] &],
    Erfc -> inFloat32[1 - Erf[#] &],
    LogisticSigmoid -> TSigmoid,
    Ramp -> TReLU,
    UnitStep -> (# >= 0 &),
    IntegerPart -> towardZero,
    FractionalPart -> (# - towardZero[#] &),
    Floor -> floorOf,
    Ceiling -> (With[{b = towardZero[#]}, If[intDTypeQ[tUopDType[#]], #, TWhere[b < #, b + 1, b]]] &),
    Round -> roundEven,
    Re -> Identity,
    Conjugate -> Identity,
    Boole -> (maskNot[maskNot[#]] &),
    Not -> maskNot
|>

KeyValueMap[{f, g} |-> (tensorForm[f][t_TTerm ? tensorTermQ] := g[t]), $elementwise];

tensorForm[Clip][x_TTerm] := TClip[x, -1, 1]
tensorForm[Clip][x_TTerm, {lo_, hi_}] := TClip[x, lo, hi]

(* To a multiple of a. *)
Do[
    With[{f = f}, tensorForm[f][t_TTerm ? tensorTermQ, a_] /; realNumberQ[a] := a * f[t / a]],
    {f, {Floor, Ceiling, Round}}]

(* Floored division and its remainder, mixin/elementwise.py:202-259.  An int pair divides as ints:
   C's quotient truncates, so it is one too high where the remainder's sign is not the divisor's. *)
intPairQ[pair_] := AllTrue[pair, intDTypeQ[tUopDType[#]] &]
divideInts[a_, b_] := With[{q = nnCall[Quotient, "binop", {a, b}, {$UopIDiv}], r = nnCall[Mod, "binop", {a, b}, {$UopIMod}]},
    With[{low = TWhere[b < 0, 0 < r, r < 0]}, {q - low, r + low * b}]]
floorDivide[a_, b_] := With[{pair = widenInt /@ comparePair[a, b]}, If[intPairQ[pair], First[divideInts @@ pair], floorOf[Divide @@ pair]]]
floorMod[a_, b_] := With[{pair = widenInt /@ comparePair[a, b]},
    If[intPairQ[pair], Last[divideInts @@ pair], First[pair] - Last[pair] * floorOf[Divide @@ pair]]]

tensorForm[Quotient][t_TTerm ? tensorTermQ, n_ ? operandQ] := floorDivide[t, n]
tensorForm[Quotient][n_ ? operandQ, t_TTerm ? tensorTermQ] := floorDivide[n, t]
tensorForm[Mod][t_TTerm ? tensorTermQ, n_ ? operandQ] := floorMod[t, n]
tensorForm[Mod][n_ ? operandQ, t_TTerm ? tensorTermQ] := floorMod[n, t]
tensorForm[Mod][t_TTerm ? tensorTermQ, n_ ? operandQ, d_ ? operandQ] := floorMod[t - d, n] + d

(* === comparisons ===
   A mask of 1 and 0 in the operands' dtype, tinygrad's elementwise comparison; the Wolfram
   Language leaves a list beside a number unevaluated.  a <= b is the opposite of b < a, as there.
   Two tensors with == are compared as terms (THVMLink.wl), so == and != take a number here. *)

elementwisePair[op_, a_, b_] := With[{pair = comparePair[a, b]},
    With[{shape = Quiet[broadcastShapes[tUopShape /@ pair]]},
        If[shape === $Failed, thvmFailure[TTerm::bcast, tUopShape /@ pair], op @@ (broadcastTo[#, shape] & /@ pair)]]]
lessThan[a_, b_] := elementwisePair[TUOpCmplt, a, b]
equalTo[a_, b_] := elementwisePair[TUOpCmpeq, a, b]
maskNot[m_] := equalTo[m, 0]

$comparisons = <|
    Less -> lessThan,
    Greater -> (lessThan[#2, #1] &),
    LessEqual -> (maskNot[lessThan[#2, #1]] &),
    GreaterEqual -> (maskNot[lessThan[#1, #2]] &)
|>

(* A chain a < b < c is the product of its links. *)
chainMask[links_List] := Times @@ Replace[links, {True -> 1, False -> 0}, {1}]

KeyValueMap[{f, g} |-> (
    tensorForm[f][a_TTerm ? tensorTermQ, b_ ? operandQ] := g[a, b];
    tensorForm[f][a_ ? operandQ, b_TTerm ? tensorTermQ] := g[a, b];
    tensorForm[f][a___, t_TTerm ? tensorTermQ, b___] /; Length[{a, b}] > 1 := chainMask[f @@@ Partition[{a, t, b}, 2, 1]]
), $comparisons];

tensorForm[Inequality][a___, t_TTerm ? tensorTermQ, b___] := With[{args = {a, t, b}},
    chainMask[Table[args[[i + 1]][args[[i]], args[[i + 2]]], {i, 1, Length[args] - 2, 2}]]]

tensorForm[Equal][t_TTerm ? tensorTermQ, n_ ? realNumberQ] := equalTo[t, n]
tensorForm[Equal][n_ ? realNumberQ, t_TTerm ? tensorTermQ] := equalTo[t, n]
tensorForm[Unequal][t_TTerm ? tensorTermQ, n_ ? realNumberQ] := maskNot[equalTo[t, n]]
tensorForm[Unequal][n_ ? realNumberQ, t_TTerm ? tensorTermQ] := maskNot[equalTo[t, n]]

(* === reductions === *)

(* A level counted from the front, and the 0-based axes of a level specification: n is the levels 1
   through n, {n} level n, {m, n} the levels m through n. *)
frontLevel[_, Infinity] := Infinity
frontLevel[r_, n_Integer] := If[n < 0, r + 1 + n, n]
levelAxes[r_, All] := Range[0, r - 1]
levelAxes[r_, n_] := levelAxes[r, {1, n}]
levelAxes[r_, {n_}] := levelAxes[r, {n, n}]
levelAxes[r_, {m_, n_}] := Range[Max[frontLevel[r, m], 1], Min[frontLevel[r, n], r]] - 1

tensorForm[Total][t_TTerm ? tensorTermQ, spec : Infinity | _Integer ? Negative | {_Integer ? Negative} | {_Integer, Infinity | _Integer}] :=
    tSumAxes[t, levelAxes[tensorRank[t], spec]]

reduceAxes[head_, kind_, t_, axes_, keep_ : 0, mean_ : 0] := nnCall[head, "reduce", {t}, Join[{reduceKindCode[kind], keep, mean}, axes]]
maxAxes[t_, axes_] := reduceAxes[Max, "MAX", t, axes]
(* min is the max of an order-reversing map (mixin/op.py:496-517): -x, and -1 - x for an int, which
   the least int survives. *)
minAxes[t_, axes_] := With[{x = If[tUopDType[t] === "bool", widenInt[t], t]},
    With[{opposite = If[intDTypeQ[tUopDType[x]], -1 - # &, - # &]}, opposite[maxAxes[opposite[x], axes]]]]
meanAxes[t_, axes_, keep_ : 0] := reduceAxes[Mean, "SUM", t, axes, keep, 1]
(* Over one less than the count, mixin/op.py:523-549. *)
ofVariance[f_][t_, axes_] := With[{n = Times @@ tUopShape[t][[axes + 1]]},
    If[ n > 1,
        inFloat32[x |-> With[{d = x - meanAxes[x, axes, 1]}, f[tSumAxes[d * d, axes] / (n - 1)]]][t],
        refuseSpec[If[f === Sqrt, StandardDeviation, Variance], t, axes + 1]]]

$reductions = <|
    Max -> maxAxes,
    Min -> minAxes,
    Mean -> meanAxes,
    Variance -> ofVariance[Identity],
    StandardDeviation -> ofVariance[Sqrt],
    RootMeanSquare -> ({t, axes} |-> inFloat32[Sqrt[meanAxes[# * #, axes]] &][t])
|>

(* ArrayReduce over some levels at once, and the statistics of a list over its first level. *)
KeyValueMap[{f, g} |-> (
    tensorForm[ArrayReduce][f, t_TTerm ? tensorTermQ, levels : _Integer | {__Integer}] := With[
        {axes = Union[frontLevel[tensorRank[t], #] & /@ Flatten[{levels}]] - 1},
        If[SubsetQ[Range[0, tensorRank[t] - 1], axes], g[t, axes], refuseSpec[ArrayReduce, t, levels]]]
), $reductions];
KeyValueMap[{f, g} |-> (tensorForm[f][t_TTerm ? tensorTermQ] := g[t, {0}]), KeyDrop[$reductions, {Max, Min}]];

(* One tensor alone gives its largest element, and several (or numbers and arrays beside them) are
   compared elementwise, as tinygrad's maximum. *)
tensorForm[Max][t_TTerm ? tensorTermQ] := maxAxes[t, Range[0, tensorRank[t] - 1]]
tensorForm[Min][t_TTerm ? tensorTermQ] := minAxes[t, Range[0, tensorRank[t] - 1]]
tensorForm[Max][a___, t_TTerm ? tensorTermQ, b___] /; AllTrue[{a, b}, operandQ] := Fold[TMaximum, t, {a, b}]
tensorForm[Min][a___, t_TTerm ? tensorTermQ, b___] /; AllTrue[{a, b}, operandQ] := Fold[TMinimum, t, {a, b}]
tensorForm[MinMax][t_TTerm ? tensorTermQ] := {Min[t], Max[t]}

(* The norm of a vector; that of a matrix is its largest singular value, but for "Frobenius". *)
vectorNorm[t_, 1] := Total[Abs[t], All]
vectorNorm[t_, 2] := Sqrt[Total[t * t, All]]
vectorNorm[t_, Infinity] := Max[Abs[t]]
vectorNorm[t_, p_] := Total[Abs[t]^p, All]^(1 / p)
tensorForm[Norm][t_TTerm ? tensorTermQ, p_ : 2] /; tensorRank[t] === 1 && (p === Infinity || realNumberQ[p]) := inFloat32[vectorNorm[#, p] &][t]
tensorForm[Norm][t_TTerm ? tensorTermQ, "Frobenius"] := inFloat32[vectorNorm[#, 2] &][t]
tensorForm[Normalize][t_TTerm ? tensorTermQ] /; tensorRank[t] === 1 := inFloat32[x |-> With[{n = Norm[x]}, x / TWhere[n == 0, constLike[n, 1], n]]][t]

(* Running sums (mixin/op.py:770-791): a window as long as the axis over the axis padded with zeros;
   past 512 elements, one per block of 256 and one over the blocks' last sums. *)
windowSums[x_] := With[{s = tUopShape[x]},
    tSumAxes[
        nnCall[Accumulate, "pool", {TUOpPad[x, Append[ConstantArray[{0, 0}, Length[s] - 1], {Last[s] - 1, 0}]]}, {Last[s], 1, 1}],
        {Length[s]}]]
runningSums[x_] := With[{s = tUopShape[x]},
    If[ Last[s] <= 512,
        windowSums[x],
        With[{lead = Most[s], blocks = Ceiling[Last[s] / 256]},
            Module[{pads = ConstantArray[{0, 0}, Length[s] - 1], sums, before},
                sums = windowSums[TUOpReshape[TUOpPad[x, Append[pads, {256 blocks - Last[s], 0}]], Join[lead, {blocks, 256}]]];
                before = TUOpPad[runningSums[onAxis[sums, Length[s], {255, 256}, Append[lead, blocks]]], Append[pads, {1, 0}]];
                before = onAxis[before, Length[s] - 1, {0, blocks}, Join[lead, {blocks, 1}]];
                onAxis[TUOpReshape[sums + before, Append[lead, 256 blocks]], Length[s] - 1, {256 blocks - Last[s], 256 blocks}]]]]]
tensorForm[Accumulate][t_TTerm ? tensorTermQ] := With[{r = tensorRank[t]},
    TUOpPermute[runningSums[widenInt[TUOpPermute[t, RotateLeft[Range[0, r - 1]]]]], RotateRight[Range[0, r - 1]]]]
tensorForm[Differences][t_TTerm ? tensorTermQ, n : _Integer ? NonNegative : 1] := Nest[x |-> x[[2 ;;]] - x[[;; -2]], t, n]

(* === parts === *)

(* x with 0-based axis k cut to {from, to}, then in the shape given. *)
onAxis[x_, k_, range_] := TUOpShrink[x, ReplacePart[{0, #} & /@ tUopShape[x], k + 1 -> range]]
onAxis[x_, k_, range_, shape_] := TUOpReshape[onAxis[x, k, range], shape]

(* One axis of size n under a Part specification: {{from, to}, dropped}, the 1-based positions of a
   stepped span or an index list, or $Failed for one outside the axis. *)
axisPart[All, n_] := {{0, n}, False}
axisPart[k_Integer, n_] := With[{at = If[k < 0, n + k, k - 1]}, If[0 <= at < n, {{at, at + 1}, True}, $Failed]]
axisPart[Span[a_, b_, 1] | Span[a_, b_], n_] := With[{
    from = Replace[a, {All -> 0, i_Integer :> If[i < 0, n + i, i - 1]}],
    to = Replace[b, {All -> n, i_Integer :> If[i < 0, n + i + 1, i]}]},
    If[IntegerQ[from] && IntegerQ[to] && 0 <= from < to <= n, {{from, to}, False}, $Failed]]
axisPart[spec : Span[_, _, _] | {__Integer}, n_] := With[{p = Quiet[Check[Range[n][[spec]], $Failed]]},
    Which[
        ! VectorQ[p, IntegerQ] || p === {}, $Failed,
        p === Range[First[p], Last[p]], {{First[p] - 1, Last[p]}, False},
        True, p]]
axisPart[_, _] := $Failed

(* x at the positions p of 0-based axis k: with an even step, the first of each block of that size
   (mixin/movement.py:73-126), and any other list a one-hot sum, which the code generator turns into
   a load at the index. *)
atPositions[x_, k_, p_] := With[{steps = Union[Differences[p]], s = tUopShape[x], m = Length[p]},
    If[ MatchQ[steps, {Except[0]}],
        With[{size = Abs[First[steps]], y = onAxis[x, k, MinMax[p] - {1, 0}]},
            With[{z = If[First[steps] < 0, TUOpFlip[y, {k}], y]},
                If[ size === 1,
                    z,
                    onAxis[
                        TUOpReshape[
                            TUOpPad[z, ReplacePart[ConstantArray[{0, 0}, Length[s]], k + 1 -> {0, size - 1}]],
                            Join[Take[s, k], {m, size}, Drop[s, k + 1]]],
                        k + 1, {0, 1}, ReplacePart[s, k + 1 -> m]]]]],
        With[{after = ConstantArray[1, Length[s] - k - 1], n = s[[k + 1]]},
            With[{mask = equalTo[
                TUOpReshape[TTensorCreate[p - 1, "i32"], Join[{m, 1}, after]],
                TUOpReshape[nnCall[Part, "arange", {None}, {dtypeCode["i32"]}, {0, n, 1}], Prepend[after, n]]]},
                TUOpReduce[TWhere[mask, TUOpReshape[x, Insert[s, 1, k + 1]], 0], k + 1, "SUM"]]]]]

(* t[[specs]]: a slice of every axis at once, then the axes with a step or a list, then the axes of
   an integer dropped. *)
tensorPart[head_, t_, specs_List] := With[{shape = tUopShape[t]},
    With[{parts = If[Length[specs] <= Length[shape], MapThread[axisPart, {PadRight[specs, Length[shape], All], shape}], {$Failed}]},
        If[ MemberQ[parts, $Failed],
            refuseSpec[head, t, Sequence @@ specs],
            With[{ranges = MapThread[If[MatchQ[#1, {{_, _}, _}], First[#1], {0, #2}] &, {parts, shape}]},
                With[{cut = Fold[
                    If[VectorQ[parts[[#2]], IntegerQ], atPositions[#1, #2 - 1, parts[[#2]]], #1] &,
                    If[AllTrue[parts, VectorQ[#, IntegerQ] &], t, TUOpShrink[t, ranges]],
                    Range[Length[shape]]]},
                    If[ MemberQ[parts, {_, True}],
                        TUOpReshape[cut, Pick[tUopShape[cut], MatchQ[#, {_, True}] & /@ parts, False]],
                        cut]]]]]]

tensorForm[Part][t_TTerm ? tensorTermQ, specs__] := tensorPart[Part, t, {specs}]
tensorForm[Extract][t_TTerm ? tensorTermQ, position : {__Integer}] := tensorPart[Extract, t, position]

tensorForm[First][t_TTerm ? tensorTermQ, ___] := tensorPart[First, t, {1}]
tensorForm[Last][t_TTerm ? tensorTermQ, ___] := tensorPart[Last, t, {-1}]
tensorForm[Rest][t_TTerm ? tensorTermQ] := tensorPart[Rest, t, {2 ;; All}]
tensorForm[Most][t_TTerm ? tensorTermQ] := tensorPart[Most, t, {1 ;; -2}]

(* The elements Take or Drop leaves on an axis, as a list of positions. *)
keptPositions[f_, n_, spec_] := If[f === Take && spec === All || f === Drop && spec === None, All, Quiet[Check[f[Range[n], spec], $Failed]]]
takeParts[f_, t_, specs_] := If[ Length[specs] > tensorRank[t],
    refuseSpec[f, t, Sequence @@ specs],
    With[{positions = MapThread[keptPositions[f, #1, #2] &, {Take[tUopShape[t], Length[specs]], specs}]},
        If[ AllTrue[positions, # === All || VectorQ[#, IntegerQ] && # =!= {} &],
            tensorPart[f, t, positions],
            refuseSpec[f, t, Sequence @@ specs]]]]
tensorForm[Take][t_TTerm ? tensorTermQ, specs__] := takeParts[Take, t, {specs}]
tensorForm[Drop][t_TTerm ? tensorTermQ, specs__] := takeParts[Drop, t, {specs}]

(* === shape === *)

tensorForm[Length][t_TTerm ? tensorTermQ] := First[tUopShape[t], 0]
tensorForm[ArrayDepth][t_TTerm ? tensorTermQ] := tensorRank[t]
tensorForm[Dimensions][t_TTerm ? tensorTermQ, n_Integer ? NonNegative] := Take[tUopShape[t], UpTo[n]]

tensorForm[Reverse][t_TTerm ? tensorTermQ, levels : _Integer | {__Integer} : 1] := With[{axes = frontLevel[tensorRank[t], #] - 1 & /@ Flatten[{levels}]},
    If[SubsetQ[Range[0, tensorRank[t] - 1], axes], TUOpFlip[t, Union[axes]], refuseSpec[Reverse, t, levels]]]

rotateAxis[x_, {n_, k_}] := With[{size = tUopShape[x][[k]]},
    With[{by = Mod[n, size]},
        If[by === 0, x, tCatAxis[{onAxis[x, k - 1, {by, size}], onAxis[x, k - 1, {0, by}]}, k]]]]
rotateLevels[f_, t_, by_] := If[ Length[by] <= tensorRank[t],
    Fold[rotateAxis, t, Transpose[{If[f === RotateRight, - by, by], Range[Length[by]]}]],
    refuseSpec[f, t, by]]
tensorForm[RotateLeft][t_TTerm ? tensorTermQ, by : _Integer | {__Integer} : 1] := rotateLevels[RotateLeft, t, Flatten[{by}]]
tensorForm[RotateRight][t_TTerm ? tensorTermQ, by : _Integer | {__Integer} : 1] := rotateLevels[RotateRight, t, Flatten[{by}]]

(* Flatten[t, n] joins the first n + 1 levels; {{l1, ..}, ..} makes one level of each list, with the
   levels it does not name after them. *)
tensorForm[Flatten][t_TTerm ? tensorTermQ, n : Infinity | _Integer ? NonNegative : Infinity] := With[{s = tUopShape[t], joined = Min[n + 1, tensorRank[t]]},
    If[joined <= 1, t, TUOpReshape[t, Prepend[Drop[s, joined], Times @@ Take[s, joined]]]]]
tensorForm[Flatten][t_TTerm ? tensorTermQ, levels : {__Integer}] := Flatten[t, {levels}]
tensorForm[Flatten][t_TTerm ? tensorTermQ, levels : {{__Integer} ..}] := With[{named = Join @@ levels, all = Range[tensorRank[t]]},
    If[ SubsetQ[all, named] && DuplicateFreeQ[named],
        With[{groups = Join[levels, List /@ Complement[all, named]]},
            TUOpReshape[TUOpPermute[t, Join @@ groups - 1], Times @@@ (tUopShape[t][[#]] & /@ groups)]],
        refuseSpec[Flatten, t, levels]]]

(* Windows of n along the first axis, m apart. *)
tensorForm[Partition][t_TTerm ? tensorTermQ, n_Integer ? Positive, m : _Integer ? Positive : Automatic] := With[{s = tUopShape[t], r = tensorRank[t]},
    Which[
        n > First[s], refuseSpec[Partition, t, n, m],
        m === Automatic || m === n, With[{count = Quotient[First[s], n]}, onAxis[t, 0, {0, count n}, Join[{count, n}, Rest[s]]]],
        True, TUOpPermute[
            nnCall[Partition, "pool", {TUOpPermute[t, RotateLeft[Range[0, r - 1]]]}, {n, m, 1}],
            Join[{r - 1, r}, Range[0, r - 2]]]]]

(* Elements around t: pairs is {before, after} per axis, where a negative count removes elements. *)
padAxes[head_, t_, pairs_, c_] := With[{s = tUopShape[t]},
    If[ Length[pairs] === Length[s] && Min[Total /@ pairs + s] > 0 && And @@ MapThread[- Min[#1] < #2 &, {pairs, s}],
        With[{inner = If[Min[pairs] < 0, TUOpShrink[t, MapThread[{Max[- #1[[1]], 0], #2 - Max[- #1[[2]], 0]} &, {pairs, s}]], t], around = Map[Max[#, 0] &, pairs, {2}]},
            Which[
                Max[around] === 0, inner,
                TrueQ[c == 0], TUOpPad[inner, around],
                True, TWhere[TUOpPad[constLike[inner, 1], around], TUOpPad[inner, around], c]]],
        refuseSpec[head, t, pairs]]]
tensorForm[ArrayPad][t_TTerm ? tensorTermQ, m_, c_ : 0] := With[{pairs = Replace[m, {
        n_Integer :> ConstantArray[{n, n}, tensorRank[t]],
        {a_Integer, b_Integer} :> ConstantArray[{a, b}, tensorRank[t]],
        l : {{_Integer, _Integer} ..} :> l,
        l : {{_Integer} ..} :> (Join[#, #] & /@ l),
        _ -> $Failed}]},
    If[ListQ[pairs] && realNumberQ[c], padAxes[ArrayPad, t, pairs, c], refuseSpec[ArrayPad, t, m, c]]]
padTo[f_, t_, sizes_, c_] := With[{s = tUopShape[t]},
    If[ VectorQ[sizes, IntegerQ[#] && # > 0 &] && Length[sizes] === Length[s] && realNumberQ[c],
        padAxes[f, t, If[f === PadLeft, {#, 0}, {0, #}] & /@ (sizes - s), c],
        refuseSpec[f, t, sizes, c]]]
tensorForm[PadRight][t_TTerm ? tensorTermQ, n_, c_ : 0] := padTo[PadRight, t, Flatten[{n}], c]
tensorForm[PadLeft][t_TTerm ? tensorTermQ, n_, c_ : 0] := padTo[PadLeft, t, Flatten[{n}], c]

(* An array beside t as a tensor. *)
besideTensor[_, x_TTerm] := x
besideTensor[t_, x_] := liftNumeric[x, scalarDType[t, x]]

(* Tensors and arrays end to end along a level; they agree on every other axis. *)
tensorForm[Join][a___, t_TTerm ? tensorTermQ, b___] := With[{args = {a, t, b}},
    With[{level = If[IntegerQ[Last[args]], Last[args], 1], parts = If[IntegerQ[Last[args]], Most[args], args]},
        If[ AllTrue[parts, MatchQ[#, _TTerm] || arrayOperandQ[#] &],
            With[{xs = promoteMixed[besideTensor[t, #] & /@ parts]},
                If[ 1 <= level <= tensorRank[t] && SameQ @@ (Length[tUopShape[#]] & /@ xs) && SameQ @@ (Delete[tUopShape[#], level] & /@ xs),
                    If[Length[xs] === 1, First[xs], tCatAxis[xs, level]],
                    thvmFailure[TTerm::join, shapeOrArg /@ xs, level]]],
            refuseSpec[Join, t, Sequence @@ DeleteCases[args, t]]]]]
TTerm::join = "Join of tensors of shapes `1` at level `2`: they must agree on every other level.";
asRow[t_, x_] := With[{r = besideTensor[t, If[tensorRank[t] === 1 && realNumberQ[x], {x}, x]]}, TUOpReshape[r, Prepend[Rest[tUopShape[t]], 1]]]
asRowQ[t_, x_] := If[realNumberQ[x], tensorRank[t] === 1, (MatchQ[x, _TTerm] || arrayOperandQ[x]) && MatchQ[If[MatchQ[x, _TTerm], tUopShape[x], Dimensions[x]], Rest[tUopShape[t]] | If[tensorRank[t] === 1, {1}, Nothing]]]
tensorForm[Append][t_TTerm ? tensorTermQ, x_] := If[asRowQ[t, x], Join[t, asRow[t, x]], refuseSpec[Append, t, shapeOrArg[x]]]
tensorForm[Prepend][t_TTerm ? tensorTermQ, x_] := If[asRowQ[t, x], Join[asRow[t, x], t], refuseSpec[Prepend, t, shapeOrArg[x]]]

(* The k-th diagonal of the first two axes: of the d by d block, laid out d + 1 wide, the first
   column (mixin/op.py:527-549). *)
tensorForm[Diagonal][t_TTerm ? tensorTermQ, k_Integer : 0] := With[{s = tUopShape[t]},
    With[{d = If[Length[s] < 2, 0, Min[s[[1]] - Max[- k, 0], s[[2]] - Max[k, 0]]], rest = Drop[s, UpTo[2]]},
        If[ d <= 0,
            refuseSpec[Diagonal, t, k],
            onAxis[
                TUOpReshape[
                    TUOpPad[
                        TUOpReshape[onAxis[onAxis[t, 0, {0, d} + Max[- k, 0]], 1, {0, d} + Max[k, 0]], Prepend[rest, d d]],
                        Prepend[ConstantArray[{0, 0}, Length[rest]], {0, d}]],
                    Join[{d, d + 1}, rest]],
                1, {0, 1}, Prepend[rest, d]]]]]
tensorForm[Tr][t_TTerm ? tensorTermQ] := Switch[tensorRank[t], 1, Total[t], 2, Total[Diagonal[t]], _, refuseSpec[Tr, t]]

(* === products === *)

tensorForm[Dot][t_TTerm ? tensorTermQ, a_ ? arrayOperandQ] := t . besideTensor[t, a]
tensorForm[Dot][a_ ? arrayOperandQ, t_TTerm ? tensorTermQ] := besideTensor[t, a] . t
tensorForm[Inner][Times, a_, t_TTerm ? tensorTermQ, Plus | PatternSequence[]] := a . t
tensorForm[Inner][Times, t_TTerm ? tensorTermQ, a_, Plus | PatternSequence[]] := t . a

(* An elementwise f of every pair: a along the first axes, b along the last. *)
outerPairs[f_, a_, b_] := With[{sa = tUopShape[a], sb = tUopShape[b]},
    f[TUOpReshape[a, Join[sa, ConstantArray[1, Length[sb]]]], TUOpReshape[b, Join[ConstantArray[1, Length[sa]], sb]]]]
$outerFunctions = Times | Plus | Subtract | Divide | Power | Max | Min | Mod | Quotient | Less | Greater | LessEqual | GreaterEqual
tensorForm[Outer][f_, a_TTerm ? tensorTermQ, b_] := If[ MatchQ[f, $outerFunctions] && (MatchQ[b, _TTerm] || arrayOperandQ[b]),
    outerPairs[f, a, besideTensor[a, b]],
    refuseSpec[Outer, a, f]]
tensorForm[Outer][f_, a_ ? arrayOperandQ, b_TTerm ? tensorTermQ] := If[ MatchQ[f, $outerFunctions],
    outerPairs[f, besideTensor[b, a], b],
    refuseSpec[Outer, b, f]]
tensorForm[KroneckerProduct][a_TTerm ? tensorTermQ, b_TTerm ? tensorTermQ] := With[{sa = tUopShape[a], sb = tUopShape[b]},
    Switch[ {Length[sa], Length[sb]},
        {1, 1}, outerPairs[Times, a, b],
        {2, 2}, TUOpReshape[TUOpPermute[outerPairs[Times, a, b], {0, 2, 1, 3}], sa * sb],
        _, refuseSpec[KroneckerProduct, a, sb]]]

(* === what has no rule === *)

(* The functions above with arguments no rule takes, and the list functions with none: the built-in
   would act on the TTerm's three arguments.  A TTerm as an element, as in Insert[list, t, 1], or as
   the function of a Map is not theirs. *)
$firstArgument = {
    Most, Rest, Take, Drop, Reverse, Flatten, Partition, RotateLeft, RotateRight, Append, Prepend, Extract, ArrayPad, PadLeft, PadRight, Diagonal, Tr, Accumulate, Differences,
    Sort, ReverseSort, Ordering, Union, DeleteDuplicates, Riffle, Insert, Delete, ReplacePart, Split, Select
}
Do[With[{f = f}, tensorForm[f][t_TTerm ? tensorTermQ, ___] := thvmFailure[TTerm::nofun, f]], {f, $firstArgument}]
$secondArgument = {Map, MapIndexed, Outer, Inner}
Do[With[{f = f}, tensorForm[f][_, t_TTerm ? tensorTermQ, ___] := thvmFailure[TTerm::nofun, f]], {f, $secondArgument}]

(* The one rule.  It leaves a call that no form takes to the function itself.  THVMLink.wl installs
   it when every file is loaded, so that a form may be in any of them. *)
tensorFunctionQ[_] := False
installTensorForms[] := (
    Scan[f |-> (tensorFunctionQ[f] = True), DeleteDuplicates[Cases[SubValues[tensorForm], HoldPattern[tensorForm[f_Symbol]] :> f, Infinity, Heads -> True]]];
    TTerm /: (f_Symbol ? tensorFunctionQ)[a : Except[_TTerm] ..., t_TTerm, b___] := With[{r = tensorForm[f][a, t, b]}, r /; Head[r] =!= tensorForm[f]]
)

(* N keeps a float tensor as it is, and gives an int one in f32; without the attribute it would turn
   the TTerm's raw word into a Real. *)
SetAttributes[TTerm, NHoldAll]
TTerm /: N[t_TTerm ? tensorTermQ, _] /; intDTypeQ[tUopDType[t]] := ensureFloat[t]

End[];

EndPackage[];
