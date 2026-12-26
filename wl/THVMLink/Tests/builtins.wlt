(* builtins.wlt - the Wolfram Language's own functions on a tensor (Kernel/Builtins.wl) give what
   they give on the array it holds. *)

builtinMatrix = {{1., -2., 0.75, 0.5}, {-1.5, 1.25, 2., -0.25}, {3., 0.125, -1., 1.75}};
builtinCube = ArrayReshape[Join[Flatten[builtinMatrix], Flatten[2 builtinMatrix + 1]], {2, 3, 4}];
builtinVector = {1., -2., 0.75, 0.5, 3.};
builtinInts = {{7, -7, 3}, {-9, 0, 12}};

builtinRead[t_TTerm] := Normal[TRealize[t]]
builtinRead[list_List] := Replace[builtinRead /@ list, {x_ ? NumericQ} :> x, {1}]
builtinRead[x_] := x /. {True -> 1, False -> 0}

(* A tensor holds a single number as {x}. *)
builtinSame[got_, want_, tolerance_] := With[{g = Flatten[{got}], w = Flatten[{want /. {True -> 1, False -> 0}}]},
    And[
        VectorQ[g, NumericQ], Length[g] === Length[w],
        Dimensions[got] === Dimensions[want] || ! ListQ[want] && Dimensions[got] === {1},
        Max[Abs[g - w] / (1 + Abs[w])] < tolerance]]

(* A named function takes the first array, a pure one all of them. *)
builtinApply[f_Symbol, {x_, ___}] := f[x]
builtinApply[f_, arrays_] := f @@ arrays

