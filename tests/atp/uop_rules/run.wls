#!/usr/bin/env wolframscript
(* run.wls - the index-rule experiment (docs/research/verified_simplifier.md).

     wolframscript -f run.wls emit OUT
         writes OUT/tptp/NAME.{b,a}.p (TPTP TFA, built-in and axiomatized
         division) for every problem with a TPTP form, OUT/manifest.tsv and
         OUT/rules.tsv
     wolframscript -f run.wls check OUT SHARD NSHARDS [SECONDS [PATTERN]]
         decides the problems whose index is SHARD modulo NSHARDS (and whose
         name matches the string pattern PATTERN) inside the Wolfram Language
         (IndexRuleCheck), appending one line per verdict to OUT/wl-SHARD.tsv
         as it goes

     wolframscript -f run.wls order
         searches a termination certificate for the tinygrad rules and for
         the thvm rules (IndexRuleTermination)

     wolframscript -f run.wls replay CERT
         proves every step of the certificate CERT that bin/probe_uop_cert
         wrote, in TypeTheory (UOpCertificate.wl), and prints the outcome by
         rule and method; the TypeTheory paclet is loaded from the directory
         TYPETHEORY names, or else from the installed paclets

     wolframscript -f run.wls kernels
         runs the tensor programs of KernelValueCases.wl with THVMLink (the
         library built in this checkout) and proves, in TypeTheory, that each
         program's kernels, run in order, compute the Wolfram Language's value of
         it (KernelValue.wl), and that programs with a broken kernel are refused;
         then the same for programs with a symbolic size, each proved for every
         size at once (KernelValueSizes.wl)

   prove.sh runs the TPTP files through bin/tptp_inproc (the in-process
   portfolio TFindProof["TPTP" -> text] calls) and Vampire; merge.py turns the
   verdicts of both into one status per rule. *)

dir = DirectoryName[$InputFileName]
Get[FileNameJoin[{dir, "IndexRules.wl"}]]
Get[FileNameJoin[{dir, "IndexRulesCheck.wl"}]]
Get[FileNameJoin[{dir, "IndexRulesOrder.wl"}]]

args = Rest[$ScriptCommandLine]

