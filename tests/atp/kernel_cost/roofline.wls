#!/usr/bin/env wolframscript
(* roofline.wls: check the roofline theorems of Roofline.wl in TypeTheory.

     wolframscript -f roofline.wls

   TypeTheory loads from the directory TYPETHEORY names, or else from the installed paclets. Prints each declaration
   with its outcome and time; exits 1 unless every theorem is proved and checked by the kernel. *)

Block[{t0 = AbsoluteTime[], dir = DirectoryName[$InputFileName], rows, failed},
	If[StringQ[Environment["TYPETHEORY"]], PacletDirectoryLoad[Environment["TYPETHEORY"]]];
	Needs["WolframInstitute`TypeTheory`"];
	Get[FileNameJoin[{dir, "Roofline.wl"}]];
	rows = MemoryConstrained[Roofline`RooflineReport[], 4*^9, $Failed];
	If[rows === $Failed, Print["out of memory"]; Exit[1]];
	Scan[
		Print[#[[1]], "\t", If[StringQ[#[[2]]], #[[2]], ToString[Short[InputForm[#[[2]]], 20]]], "\t", ToString[NumberForm[#[[3]], {4, 2}]], " s"] &,
		rows];
	failed = Count[rows, {_, _Failure, _}];
	Print[Length[rows], " declarations, ", failed, " failed, ", Round[AbsoluteTime[] - t0], " s"];
	Exit[If[failed == 0, 0, 1]]
]