(* The functions of the list that give another value on the tensors than on the arrays. *)
builtinWrong[arrays_List, functions_List, dtype_ : "f32", tolerance_ : 1.*^-5] := (
    TInit[]; TReset[];
    With[{tensors = TTensorCreate[#, dtype] & /@ arrays},
        Select[functions, f |-> ! builtinSame[builtinRead[builtinApply[f, tensors]], builtinApply[f, arrays], tolerance]]])

VerificationTest[
    builtinWrong[{builtinMatrix}, {
        Length, ArrayDepth, Dimensions[#, 1] &, First, Last, Most, Rest,
        Take[#, 2] &, Take[#, -1] &, Take[#, {2}] &, Take[#, All, 2] &, Take[#, 2, -3] &, Take[#, {1, 3, 2}] &, Take[#, UpTo[9]] &,
        Drop[#, 1] &, Drop[#, -2] &, Drop[#, {2}] &, Drop[#, None, 1] &, Drop[#, 1, {2, 3}] &,
        Reverse, Reverse[#, 2] &, Reverse[#, {1, 2}] &, Flatten, Flatten[#, 1] &, Flatten[#, {{2}, {1}}] &, Flatten[#, {{2, 1}}] &,
        Partition[#, 1] &, Partition[#, 2] &, Partition[#, 2, 1] &, RotateLeft, RotateLeft[#, 4] &, RotateRight, RotateRight[#, {0, 1}] &, RotateLeft[#, {1, -1}] &,
        Diagonal, Diagonal[#, 1] &, Diagonal[#, -1] &, Tr
    }],
    {},
    TestID -> "builtins/lists/matrix"
]

VerificationTest[
    builtinWrong[{builtinCube}, {
        Length, ArrayDepth, First, Last, Most, Take[#, 1, 2, -2] &, Drop[#, None, {2}, 1] &, Reverse[#, 3] &, Reverse[#, {1, 3}] &,
        Flatten, Flatten[#, 1] &, Flatten[#, {{1}, {2, 3}}] &, Flatten[#, {{3}, {1}}] &, RotateLeft[#, {0, 1, 2}] &, Partition[#, 1] &, Diagonal, Diagonal[#, 2] &
    }],
    {},
    TestID -> "builtins/lists/rank-3"
]

VerificationTest[
    builtinWrong[{builtinVector}, {
        Length, First, Last, Rest, Most, Take[#, {2, 4}] &, Drop[#, {2, 4}] &, Reverse, Flatten, Partition[#, 2] &, Partition[#, 2, 1] &, Partition[#, 3, 2] &, RotateLeft[#, 2] &,
        Append[#, 7.] &, Prepend[#, 7.] &, Append[#, First[#]] &, Accumulate, Differences, Differences[#, 2] &, Tr,
        ArrayPad[#, 1] &, ArrayPad[#, {0, 2}, 5.] &, ArrayPad[#, -1] &, ArrayPad[#, {-2, 1}, 3.] &, PadRight[#, 8] &, PadRight[#, 3] &, PadLeft[#, 7, 1.5] &, PadLeft[#, 2] &
    }],
    {},
    TestID -> "builtins/lists/vector"
]

VerificationTest[
    builtinWrong[{builtinMatrix, 2 builtinMatrix}, {
        Join[#1, #2] &, Join[#1, #2, 2] &, Join[#1, #2, #1] &, Join[#1, #2[[1 ;; 1]]] &, Append[#1, #2[[1]]] &, Prepend[#1, #2[[3]]] &,
        ArrayPad[#1, 1] &, ArrayPad[#1, {{0, 1}, {2, 0}}] &, ArrayPad[#1, {{-1, 1}, {2, -2}}, 0.5] &, PadRight[#1, {4, 5}] &, PadLeft[#1, {2, 6}, -1.] &, Accumulate
    }],
    {},
    TestID -> "builtins/lists/join-pad"
]

VerificationTest[
    builtinWrong[{builtinMatrix, builtinCube}, {
        #1[[-1]] &, #1[[All, 2]] &, #1[[2, 3]] &, #1[[2 ;;]] &, #1[[All, ;; -2]] &, #1[[{1, 3}]] &, #1[[All, {4, 1}]] &, #1[[{2, 2, 1, 3}]] &, #1[[{-1, 1}, {2, 1, 4}]] &,
        #1[[1 ;; 3 ;; 2]] &, #1[[-1 ;; 1 ;; -1]] &, #1[[All, 4 ;; 1 ;; -3]] &, #1[[;; ;; 2, 2]] &, #1[[{2}]] &, Extract[#1, {2, 3}] &, Extract[#1, {3}] &,
        #2[[2, All, {3, 1, 1}]] &, #2[[All, {3, 1}, 2 ;; 4 ;; 2]] &, #2[[1, {2, 3}, 4]] &, #2[[All, -1]] &
    }],
    {},
    TestID -> "builtins/part"
]

VerificationTest[
    builtinWrong[{builtinMatrix}, {
        Abs, Sign, Sin, Cos, Tan, ArcTan, ArcSin[# / 4] &, ArcCos[# / 4] &, ArcTanh[# / 4] &, Sinh, Cosh, Tanh, ArcSinh, ArcCosh[1 + # * #] &,
        Exp, Erf, Erfc, LogisticSigmoid, Ramp, UnitStep, Floor, Ceiling, IntegerPart, FractionalPart, Round, Round[# + 0.1] &, Round[2 #] &, Round[#, 0.5] &, Floor[#, 2] &, Ceiling[#, 2] &,
        Re, Conjugate, N, Clip, MinMax, Max, Min
    }],
    {},
    TestID -> "builtins/elementwise"
]

VerificationTest[
    (* Half to even, and a whole number past 2^23 is itself. *)
    TInit[]; TReset[];
    With[{x = {0.5, 1.5, 2.5, -0.5, -1.5, -2.5, 8388609., -16777216., 2.^70}},
        {Normal[TRealize[Round[TTensorCreate[x]]]] == Round[x], Normal[TRealize[Floor[TTensorCreate[x]]]] == Floor[x]}],
    {True, True},
    TestID -> "builtins/elementwise/round-half-even"
]

VerificationTest[
    builtinWrong[{Abs[builtinMatrix], builtinMatrix}, {
        #1^0 &, #2^0 &, #2^-1 &, #2^-2 &, #2^3 &, 1 / #1^3 &, #1^2.5 &, #1^(1/3) &, #1^(-1/2) &, 1 / Sqrt[#1] &, #1^-1.5 &, 2^#2 &, 2.5^#2 &, E^#2 &, #1^#2 &, Log2[#1] &, Log[3, #1] &, 3 / #1 &, CubeRoot[#2] &, Surd[#1, 4] &
    }],
    {},
    TestID -> "builtins/powers"
]

VerificationTest[
    builtinWrong[{builtinMatrix, builtinMatrix + 0.4}, {
        Mod[#1, 2] &, Mod[#1, -2] &, Mod[#1, #2] &, Mod[#1, 2, 1] &, Mod[5, #2] &, Quotient[#1, 2] &, Quotient[#1, #2] &
    }],
    {},
    TestID -> "builtins/mod/float"
]

VerificationTest[
    builtinWrong[{builtinInts, {{2, 2, -5}, {4, 3, -5}}}, {
        Mod[#1, 4] &, Mod[#1, -4] &, Mod[#1, #2] &, Mod[#1, 4, 1] &, Quotient[#1, 4] &, Quotient[#1, -4] &, Quotient[#1, #2] &,
        Abs, Sign, Floor, Round, Max, Min, MinMax, Total[#1, -1] &, Accumulate, #1^2 &, 1 / #2^2 &, Reverse, #1[[All, {3, 1}]] &
    }, "i32"],
    {},
    TestID -> "builtins/ints"
]

VerificationTest[
    (* An int tensor stays one where the result is whole; the least int has no negative. *)
    TInit[]; TReset[];
    With[{t = TTensorCreate[{-128, 5, 127}, "i8"]},
        {TTensorDType[TRealize[Mod[TTensorCreate[builtinInts, "i32"], 4]]], TTensorDType[TRealize[N[t]]], Normal[TRealize[Min[t]]], Normal[TRealize[Max[t]]]}],
    {"i32", "f32", {-128}, {127}},
    TestID -> "builtins/ints/dtype"
]

VerificationTest[
    (* A comparison is a mask of 1 and 0. *)
    TInit[]; TReset[];
    With[{v = TTensorCreate[builtinVector]},
        builtinRead[{v < 1, v > 1, v <= 1, v >= 1, v == 1, v != 1, 1 == v, 0 < v < 2, 0 < v <= 1, 3 >= v > 0.5, ! (v < 1), Boole[v < 1], v < Reverse[v], v <= builtinVector}]],
    {
        {0, 1, 1, 1, 0}, {0, 0, 0, 0, 1}, {1, 1, 1, 1, 0}, {1, 0, 0, 0, 1}, {1, 0, 0, 0, 0}, {0, 1, 1, 1, 1}, {1, 0, 0, 0, 0}, {1, 0, 1, 1, 0}, {1, 0, 1, 1, 0}, {1, 0, 1, 0, 1},
        {1, 0, 0, 0, 1}, {0, 1, 1, 1, 0}, {1, 1, 0, 0, 0}, {1, 1, 1, 1, 1}
    },
    SameTest -> (#1 == #2 &),
    TestID -> "builtins/comparisons"
]

VerificationTest[
    builtinWrong[{builtinMatrix, builtinCube}, {
        Total[#1, -1] &, Total[#1, {-1}] &, Total[#1, Infinity] &, Total[#1, {1, Infinity}] &, Total[#2, -2] &, Total[#2, {-2}] &, Total[#2, {-2, -1}] &,
        Mean, Variance, StandardDeviation, RootMeanSquare, Mean[Flatten[#2]] &, Mean[#2] &, Norm[#1, "Frobenius"] &,
        ArrayReduce[Max, #1, 1] &, ArrayReduce[Min, #1, 2] &, ArrayReduce[Mean, #1, 2] &, ArrayReduce[Mean, #2, {1, 3}] &, ArrayReduce[Variance, #1, 2] &, ArrayReduce[StandardDeviation, #2, {2, 3}] &, ArrayReduce[Max, #2, 3] &
    }],
    {},
    TestID -> "builtins/statistics"
]

VerificationTest[
    builtinWrong[{builtinVector}, {
        Mean, Variance, StandardDeviation, RootMeanSquare, Norm, Norm[#, 1] &, Norm[#, 3] &, Norm[#, Infinity] &, Normalize, Normalize[0 #] &
    }],
    {},
    TestID -> "builtins/statistics/vector"
]

VerificationTest[
    (* The sum of squares of 300 overflows half precision; the statistics do not. *)
    builtinWrong[{{300., -300., 200., 100.}}, {Norm, StandardDeviation, RootMeanSquare, Mean, Normalize, Cos[# / 100] &}, "f16", 2.*^-3],
    {},
    TestID -> "builtins/statistics/half"
]

VerificationTest[
    (* Past 512 elements a running sum goes by blocks. *)
    TInit[]; TReset[];
    With[{x = Mod[Range[1300]^2, 17] - 8, m = ArrayReshape[Mod[Range[1200]^2, 13] - 6, {600, 2}]},
        {Normal[TRealize[Accumulate[TTensorCreate[x]]]] === Accumulate[x], Normal[TRealize[Accumulate[TTensorCreate[m]]]] === Accumulate[m]}],
    {True, True},
    TestID -> "builtins/accumulate/long"
]

VerificationTest[
    (* An array beside a tensor. *)
    TInit[]; TReset[];
    With[{m = builtinMatrix, t = TTensorCreate[builtinMatrix], v = TTensorCreate[builtinVector]},
        builtinSame[builtinRead[#1], #2, 1.*^-5] & @@@ {
            {t . Transpose[m], m . Transpose[m]}, {Transpose[m] . t, Transpose[m] . m}, {t . m[[1]], m . m[[1]]}, {t . t[[1]], m . m[[1]]},
            {Join[t, m], Join[m, m]}, {Join[m, t, 2], Join[m, m, 2]}, {Append[t, m[[2]]], Append[m, m[[2]]]},
            {Max[t, -m], Abs[m]}, {Max[t, 1], Map[Max[#, 1] &, m, {2}]}, {Min[t, -t, 0], - Abs[m]},
            {t + NumericArray[m, "Real32"], 2 m}, {t < m + Sign[m], UnitStep[m]},
            {Outer[Times, v, v], Outer[Times, builtinVector, builtinVector]}, {Outer[Plus, v, {1, 2}], Outer[Plus, builtinVector, {1, 2}]}, {Outer[Subtract, t, v], Outer[Subtract, m, builtinVector]},
            {KroneckerProduct[v, v], KroneckerProduct[builtinVector, builtinVector]}, {KroneckerProduct[t, t], KroneckerProduct[m, m]}, {Inner[Times, t, Transpose[t], Plus], m . Transpose[m]}}],
    ConstantArray[True, 18],
    TestID -> "builtins/arrays"
]

VerificationTest[
    (* What has no tensor form is a Failure, not a value made of the TTerm's own arguments. *)
    TInit[]; TReset[];
    With[{t = TTensorCreate[builtinMatrix], v = TTensorCreate[builtinVector]},
        FailureQ /@ Quiet[{
            t[[4]], t[[0]], t[[1 ;; 7]], t[[1, 2, 3]], t[[{1, 9}]], t[[2 ;; 1]], Take[t, 4], Drop[t, 3], Rest[t[[1 ;; 1]]], Partition[v, 6], Extract[t, {{1, 2}, {2, 1}}], Reverse[t, 3],
            Sort[v], Ordering[v], Map[f, t], Union[v], Riffle[v, 0], Append[t, 1.], Join[t, v], Outer[f, v, v], ArrayPad[t, 1, "Fixed"], PadRight[t, 5], Variance[t[[1 ;; 1]]]}]],
    ConstantArray[True, 23],
    TestID -> "builtins/refused"
]

VerificationTest[
    TInit[]; TReset[];
    TTensorCreate[builtinVector][[7]],
    _Failure,
    {TTerm::spec},
    SameTest -> (MatchQ[#1, #2] &),
    TestID -> "builtins/refused/message"
]

VerificationTest[
    (* A tensor inside a list is an element: only the list's own length and order count. *)
    TInit[]; TReset[];
    With[{t = TTensorCreate[builtinVector]},
        {Length[{t, t}], First[{t, 1}] === t, Insert[{1, 2}, t, 2][[2]] === t, Append[{1}, t][[2]] === t, Map[Head, {t, t}], Length[Flatten[{{t}, {t, t}}]]}],
    {2, True, True, True, {TTerm, TTerm}, 3},
    TestID -> "builtins/elements"
]

VerificationTest[
    (* Gradients: Sin, the index list, the maximum over everything, the mean, a running sum. *)
    TInit[]; TReset[];
    With[{v = TTensorCreate[builtinVector], x = builtinVector},
        builtinSame[builtinRead[TGrad[#1, v]], #2, 1.*^-5] & @@@ {
            {Total[Sin[v]], Cos[x]}, {Total[Cos[v]], - Sin[x]}, {Total[ArcTan[v]], 1 / (1 + x^2)},
            {Total[v[[{1, 1, 4}]] * {2., 3., 5.}[[1]]], {4., 0., 0., 2., 0.}}, {Max[v], {0., 0., 0., 0., 1.}}, {Mean[v^2], 2 x / 5},
            {Total[Accumulate[v]], {5., 4., 3., 2., 1.}}, {Norm[v], x / Norm[x]}, {Total[v[[1 ;; 5 ;; 2]]^2], 2 x {1, 0, 1, 0, 1}}, {Total[Abs[v]^1.5], 1.5 Sign[x] Sqrt[Abs[x]]}}],
    ConstantArray[True, 10],
    TestID -> "builtins/gradients"
]