problems = Flatten[IndexRuleProblems /@ IndexRules`$IndexRules]

Scan[If[KeyExistsQ[#, "Failure"], Print["parse failure: ", #["Name"], " ", #["Failure"]]] &, problems]

tsvLine[fields_List] := StringRiffle[StringReplace[ToString /@ fields, {"\t" -> " ", "\n" -> " "}], "\t"] <> "\n"

appendLine[file_, line_] := With[{s = OpenAppend[file, CharacterEncoding -> "UTF-8"]}, WriteString[s, line]; Close[s]]

Switch[First[args, ""],
    "emit", Block[{out = args[[2]], rows},
        If[! DirectoryQ[FileNameJoin[{out, "tptp"}]], CreateDirectory[FileNameJoin[{out, "tptp"}], CreateIntermediateDirectories -> True]];
        rows = Flatten[Function[p, If[ IndexRuleTPTPQ[p],
            Function[style, Block[{path = FileNameJoin[{"tptp", p["Name"] <> If[style === "Builtin", ".b.p", ".a.p"]}],
                text = IndexRuleTPTP[p, style]},
                If[ FailureQ[text],
                    Print[text["Message"]]; Nothing,
                    Export[FileNameJoin[{out, path}], text, "Text"];
                    {p["Name"], p["Rule"]["ID"], style, path, p["Rule"]["Source"], p["Rule"]["Division"]}
                ]
            ]] /@ {"Builtin", "Axioms"},
            {}
        ]] /@ problems, 1];
        Export[FileNameJoin[{out, "manifest.tsv"}],
            StringJoin[tsvLine /@ Prepend[rows, {"problem", "rule", "style", "path", "source", "division"}]], "Text"];
        Export[FileNameJoin[{out, "rules.tsv"}], StringJoin[tsvLine /@ Prepend[
            Lookup[IndexRules`$IndexRules, {"ID", "Source", "Division"}], {"rule", "source", "division"}]], "Text"];
        Print[Length[IndexRules`$IndexRules], " rules, ", Length[problems], " problems, ", Length[rows], " TPTP files"]
    ],
    "check", Block[{out = args[[2]], shard = ToExpression[args[[3]]], n = ToExpression[args[[4]]],
        limit = If[Length[args] >= 5, ToExpression[args[[5]]], 20], pattern = If[Length[args] >= 6, args[[6]], "*"], file},
        file = FileNameJoin[{out, "wl-" <> ToString[shard] <> ".tsv"}];
        If[! FileExistsQ[file], appendLine[file, tsvLine[{"problem", "rule", "mode", "status", "seconds", "model"}]]];
        Do[
            If[ Mod[i - 1, n] == shard && StringMatchQ[problems[[i]]["Name"], pattern],
                With[{p = problems[[i]]},
                    Scan[Function[mode, With[{r = IndexRuleCheck[p, mode, limit]},
                        appendLine[file, tsvLine[{p["Name"], p["Rule"]["ID"], mode, r["Status"], r["Seconds"],
                            If[r["Model"] === None, "", ToString[Normal[r["Model"]], InputForm]]}]]
                    ]], IndexRuleModes[p]]
                ]
            ],
            {i, Length[problems]}
        ];
        Print["shard ", shard, " done"]
    ],
    "order", Block[{rules = Select[IndexRules`$IndexRules, KeyExistsQ[#, "LHS"] && ! StringEndsQ[#["ID"], ".exact"] &], res},
        Do[
            res = IndexRuleTermination[Select[rules, StringStartsQ[#["ID"], If[sys === "tinygrad", "tg.", "th."]] &], sys];
            Print[sys, ": ", Length[res["Rounds"]], " rounds; not removed: ", res["Remaining"], "\n  folds: ", res["Folds"],
                "\n  value-dependent: ", res["ValueDependent"], "\n  permutative: ", res["Permutative"],
                "\n  unparsed: ", res["Unparsed"]];
            MapIndexed[Print["  round ", First[#2], " removes ", #1["Removed"], "\n    weights ", Select[#1["Weights"], # != 0 &],
                "  coefficients ", #1["Coefficients"]] &, res["Rounds"]];
            KeyValueMap[Print["  left: ", #1, "  ", #2] &, res["Terms"]],
            {sys, {"tinygrad", "thvm"}}
        ]
    ],
    "replay", Block[{t0 = AbsoluteTime[], env, res, failed},
        If[StringQ[Environment["TYPETHEORY"]], PacletDirectoryLoad[Environment["TYPETHEORY"]]];
        Needs["WolframInstitute`TypeTheory`"];
        Get[FileNameJoin[{dir, "UOpCertificate.wl"}]];
        env = UOpCertificate`UOpEnvironment[];
        If[Head[env] =!= WolframInstitute`TypeTheory`TypeTheoryEnvironment, Print[env]; Exit[1]];
        failed = UOpCertificate`UOpSemanticsCheck[env];
        Print["C's /, %, < and IWHERE on signed literals: ", failed, " cases differ from C"];
        If[failed =!= 0, Exit[1]];
        res = UOpCertificate`UOpReplay[env, Get[args[[2]]]];
        KeyValueMap[Print[StringRiffle[#1, "\t"], "\t", #2] &, KeySort[res["Counts"]]];
        KeyValueMap[Print[#1, ": ", Length[#2], " steps, ", Total[Lookup[#2, "Seconds"]], " s"] &,
            KeySort[GroupBy[res["Rows"], #Method &]]];
        failed = Select[res["Rows"], #Outcome === "Failed" &];
        Scan[Print["failed: ", #Rule, " ", Short[#Detail, 5]] &, failed];
        Print[Length[res["Rows"]], " steps, ", Length[failed], " failed, every proof checked by the kernel: ",
            res["Checked"] === True, ", ", Round[AbsoluteTime[] - t0], " s"];
        If[failed =!= {} || res["Checked"] =!= True, Exit[1]]
    ],
    "kernels", Block[{report, passed},
        If[StringQ[Environment["TYPETHEORY"]], PacletDirectoryLoad[Environment["TYPETHEORY"]]];
        Needs["WolframInstitute`TypeTheory`"];
        PacletDirectoryLoad[FileNameJoin[{dir, "..", "..", "..", "wl", "THVMLink"}]];
        Needs["WolframInstitute`THVMLink`"];
        Get[FileNameJoin[{dir, "UOpCertificate.wl"}]];
        Get[FileNameJoin[{dir, "KernelValue.wl"}]];
        Get[FileNameJoin[{dir, "KernelValueCases.wl"}]];
        Get[FileNameJoin[{dir, "KernelValueSizes.wl"}]];
        (* the programs at their shapes, then those with a symbolic size *)
        report[env_, cases_, broken_] := Block[{t0 = AbsoluteTime[], rows, failed, mutants},
            If[Head[env] =!= WolframInstitute`TypeTheory`TypeTheoryEnvironment, Print[env]; Exit[1]];
            rows = cases[env];
            Scan[Function[row, Print[row["Name"], ": ", If[KeyExistsQ[row, "Failure"], row["Failure"],
                StringRiffle[{ToString[row["Kernels"]] <> " kernels", ToString[row["Proved"]] <> " of " <> ToString[row["Elements"]] <> " elements proved",
                    "in bounds " <> ToString[row["InBounds"]], "checked " <> ToString[row["Checked"]], "data " <> ToString[row["Data"]],
                    ToString[row["Seconds"]] <> " s"}, ", "] <> "; " <> StringRiffle[row["Axes"], " | "]]]], rows];
            failed = Select[rows, ! MatchQ[Lookup[#, {"InBounds", "Checked", "Data"}], {True, True, True}] || #["Proved"] =!= #["Elements"] &];
            mutants = broken[env];
            Scan[Function[row, Print["broken: ", row["Name"], ": ", If[KeyExistsQ[row, "Failure"], row["Failure"],
                ToString[row["Proved"]] <> " of " <> ToString[row["Elements"]] <> " elements proved, refused " <> ToString[row["Refused"]]]]], mutants];
            Print[Length[rows], " programs, ", Length[failed], " failed; ", Count[mutants, KeyValuePattern["Refused" -> True]], " of ",
                Length[mutants], " broken kernels refused, ", Round[AbsoluteTime[] - t0], " s"];
            failed === {} && AllTrue[mutants, #Refused &]];
        passed = report[KernelValue`KernelValueEnvironment[], KernelValueCases`KernelValueCases, KernelValueCases`KernelValueMutants];
        Print["for every size:"];
        passed = report[KernelValueSizes`KernelValueSizeEnvironment[], KernelValueSizes`KernelValueSizeCases, KernelValueSizes`KernelValueSizeMutants] && passed;
        If[! passed, Exit[1]]
    ],
    _, Print["usage: run.wls emit OUT | check OUT SHARD NSHARDS [SECONDS [PATTERN]] | order | replay CERT | kernels"]; Exit[1]
]
