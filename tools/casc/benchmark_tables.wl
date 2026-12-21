(* The fields match the five leading columns from benchmark_casc.sh and the
   four measurements from benchmark_pair.c. Times are seconds, including startup. *)
cascReadResults[file_] := Import[file, "TSV", "MissingValuePattern" -> None]

(* New runs leave out two models of an attack on a security module.
   One of them is among the 9,824 available problems. Older
   tables drop the same row, so every comparison has 9,823. *)
cascExcluded = {"SWV238+1", "SWV238-10"};

cascInputs[tab_Tabular] := Select[tab, ! MemberQ[cascExcluded, #Problem]&]

cascManifest[tab_Tabular] := Values /@ Normal[tab[All, {"Problem", "Category", "ReferenceDivision", "Expected"}]]

cascPolarity[status_] := Switch[ status,
    "Theorem" | "Unsatisfiable" | "ContradictoryAxioms",
        1
    ,
    "Satisfiable" | "CounterSatisfiable",
        -1
    ,
    _,
        0
]

cascFields = Join[
    {"PairOrder", "Core", "Problem", "ReferenceDivision", "FirstProver"}
    ,
    Flatten[Map[
        Function[prefix,
            prefix <> #& /@ {
                "Status",
                "Time",
                "CPUTime",
                "MaxRSSKiB",
                "ExitCode",
                "StartBlocks",
                "EndBlocks"
            }
        ]
        ,
        {"THVM", "Vampire", "THVMCheck", "StrictCheck"}
    ]]
] /. {"THVMCheckStatus" -> "THVMCheck", "StrictCheckStatus" -> "StrictCheck"};

cascMeasureQ[measurement_] := MatchQ[
    measurement
    ,
    {
        _String,
        _Real ? NonNegative,
        _Real ? NonNegative,
        _Integer ? NonNegative,
        _Integer ? NonNegative,
        _Integer ? NonNegative,
        _Integer ? NonNegative
    }
]

(* A check with a placeholder status never spawned a checker process. *)
cascChecksQ[row_] := Module[{checks = Partition[Drop[row, 19], 7], skipped},
    skipped = Which[
        cascPolarity[row[[6]]] != 1,
            "-"
        ,
        Min[row[[{11, 12}]]] == 0,
            "NoProof"
        ,
        True,
            None
    ];
    If[ skipped === None,
        AllTrue[
            checks,
            ! MemberQ[{"", "-", "NoProof"}, First[#]] && cascPolarity[First[#]] == 0 && #[[2]] > 0&
        ],
        checks === ConstantArray[{skipped, 0., 0., 0, 0, 0, 0}, 2]
    ]
]

(* A failed portfolio can print a child status before its own final answer.
   Accept a correction only from matching logs, and only to a non-solve. *)
cascFinalRows[rows_List, audit_List] := Module[{data = rows, changed, from, to, code, first, last},
    If[ Dimensions[rows] =!= {Length[rows], Length[cascFields]}
    || Dimensions[audit] =!= {Length[rows], 17}
    || rows[[All, {1, 3}]] =!= audit[[All, {1, 2}]],
        Return[Failure["LogIndex", <||>]]
    ];
    Do[
        {code, first, last} = columns;
        changed = Flatten[Position[MapThread[UnsameQ, {audit[[All, first]], audit[[All, last]]}], True]];
        Do[
            {from, to} = audit[[i, {first, last}]];
            If[ rows[[i, code + 4]] == 0
            || ! MemberQ[{from, to}, rows[[i, code]]]
            || ! MemberQ[{"Timeout", "GaveUp", "Error", "Unknown"}, to],
                Return[Failure["LogStatus", <|"Problem" -> rows[[i, 3]]|>], Module]
            ];
            data[[i, code]] = to
            ,
            {i, changed}
        ]
        ,
        {columns, {{6, 11, 16}, {13, 12, 17}}}
    ];
    data
]

cascRowQ[row_, previous_] := And[
    MatchQ[row[[2]], _Integer ? NonNegative],
    row[[{3, 4}]] === Lookup[previous, {"Problem", "ReferenceDivision"}],
    row[[5]] === If[EvenQ[First[row]], "T", "V"],
    AllTrue[Partition[Drop[row, 5], 7], cascMeasureQ],
    row[[7]] > 0 && row[[14]] > 0,
    FreeQ[row[[{6, 13}]], "" | "-" | "NoProof"],
    (row[[10]] == 0 || cascPolarity[row[[6]]] == 0),
    (row[[17]] == 0 || cascPolarity[row[[13]]] == 0),
    cascChecksQ[row]
]

cascMerge[previous_Tabular, rows_List] := Module[{n = Length[previous], order, original, aligned, index, history, fields},
    If[ Dimensions[rows] =!= {n, Length[cascFields]} || n == 0,
        Return[Failure["Dimensions", <|"Dimensions" -> Dimensions[rows]|>]]
    ];
    order = Range[0, n - 1];
    original = Normal[previous];
    If[ rows[[All, 1]] =!= order || ! DuplicateFreeQ[rows[[All, 3]]] || ! CoprimeQ[n, 3691],
        Return[Failure["Plan", <||>]]
    ];
    aligned = rows[[Ordering[Mod[3691 order, n]]]];
    index = FirstPosition[
        MapThread[cascRowQ, {aligned, original}],
        Except[True],
        Missing[],
        {1},
        Heads -> False
    ];
    If[ ListQ[index],
        Return[Failure["Measurement", <|"Row" -> First[index], "Problem" -> aligned[[First[index], 3]]|>]]
    ];
    history = <|
        "PreviousTHVMStatus" -> "THVMStatus",
        "PreviousTHVMTime" -> "THVMTime",
        "PreviousTHVMCheck" -> "THVMCheck",
        "PreviousVampireStatus" -> "VampireStatus",
        "PreviousVampireTime" -> "VampireTime",
        "EarlierTHVMStatus" -> "PreviousTHVMStatus",
        "EarlierTHVMTime" -> "PreviousTHVMTime"
    |>;
    fields = {"Domain", "Category", "SPC", "Rating", "Expected"};
    Tabular @ MapThread[
        Function[{old, row},
            Join[
                KeyTake[old, Prepend[fields, "Problem"]],
                AssociationThread[cascFields, row],
                AssociationThread[Keys[history], Lookup[old, Values[history]]]
            ]
        ]
        ,
        {original, aligned}
    ]
]

(* Compare time on conclusive answers with the same polarity. Use division
   membership only for grouping, never to decide whether an answer counts. *)
cascSummary[rows_List] := Module[{
    n = Length[rows],
    t,
    v,
    t0,
    v0,
    expected,
    tt,
    vt,
    agree,
    tCommon,
    vCommon,
    ratios,
    solved,
    by,
    gained,
    conflict
},
    {t, v, t0, v0, expected} = (cascPolarity /@ Lookup[rows, #]&)
    /@ {"THVMStatus", "VampireStatus", "PreviousTHVMStatus", "PreviousVampireStatus", "Expected"};
    {tt, vt} = Lookup[rows, #]& /@ {"THVMTime", "VampireTime"};
    agree = t v;
    tCommon = Pick[tt, agree, 1];
    vCommon = Pick[vt, agree, 1];
    ratios = vCommon / tCommon;
    solved[s_] := Total[Abs[s]];
    by[s_, times_, deadline_] := Count[Pick[times, Abs[s], 1], x_ /; x <= deadline];
    gained[new_, old_] := solved[Pick[new, old, 0]];
    conflict = MapThread[Min, {expected t, expected v}];
    <|
        "Tested" -> n,
        "THVM" -> solved[t],
        "Vampire" -> solved[v],
        "Difference" -> solved[t] - solved[v],
        "Common" -> Length[tCommon],
        "Opposite" -> Count[agree, -1],
        "THVMOnly" -> gained[t, v],
        "VampireOnly" -> gained[v, t],
        "Neither" -> Count[Abs[t] + Abs[v], 0],
        "HeaderConflict" -> Count[conflict, -1],
        "THVMFaster" -> Count[Sign[vCommon - tCommon], 1],
        "VampireFaster" -> Count[Sign[vCommon - tCommon], -1],
        "EqualTime" -> Count[Sign[vCommon - tCommon], 0],
        "THVMCommonSeconds" -> Total[tCommon],
        "VampireCommonSeconds" -> Total[vCommon],
        "THVMTotalSeconds" -> Total[tt],
        "VampireTotalSeconds" -> Total[vt],
        "THVMCPUSeconds" -> Total[Lookup[rows, "THVMCPUTime"]],
        "VampireCPUSeconds" -> Total[Lookup[rows, "VampireCPUTime"]],
        "THVMPAR2" -> (Total[Pick[tt, Abs[t], 1]] + 30 (n - solved[t])) / n,
        "VampirePAR2" -> (Total[Pick[vt, Abs[v], 1]] + 30 (n - solved[v])) / n,
        "MedianRatio" -> If[ratios === {}, Missing["NoPairs"], Median[ratios]],
        "GeometricRatio" -> If[ratios === {}, Missing["NoPairs"], Exp[Mean[Log[ratios]]]],
        "THVMBy1" -> by[t, tt, 1],
        "VampireBy1" -> by[v, vt, 1],
        "THVMBy5" -> by[t, tt, 5],
        "VampireBy5" -> by[v, vt, 5],
        "THVMBy15" -> by[t, tt, 15],
        "VampireBy15" -> by[v, vt, 15],
        "Refutations" -> Count[t, 1],
        "ModelsOrSaturation" -> Count[t, -1],
        "LegacyGood" -> Count[Lookup[rows, "THVMCheck"], "VerifiedGood"],
        "StrictGood" -> Count[Lookup[rows, "StrictCheck"], "VerifiedGood"],
        "PreviousTHVM" -> solved[t0],
        "THVMGained" -> gained[t, t0],
        "THVMLost" -> gained[t0, t],
        "PreviousVampire" -> solved[v0],
        "VampireGained" -> gained[v, v0],
        "VampireLost" -> gained[v0, v]
    |>
]

cascBy[rows_List, key_] := Tabular[KeyValueMap[
    Function[{k, group}, Join[<|key -> k|>, cascSummary[group]]],
    KeySort @ GroupBy[rows, #[key]&]
]]

cascVersions[table_Tabular, build_String, release_String] := TransformColumns[
    table,
    {"THVMRevision" -> Function[build], "VampireVersion" -> Function[release]}
]

cascExport[path_, table_Tabular] := Export[
    path,
    Prepend[Values /@ Normal[table], ColumnKeys[table]],
    "TSV",
    "TextDelimiters" -> None
]

cascEditionGroups[rows_List, editions_Tabular, year_Integer] := Module[{index, byDivision, appearances, shared},
    index = AssociationThread[Lookup[rows, "Problem"], rows];
    byDivision = KeySort @ GroupBy[
        Select[Normal[editions], #Year == year && KeyExistsQ[index, #Problem]&],
        #Division& -> (#Problem&),
        DeleteDuplicates
    ];
    appearances = Flatten[Values[byDivision]];
    shared = Keys[Select[Counts[appearances], # > 1&]];
    Join[
        <|"All" -> Lookup[index, DeleteDuplicates[appearances]]|>,
        Lookup[index, #]& /@ byDivision,
        If[shared === {}, <||>, <|"Shared" -> Lookup[index, shared]|>]
    ]
]

cascStatistics[table_Tabular, editions_Tabular] := Module[
    {rows = Normal[table], index, members, membership, groups, checks, byYear, byDivision, status}
    ,
    index = AssociationThread[Lookup[rows, "Problem"], rows];
    (* Each year and each division count a name once. Their denominators overlap. *)
    members = Select[Normal[editions], KeyExistsQ[index, #Problem]&];
    membership[key_] := KeyValueMap[
        Function[{value, names},
            Join[<|key -> value|>, cascSummary[Lookup[index, DeleteDuplicates[names]]]]
        ]
        ,
        KeySort @ GroupBy[members, #[key]& -> (#Problem&)]
    ];
    byYear = Tabular @ membership["Year"];
    byDivision = Tabular @ membership["Division"];
    groups = Map[Append[#, "Group" -> If[#Category == "THF", "THF", "Other"]]&, rows];
    checks = AggregateRows[
        table,
        {"Count" -> Function[Length[#Problem]]},
        {"THVMStatus", "THVMCheck", "StrictCheck"}
    ];
    status = AggregateRows[
        table,
        {"Count" -> Function[Length[#Problem]]},
        {"THVMStatus", "VampireStatus"}
    ];
    <|
        "Overall" -> Tabular[{cascSummary[rows]}],
        "Category" -> cascBy[rows, "Category"],
        "Group" -> cascBy[groups, "Group"],
        "ReferenceDivision" -> cascBy[rows, "ReferenceDivision"],
        "FirstProver" -> cascBy[rows, "FirstProver"],
        "Year" -> byYear,
        "Division" -> byDivision,
        "Checks" -> SortBy[checks, -#Count&],
        "Status" -> SortBy[status, -#Count&]
    |>
]

(* The comparison between releases is separate from the historical
   measurements. It requires the same build, inputs and starting order. *)
cascComparison[primary_Tabular, control_Tabular] := Module[{a = Normal[primary], b = Normal[control], fields, keep, names},
    fields = {
        "Problem",
        "Category",
        "ReferenceDivision",
        "Expected",
        "SPC",
        "PairOrder",
        "FirstProver",
        "THVMRevision"
    };
    keep = {"THVMStatus", "THVMTime", "VampireStatus", "VampireTime", "VampireVersion"};
    names = ("Control" <> #&) /@ keep;
    If[ Length[a] == 0
    || Length[a] != Length[b]
    || ! AllTrue[{primary, control}, SubsetQ[ColumnKeys[#], Join[fields, keep]]&]
    || ! AllTrue[fields, Lookup[a, #] === Lookup[b, #]&]
    || ! DuplicateFreeQ[Lookup[a, "Problem"]]
    || ! SameQ @@ Lookup[a, "THVMRevision"]
    || ! AllTrue[{a, b}, SameQ @@ Lookup[#, "VampireVersion"]&]
    || a[[1, "VampireVersion"]] === b[[1, "VampireVersion"]],
        Return[Failure["Control", <||>]]
    ];
    MapThread[Join[#1, AssociationThread[names, Lookup[#2, keep]]]&, {a, b}]
]

cascChangeSummary[group_, rows_List] := Module[{t, v, tc, vc, solved, gain, states, onlyT, onlyV, both, neither},
    {t, v, tc, vc} = (cascPolarity /@ Lookup[rows, #]&)
    /@ {"THVMStatus", "VampireStatus", "ControlTHVMStatus", "ControlVampireStatus"};
    solved[x_] := Total[Abs[x]];
    gain[x_, y_] := solved[Pick[x, y, 0]];
    states = Transpose[{t, tc, v, vc}];
    onlyT = Count[states, {1, 1, 0, 0} | {-1, -1, 0, 0}];
    onlyV = Count[states, {0, 0, 1, 1} | {0, 0, -1, -1}];
    both = Count[states, {1, 1, 1, 1} | {-1, -1, -1, -1}];
    neither = Count[states, {0, 0, 0, 0}];
    <|
        "Group" -> group,
        "Tested" -> Length[rows],
        "ControlTHVM" -> solved[tc],
        "THVM" -> solved[t],
        "THVMGained" -> gain[t, tc],
        "THVMLost" -> gain[tc, t],
        "ControlVampire" -> solved[vc],
        "Vampire" -> solved[v],
        "VampireGained" -> gain[v, vc],
        "VampireLost" -> gain[vc, v],
        "OnlyTHVM" -> onlyT,
        "OnlyVampire" -> onlyV,
        "Both" -> both,
        "Neither" -> neither,
        "Other" -> Length[rows] - onlyT - onlyV - both - neither,
        "THVMOpposite" -> Count[t tc, -1],
        "VampireOpposite" -> Count[v vc, -1]
    |>
]

cascChanges[rows_List] := Tabular[Join[
    {
        cascChangeSummary["All", rows],
        cascChangeSummary["Non-THF", Select[rows, #Category != "THF"&]]
    },
    KeyValueMap[cascChangeSummary, KeySort @ GroupBy[rows, #Category&]]
]]
