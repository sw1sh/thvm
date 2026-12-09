#!/usr/bin/env wolframscript
(* index_render.wls: check the addresses of probe_index_render outputs.

     wolframscript -f index_render.wls probe.wl [more.wl ...]

   Prints, for each file and target, the addresses, their operations, the operations C computes in 64 bits, and the
   addresses whose text is faithful to its node and exact under C's rules, then every address that is not, and how
   many mutants of the C texts (a constant one larger, a + turned into -) the faithfulness check rejects; exits 1
   unless every address of the last file is both and every mutant is rejected. *)

Block[{dir = DirectoryName[$InputFileName], files, reports},
	Get[FileNameJoin[{dir, "IndexRender.wl"}]];
	files = Rest[$ScriptCommandLine];
	If[files === {}, Print["usage: index_render.wls probe.wl ..."]; Exit[2]];
	reports = Table[
		Module[{r = MemoryConstrained[IndexRender`IndexRenderReport[Get[f]], 2*^9, $Failed]},
			If[r === $Failed, Print[f, ": out of memory"]; Exit[1]];
			Print["== ", FileNameTake[f]];
			Print["target\taddresses\toperations\t64-bit\tfaithful\texact"];
			Scan[Print[StringRiffle[ToString /@ #, "\t"]] &, r["Rows"]];
			Scan[Print["  ", #["Target"], " ", #["Program"], " kernel ", #["Kernel"], If[#["Faithful"], "", " UNFAITHFUL"], " ",
				#["Kinds"], "\n    ", #["Text"]] &, r["Issues"]];
			Print["mutants found unfaithful: ", r["Mutants"][[2]], " of ", r["Mutants"][[1]]];
			r],
		{f, files}];
	Exit[If[Last[reports]["Issues"] === {} && Equal @@ Last[reports]["Mutants"], 0, 1]]
]
