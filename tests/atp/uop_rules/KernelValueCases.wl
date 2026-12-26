(* KernelValueCases.wl - thvm kernels proved to compute the Wolfram Language's value of
   their tensor programs (KernelValue.wl).

   A case schedules a tensor program with THVMLink on the CPU and fires its kernels,
   reads the store root of each (TTermExpr[TKernelStoreRoot[kid]]), as compiled and
   after the case's kernel opts if it has any, and builds the spec: the Wolfram Language's value of the program (or
   of the case's "Spec", where THVMLink's form is not the Wolfram Language's) on arrays
   of symbolic reads.  The program's buffers are its arguments, 1, 2, ..., and after
   them the output of each kernel; a kernel's input slot is the output of the kernel
   that made it, else the argument whose storage it shares (TTensorViewDebug's
   producer_kid and buf_id).  A kernel over a view addresses the view's storage, the
   view's offset and strides folded into its addresses.  The data the kernels computed
   is compared with the program's value on the inputs' numbers as well: consecutive
   integers around 0, or from the case's "From" on.

   Usage, with THVMLink, TypeTheory, UOpCertificate.wl and KernelValue.wl loaded:

     KernelValueCases[KernelValueEnvironment[]]   (* one row per case *) *)

BeginPackage["KernelValueCases`", {"WolframInstitute`TypeTheory`", "WolframInstitute`THVMLink`", "KernelValue`"}]

$KernelValueCases::usage = "$KernelValueCases is the list of tensor programs whose kernels KernelValueCases proves."
KernelValueCases::usage = "KernelValueCases[env] proves the kernels of every case of $KernelValueCases and gives one row per case."
KernelValueMutants::usage = "KernelValueMutants[env] breaks the kernels of twelve cases (an operation, a load's address, the store's address, a reduction, the order of two kernels, a loop's extent, a comparison, a quotient, a constant, a mask) and gives, for each, its row and whether KernelValueProve refuses it."

Begin["`Private`"]

$KernelValueCases = {
	<|"Name" -> "scale and shift", "Program" -> (2 # + 1 &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "column sums", "Program" -> (Total[#] &), "Shapes" -> {{4, 8}}|>,
	<|"Name" -> "row sums", "Program" -> (Total[#, {2}] &), "Shapes" -> {{4, 8}}|>,
	<|"Name" -> "long row sums", "Program" -> (Total[#, {2}] &), "Shapes" -> {{2, 48}}|>,
	<|"Name" -> "long row sums, UNROLL 4", "Program" -> (Total[#, {2}] &), "Shapes" -> {{2, 48}}, "Opts" -> {TOpt["UNROLL", 1, 4]}|>,
	<|"Name" -> "row sums of a transpose", "Program" -> (Total[Transpose[#]] &), "Shapes" -> {{8, 4}}|>,
	<|"Name" -> "sum of squares", "Program" -> (Total[# #, 2] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "matrix product", "Program" -> Dot, "Shapes" -> {{4, 6}, {6, 2}}|>,
	<|"Name" -> "matrix product, UPCAST 2", "Program" -> Dot, "Shapes" -> {{4, 6}, {6, 2}}, "Opts" -> {TOpt["UPCAST", 0, 2]}|>,
	<|"Name" -> "shifted sum", "Program" -> (#[[All, 1 ;; 2]] + #[[All, 2 ;; 3]] &), "Shapes" -> {{2, 4}}|>,
	<|"Name" -> "a row, doubled", "Program" -> (2 #[[2]] &), "Shapes" -> {{3, 4}}|>,
	<|"Name" -> "flip", "Program" -> (TUOpFlip[#, {1}] &), "Spec" -> (Reverse[#, 2] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "pad", "Program" -> (TUOpPad[#, {{1, 1}, {0, 2}}] &), "Spec" -> (ArrayPad[#, {{1, 1}, {0, 2}}] &), "Shapes" -> {{2, 3}}|>,
	(* THVMLink broadcasts as tinygrad does, aligning the vector with the last axis *)
	<|"Name" -> "broadcast sum", "Program" -> (#1 + #2 &), "Spec" -> Function[{x, v}, (# + v) & /@ x], "Shapes" -> {{3, 4}, {4}}|>,
	<|"Name" -> "product of three matrices", "Program" -> (#1 . #2 . #3 &), "Shapes" -> {{2, 3}, {3, 2}, {2, 2}}, "Kernels" -> 2|>,
	<|"Name" -> "rows less their mean, times 4", "Program" -> (4 # - Total[#] &), "Spec" -> Function[x, (4 # - Total[x]) & /@ x], "Shapes" -> {{4, 3}}, "Kernels" -> 2|>,
	<|"Name" -> "Gram matrix of a product", "Program" -> (With[{h = TRealize[#1 . #2]}, Transpose[h] . h] &), "Spec" -> (Transpose[#1 . #2] . (#1 . #2) &),
		"Shapes" -> {{2, 3}, {3, 2}}, "Kernels" -> 2|>,
	<|"Name" -> "relu", "Program" -> TReLU, "Spec" -> (Map[Ramp, #, {2}] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "relu of a matrix product", "Program" -> (TReLU[#1 . #2] &), "Spec" -> (Map[Ramp, #1 . #2, {2}] &), "Shapes" -> {{2, 3}, {3, 2}}, "Kernels" -> 2|>,
	<|"Name" -> "row maxima", "Program" -> (TUOpReduce[#, 1, "MAX"] &), "Spec" -> Map[Max], "Shapes" -> {{3, 8}}|>,
	<|"Name" -> "column maxima", "Program" -> (TUOpReduce[#, 0, "MAX"] &), "Spec" -> (Map[Max, Transpose[#]] &), "Shapes" -> {{4, 8}}|>,
	<|"Name" -> "long row maxima", "Program" -> (TUOpReduce[#, 1, "MAX"] &), "Spec" -> Map[Max], "Shapes" -> {{2, 40}}|>,
	<|"Name" -> "row maxima of a flip", "Program" -> (TUOpReduce[TUOpFlip[#, {1}], 1, "MAX"] &), "Spec" -> Map[Max], "Shapes" -> {{2, 4}}|>,
	<|"Name" -> "max pool 2 x 2", "Program" -> (TMaxPool2d[#, 2] &), "Spec" -> (Map[Max, Partition[First[#], {2, 2}], {2}] &), "Shapes" -> {{1, 4, 4}}|>,
	<|"Name" -> "two-layer network", "Program" -> (TReLU[#1 . #2] . #3 &), "Spec" -> (Map[Ramp, #1 . #2, {2}] . #3 &), "Shapes" -> {{2, 2}, {2, 3}, {3, 1}}, "Kernels" -> 2|>,
	(* division, and functions whatever they compute *)
	<|"Name" -> "quotient", "Program" -> Divide, "Shapes" -> {{2, 3}, {2, 3}}, "From" -> 1|>,
	<|"Name" -> "a third", "Program" -> (# / 3 &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "row means", "Program" -> (Total[#, {2}] / 4 &), "Shapes" -> {{3, 4}}|>,
	<|"Name" -> "rows over their sums", "Program" -> (# / byRow[Total[#, {2}]] &), "Spec" -> Map[# / Total[#] &], "Shapes" -> {{2, 3}}, "From" -> 1, "Kernels" -> 2|>,
	<|"Name" -> "exponential", "Program" -> Exp, "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "logarithm", "Program" -> Log, "Shapes" -> {{2, 3}}, "From" -> 1|>,
	<|"Name" -> "sigmoid", "Program" -> TSigmoid, "Spec" -> (1 / (1 + Exp[-#]) &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "hyperbolic tangent", "Program" -> TTanh, "Spec" -> (2 / (1 + Exp[-2 #]) - 1 &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "row norms", "Program" -> (Sqrt[Total[#^2, {2}]] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "layer normalization", "Program" -> (With[{x = # - byRow[Total[#, {2}] / 3]}, x / byRow[Sqrt[Total[x x, {2}] / 3 + $epsilon]]] &),
		"Spec" -> Map[Function[row, With[{x = row - Total[row] / 3}, x / Sqrt[Total[x x] / 3 + KernelValueFloat[$epsilon]]]]], "Shapes" -> {{2, 3}}, "Kernels" -> 3|>,
	<|"Name" -> "softmax", "Program" -> TSoftmax, "Spec" -> Map[softmax], "Shapes" -> {{2, 3}}, "Kernels" -> 3|>,
	<|"Name" -> "attention", "Program" -> (TSoftmax[#1 . Transpose[#2] / 2] . #3 &), "Spec" -> ((softmax /@ (#1 . Transpose[#2] / 2)) . #3 &), "Shapes" -> {{2, 4}, {2, 4}, {2, 2}}, "Kernels" -> 5|>,
	(* the scores after a row's own are minus infinity: row i is attention to the first i keys *)
	<|"Name" -> "causal attention", "Program" -> (TAttention[#1, #2, #3, "Mask" -> "Causal"] &), "Spec" -> (causal[#1 . Transpose[#2] / 2, KernelValueFloat[0]] . #3 &), "Shapes" -> {{2, 4}, {2, 4}, {2, 2}}, "Kernels" -> 5|>,
	<|"Name" -> "masked attention, two heads", "Program" -> (TMultiHeadAttention[#1, #2, #3, 2, #4] &), "Shapes" -> {{2, 4}, {2, 4}, {2, 4}, {2, 2}}, "Kernels" -> 6,
		"Spec" -> Function[{query, key, value, mask}, Join[##, 2] & @@ Table[(softmax /@ (KernelValueFloat[1 / Sqrt[2.]] query[[All, head]] . Transpose[key[[All, head]]] + mask)) . value[[All, head]], {head, {1 ;; 2, 3 ;; 4}}]]|>
};

(* a vector as a column, one number for each row *)
byRow[t_] := TUOpReshape[t, {2, 1}]
$epsilon = 0.00001;
softmax[row_, zero_ : 0] := With[{x = Exp[row - Max[row] + zero]}, x / (Total[x] + zero)]
(* row i the softmax of its first i scores, then zeros.  The first row, of one score, is exp2(0) / exp2(0), which is 1 only
   where exp2(0) is not 0: the theorem is for every function exp2, so its spec gives a zero the Wolfram Language keeps *)
causal[scores_, zero_ : 0] := MapIndexed[PadRight[softmax[Take[#1, First[#2]], zero], Length[#1]] &, scores]

(* the kernels' numbers are the program's: exactly where those are integers, else to f32's accuracy *)
sameDataQ[data_, value_] := With[{x = Flatten[{data}], y = Flatten[{value /. KernelValueFloat -> Identity}]},
	Length[x] === Length[y] && If[AllTrue[y, IntegerQ], x == N[y], VectorQ[x, NumberQ] && Max[Abs[x - N[y]] / (1 + Abs[N[y]])] < 10^-5]]

tidOf[t_] := Replace[TTermExpr[t], "TEN"[tid_Integer] :> tid]
(* {buf_id, producer_kid} of a tensor: TTensorViewDebug gives {ndim, dims, strides, offset, contiguous, nviews, buf_id, producer_kid} *)
storageOf[tid_] := With[{v = Flatten[{TTensorViewDebug[tid]}]}, v[[{5, 6} + 2 v[[1]]]]]

(* a kernel's loops as thvm planned them, "LOOP 2, REDUCE 12, UNROLL 4" *)
axesOf[kid_] := With[{plan = First[TKernelOpts[kid]]}, StringRiffle[MapThread[#1 <> " " <> ToString[#2] &, {plan["AxisTypes"], plan["FullShape"]}], ", "]]

numbersOf[case_, shapes_] := ArrayReshape[Range[Times @@ #] - 1 + Lookup[case, "From", 1 - Quotient[Times @@ #, 2]], #] & /@ shapes

runCase[env_, case_, mutate_ : Identity] := Module[{numbers, args, argStorage, n, before, r, kids, outputs, data, slotBuffer, kernels, numels, spec, refused, res},
	TInit[];
	numbers = numbersOf[case, case["Shapes"]];
	args = TTensorCreate[NumericArray[N[#], "Real32"]] & /@ numbers;
	argStorage = First[storageOf[tidOf[#]]] & /@ args;
	n = Length[args];
	before = TKernelCount[];
	(* a realize would free the graph of a kernel whose output nothing keeps; evaluating the scheduled term fires the
	   same kernels, after their automatic opts, and frees none *)
	r = TWnf[TMaterialize[TNf[case["Program"] @@ args]]];
	kids = Range[before, TKernelCount[] - 1];
	If[Length[kids] =!= Lookup[case, "Kernels", 1], Return[<|"Failure" -> "the program made the kernels " <> ToString[kids]|>, Module]];
	outputs = TKernelTable[][[kids, 2]];
	data = sameDataQ[Normal[TTensorData[r]], Lookup[case, "Spec", case["Program"]] @@ numbers];
	refused = Select[TKernelApplyOpt[First[kids], #] & /@ Lookup[case, "Opts", {}], FailureQ];
	If[refused =!= {}, Return[<|"Failure" -> First[refused]|>, Module]];
	(* the program's buffer an input tensor of a kernel reads *)
	slotBuffer[tid_] := With[{at = storageOf[tid]}, Which[
		MemberQ[outputs, tid], n + First @ FirstPosition[outputs, tid],
		MemberQ[kids, at[[2]]], n + First @ FirstPosition[kids, at[[2]]],
		MemberQ[argStorage, at[[1]]], First @ FirstPosition[argStorage, at[[1]]],
		True, Missing["Unknown", tid]]];
	kernels = mutate @ MapIndexed[{TTermExpr[TKernelStoreRoot[#1]],
		Association[Prepend[MapIndexed[First[#2] -> slotBuffer[#1] &, TKernelInputs[#1]], 0 -> n + First[#2]]]} &, kids];
	numels = Join[AssociationThread[Range[n], Times @@@ case["Shapes"]], AssociationThread[n + Range[Length[kids]], TKernelTable[][[kids, 6]]]];
	spec = Flatten[{Lookup[case, "Spec", case["Program"]] @@
		MapIndexed[ArrayReshape[Table[KernelValueRead[First[#2], j], {j, 0, Times @@ #1 - 1}], #1] &, case["Shapes"]]}];
	res = KernelValueProve[env, kernels, n + Length[kids], spec, numels];
	If[FailureQ[res], <|"Data" -> data, "Failure" -> res|>, Join[res, <|"Data" -> data, "Axes" -> axesOf /@ kids|>]]
]

(* TTensorViewDebug answers only with THVM_WL_TENSOR_VIEW_DEBUG set *)
KernelValueCases[env_] := (
	SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Prepend[runCase[env, #], "Name" -> #Name] &, $KernelValueCases]
)

(* a kernel's first load, one element on *)
nextElement[store_] := With[{pos = First[Position[store, "UOP"["INDEX_E", __]]]},
	ReplacePart[store, pos -> With[{n = Extract[store, pos]}, "UOP"["INDEX_E", n[[2]], "UOP"["IADD", n[[3]], "UOP"["CONST", "NUM"[1]]]]]]]

(* a kernel of two loads with the one's buffer the other's *)
swappedLoads[store_] := With[{buffers = DeleteDuplicates @ Cases[store[[4]], "UOP"["INDEX_E", b_, _] :> b, {0, Infinity}]},
	MapAt[ReplaceAll[{buffers[[1]] -> buffers[[2]], buffers[[2]] -> buffers[[1]]}], store, 4]]

first[f_] := MapAt[f, {1, 1}]

$mutants = {
	{"scale and shift", "+ made *", first[ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]]},
	{"matrix product", "the first load one element on", first[nextElement]},
	{"column sums", "the store one element on", first[ReplacePart[#, 3 -> "UOP"["IADD", #[[3]], "UOP"["CONST", "NUM"[1]]]] &]},
	{"column sums", "the sum dropped", first[ReplaceAll["UOP"["REDUCE", x_, __] :> x]]},
	{"product of three matrices", "the second kernel first", Reverse},
	{"relu", "the comparison turned round", first[ReplaceAll["UOP"["CMPLT", a_, b_] :> "UOP"["CMPLT", b, a]]]},
	{"scale and shift", "the last loop one short", first[With[{r = Last @ Union @ Cases[#, "UOP"["RANGE", __], Infinity]}, # /. r -> MapAt[# - 1 &, r, {4, 1}]] &]},
	{"quotient", "divided the other way round", first[swappedLoads]},
	{"a third", "the last bit of its constant changed", first[ReplaceAll["NUM"["f32", bits_] :> "NUM"["f32", bits + 1]]]},
	{"sigmoid", "+ made *", first[ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]]},
	{"causal attention", "the maximum's mask turned round", MapAt[ReplaceAll["UOP"["CMPLT", a_, b_] :> "UOP"["CMPLT", b, a]], {2, 1}]},
	{"softmax", "the sum's kernel without its maximum", MapAt[ReplaceAll["UOP"["NEG", _] :> "UOP"["CONST", "NUM"["f32", 0]]], {2, 1}]}
};

(* what a proof stopped at: its open goals, or the tactic that failed *)
stoppedAt[p_] := Which[Head[p] === TypeTheoryProof, "open goals", FailureQ[p], First[p], True, p]
(* a case that did not reach its proofs refuses nothing, nor does a term the type theory cannot read *)
refusedQ[row_] := ! KeyExistsQ[row, "Failure"] && (row["Open"] =!= {} || ! TrueQ[row["InBounds"]]) && ! MemberQ[stoppedAt /@ row["Open"], "ElaborationFailed" | $Aborted]

KernelValueMutants[env_] := (
	SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Function[mutant, With[{row = runCase[env, SelectFirst[$KernelValueCases, #Name === mutant[[1]] &], mutant[[3]]]},
		Join[row, <|"Name" -> mutant[[1]] <> ", " <> mutant[[2]], "Refused" -> refusedQ[row]|>]]], $mutants]
)

End[]
EndPackage[]
