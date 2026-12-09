#!/usr/bin/env wolframscript
(* run.wls: check the cost semantics of KernelCost.wl in TypeTheory.

     wolframscript -f run.wls

   TypeTheory loads from the directory TYPETHEORY names, or else from the installed paclets. Prints each declaration
   with its outcome and time, the index rules whose cost can grow with the difference left side less right side (r[k]
   the cost of the rule's k-th variable), and the rules with no cost term; exits 1 unless every theorem is proved and
   checked by the kernel. *)

show[d_] := ToString[InputForm[d /. {KernelCost`Private`r[k_] :> Symbol["r" <> ToString[k]], KernelCost`Private`w -> Symbol["w"]}]]

Block[{t0 = AbsoluteTime[], dir = DirectoryName[$InputFileName], report, failed},
	If[StringQ[Environment["TYPETHEORY"]], PacletDirectoryLoad[Environment["TYPETHEORY"]]];
	Needs["WolframInstitute`TypeTheory`"];
	Get[FileNameJoin[{dir, "..", "uop_rules", "UOpCertificate.wl"}]];
	Get[FileNameJoin[{dir, "..", "uop_rules", "IndexRules.wl"}]];
	Get[FileNameJoin[{dir, "..", "uop_rules", "IndexRulesOrder.wl"}]];
	Get[FileNameJoin[{dir, "KernelCost.wl"}]];
	report = MemoryConstrained[KernelCost`KernelCostReport[], 6*^9, $Failed];
	If[report === $Failed, Print["out of memory"]; Exit[1]];
	Scan[
		Print[#[[1]], "\t", If[StringQ[#[[2]]], #[[2]], ToString[Short[InputForm[#[[2]]], 12]]], "\t", ToString[NumberForm[#[[3]], {4, 2}]], " s"] &,
		report["Rows"]];
	Print["rules that cost no more once a division costs w0 (left less right, w the division's cost):"];
	Scan[Print["  ", #[[1]], "\tw0 = ", #[[2]], "\t", show[#[[3]]]] &, report["Weighted"]];
	Print["rules that can cost more at every weight (left less right):"];
	Scan[Print["  ", #[[1]], "\t", show[#[[2]]]] &, report["Growing"]];
	Print["rules with no cost term: ", report["Untranslated"]];
	failed = Count[report["Rows"], {_, _Failure, _}];
	Print[Length[report["Rows"]], " declarations, ", failed, " failed, ", Length[report["Growing"]], " rules can grow, ",
		Round[AbsoluteTime[] - t0], " s"];
	Exit[If[failed == 0, 0, 1]]
]
