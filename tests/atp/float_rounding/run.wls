#!/usr/bin/env wolframscript
(* run.wls: check the small-float theorems of SmallFloats.wl, the accumulation theorems of Accumulation.wl and the
   fused dot product theorems of FusedDotProduct.wl in TypeTheory.

     wolframscript -f run.wls

   TypeTheory loads from the directory TYPETHEORY names, or else from the installed paclets. Prints each definition
   and theorem with its outcome and time, and exits 1 unless every theorem is proved and checked by the kernel. *)

Block[{t0 = AbsoluteTime[], dir = DirectoryName[$InputFileName], rows = {}, report, failed},
	If[StringQ[Environment["TYPETHEORY"]], PacletDirectoryLoad[Environment["TYPETHEORY"]]];
	Needs["WolframInstitute`TypeTheory`"];
	Get[FileNameJoin[{dir, "SmallFloats.wl"}]];
	Get[FileNameJoin[{dir, "Accumulation.wl"}]];
	Get[FileNameJoin[{dir, "FusedDotProduct.wl"}]];
	Do[
		report = MemoryConstrained[run[], 6*^9, $Failed];
		If[report === $Failed, Print["out of memory"]; Exit[1]];
		Scan[
			Print[#[[1]], "\t", If[StringQ[#[[2]]], #[[2]], ToString[Short[InputForm[#[[2]]], 12]]], "\t", ToString[NumberForm[#[[3]], {4, 2}]], " s"] &,
			report["Rows"]];
		rows = Join[rows, report["Rows"]],
		{run, {SmallFloats`SmallFloatReport, Accumulation`AccumulationReport,
			FusedDotProduct`FusedDotProductReport[report["Environment"]] &}}];
	failed = Count[rows, {_, _Failure, _}];
	Print[Length[rows], " declarations, ", failed, " failed, ", Round[AbsoluteTime[] - t0], " s"];
	Exit[If[failed == 0, 0, 1]]
]
