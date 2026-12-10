(* KernelValueCases.wl - thvm kernels proved to compute the Wolfram Language's value of
   their tensor programs (KernelValue.wl).

   A case realizes a tensor program with THVMLink on the CPU, reads its one kernel's
   store root (TTermExpr[TKernelStoreRoot[kid]]), after the case's kernel opts if it
   has any, and builds the spec: the Wolfram Language's value of the program (or of
   the case's "Spec", where THVMLink's form is not the Wolfram Language's) on arrays
   of symbolic reads.  Element k of an input's storage is KernelValueRead[b, k], b
   the kernel buffer that shares its storage (TTensorViewDebug's buf_id); a kernel
   over a view addresses the view's storage, the view's offset and strides folded
   into its addresses.  The data the kernel computed is compared with the
   program's value on the inputs' numbers as well.

   Usage, with THVMLink, TypeTheory, UOpCertificate.wl and KernelValue.wl loaded:

     KernelValueCases[KernelValueEnvironment[]]   (* one row per case *) *)

BeginPackage["KernelValueCases`", {"WolframInstitute`THVMLink`", "KernelValue`"}]

$KernelValueCases::usage = "$KernelValueCases is the list of tensor programs whose kernels KernelValueCases proves."
KernelValueCases::usage = "KernelValueCases[env] proves the kernel of every case of $KernelValueCases and gives one row per case."
KernelValueMutants::usage = "KernelValueMutants[env] breaks the kernels of three cases (an operation, a load's address, the store's address) and gives, for each, whether KernelValueProve refuses it."

Begin["`Private`"]

$KernelValueCases = {
	<|"Name" -> "scale and shift", "Program" -> (2 # + 1 &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "column sums", "Program" -> (Total[#] &), "Shapes" -> {{4, 8}}|>,
	<|"Name" -> "row sums", "Program" -> (Total[#, {2}] &), "Shapes" -> {{4, 8}}|>,
	<|"Name" -> "row sums of a transpose", "Program" -> (Total[Transpose[#]] &), "Shapes" -> {{8, 4}}|>,
	<|"Name" -> "sum of squares", "Program" -> (Total[# #, 2] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "matrix product", "Program" -> Dot, "Shapes" -> {{4, 6}, {6, 2}}|>,
	<|"Name" -> "matrix product, UPCAST 2", "Program" -> Dot, "Shapes" -> {{4, 6}, {6, 2}}, "Opts" -> {TOpt["UPCAST", 0, 2]}|>,
	<|"Name" -> "shifted sum", "Program" -> (#[[All, 1 ;; 2]] + #[[All, 2 ;; 3]] &), "Shapes" -> {{2, 4}}|>,
	<|"Name" -> "a row, doubled", "Program" -> (2 #[[2]] &), "Shapes" -> {{3, 4}}|>,
	<|"Name" -> "flip", "Program" -> (TUOpFlip[#, {1}] &), "Spec" -> (Reverse[#, 2] &), "Shapes" -> {{2, 3}}|>,
	<|"Name" -> "pad", "Program" -> (TUOpPad[#, {{1, 1}, {0, 2}}] &), "Spec" -> (ArrayPad[#, {{1, 1}, {0, 2}}] &), "Shapes" -> {{2, 3}}|>,
	(* THVMLink broadcasts as tinygrad does, aligning the vector with the last axis *)
	<|"Name" -> "broadcast sum", "Program" -> (#1 + #2 &), "Spec" -> Function[{x, v}, (# + v) & /@ x], "Shapes" -> {{3, 4}, {4}}|>
};

tidOf[t_] := Replace[TTermExpr[t], "TEN"[tid_Integer] :> tid]
(* the buf_id of a tensor's storage: TTensorViewDebug gives {ndim, dims, strides, offset, contiguous, nviews, buf_id, producer_kid} *)
storageOf[tid_] := With[{v = Flatten[{TTensorViewDebug[tid]}]}, v[[5 + 2 v[[1]]]]]

runCase[env_, case_, mutate_ : Identity] := Module[{numbers, args, before, r, kids, kid, store, slots, reads, spec, numels, data, res},
	TInit[];
	numbers = ArrayReshape[Range[Times @@ #], #] & /@ case["Shapes"];
	args = TTensorCreate[NumericArray[N[#], "Real32"]] & /@ numbers;
	before = TKernelCount[];
	r = TRealize[case["Program"] @@ args];
	kids = Range[before, TKernelCount[] - 1];
	If[Length[kids] =!= 1, Return[<|"Failure" -> "the program made the kernels " <> ToString[kids]|>, Module]];
	kid = First[kids];
	data = Flatten[Normal[TTensorData[r]]] == N[Flatten[{Lookup[case, "Spec", case["Program"]] @@ numbers}]];
	Scan[TKernelApplyOpt[kid, #] &, Lookup[case, "Opts", {}]];
	store = mutate[TTermExpr[TKernelStoreRoot[kid]]];
	slots = MapIndexed[First[#2] -> storageOf[#1] &, TKernelInputs[kid]];
	reads = MapThread[Function[{arg, shape}, With[{hit = SelectFirst[slots, #[[2]] === storageOf[tidOf[arg]] &, None]},
			ArrayReshape[Table[If[hit === None, unread[k], KernelValueRead[hit[[1]], k]], {k, 0, Times @@ shape - 1}], shape]]],
		{args, case["Shapes"]}];
	numels = Association @ MapThread[Function[{arg, shape},
		Sequence @@ (#[[1]] -> Times @@ shape & /@ Select[slots, #[[2]] === storageOf[tidOf[arg]] &])], {args, case["Shapes"]}];
	spec = Flatten[{Lookup[case, "Spec", case["Program"]] @@ reads}];
	res = KernelValueProve[env, store, spec, numels];
	If[FailureQ[res], <|"Data" -> data, "Failure" -> res|>, Append[res, "Data" -> data]]
]

(* TTensorViewDebug answers only with THVM_WL_TENSOR_VIEW_DEBUG set *)
KernelValueCases[env_] := (
	SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Prepend[runCase[env, #], "Name" -> #Name] &, $KernelValueCases]
)

(* a kernel's first load, one element on *)
nextElement[store_] := With[{pos = First[Position[store, "UOP"["INDEX_E", __]]]},
	ReplacePart[store, pos -> With[{n = Extract[store, pos]}, "UOP"["INDEX_E", n[[2]], "UOP"["IADD", n[[3]], "UOP"["CONST", "NUM"[1]]]]]]]

$mutants = {
	{"scale and shift", "+ made *", ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]},
	{"matrix product", "the first load one element on", nextElement},
	{"column sums", "the store one element on", ReplacePart[#, 3 -> "UOP"["IADD", #[[3]], "UOP"["CONST", "NUM"[1]]]] &}
};

refusedQ[row_] := KeyExistsQ[row, "Failure"] || row["Values"] < row["Points"] || row["Addresses"] < row["Points"] ||
	! TrueQ[row["Covered"] && row["InBounds"]]

KernelValueMutants[env_] := (
	SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Function[mutant, <|"Name" -> mutant[[1]] <> ", " <> mutant[[2]],
		"Refused" -> refusedQ[runCase[env, SelectFirst[$KernelValueCases, #Name === mutant[[1]] &], mutant[[3]]]]|>], $mutants]
)

End[]
EndPackage[]
