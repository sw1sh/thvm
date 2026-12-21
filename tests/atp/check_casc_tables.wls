(* wolframscript -f tests/atp/check_casc_tables.wls *)
Get[FileNameJoin[{DirectoryName[$InputFileName, 3], "tools", "casc", "benchmark_tables.wl"}]];

assert[condition_, description_] := If[ ! TrueQ[condition],
    Print["Failed ", description];
    Exit[1]
]

previous = Tabular[MapIndexed[
    Function[{name, index},
        <|
            "Problem" -> name,
            "Domain" -> "ABC",
            "Category" -> "CNF",
            "SPC" -> "CNF",
            "Rating" -> 0.1,
            "Expected" -> "Unknown",
            "ReferenceDivision" -> "UEQ",
            "THVMStatus" -> "Timeout",
            "THVMTime" -> 15.,
            "VampireStatus" -> "Unsatisfiable",
            "VampireTime" -> 0.1,
            "THVMCheck" -> "-",
            "PreviousTHVMStatus" -> "GaveUp",
            "PreviousTHVMTime" -> N[First[index]]
        |>
    ]
    ,
    {"ABC001-1", "ABC002-1", "ABC003-1", "ABC004-1"}
]];

assert[
    cascInputs[previous] === previous && Normal[cascInputs[Tabular[<|"Problem" -> #|>& /@ {"SWV238+1", "SWV237+1", "SWV238-10"}]]] === {<|"Problem" -> "SWV237+1"|>},
    "excluded inputs"
];

run[status_, seconds_, blocks_] := {
    status,
    N[seconds],
    N[seconds],
    If[seconds == 0, 0, 100],
    0,
    blocks,
    blocks
}

answers = {{"Unsatisfiable", "Unknown"}, {"Timeout", "-"}, {"GaveUp", "-"}, {"Satisfiable", "-"}};

rows = Table[
    Join[
        {i, 1, "ABC00" <> ToString[1 + Mod[3691 i, 4]] <> "-1", "UEQ", If[EvenQ[i], "T", "V"]},
        run[answers[[i + 1, 1]], 1/100, 1],
        run["Timeout", 15, 0],
        run[If[i == 0, "VerifiedGood", "-"], If[i == 0, 1/1000, 0], 0],
        run[answers[[i + 1, 2]], If[i == 0, 1/500, 0], 0]
    ]
    ,
    {i, 0, 3}
];

temp = CreateTemporary[];

Export[temp, rows, "TSV", "TextDelimiters" -> None];

assert[
    cascReadResults[temp][[All, {6, 13, 20, 27}]] === rows[[All, {6, 13, 20, 27}]],
    "preserve Unknown and - in TSV"
];

DeleteFile[temp];

aborted = ReplacePart[rows, {{1, 13} -> "Satisfiable", {1, 17} -> 1}];

assert[FailureQ[cascMerge[previous, aborted]], "a failed child cannot earn a solve"];

audit = Map[
    Join[Take[#, {1, 1}], {#[[3]]}, ConstantArray["-", 8], #[[{6, 13}]], {"-", "-", 0}, #[[{6, 13}]]]&,
    rows
];

audit[[1, 12]] = "Satisfiable";

assert[
    cascFinalRows[aborted, audit] === ReplacePart[aborted, {1, 13} -> "Timeout"],
    "final portfolio status"
];

assert[FailureQ[cascFinalRows[aborted, Reverse[audit]]], "reject a mismatched status audit"];

assert[
    FailureQ[cascFinalRows[rows, ReplacePart[audit, {1, 16} -> "Timeout"]]],
    "a clean answer cannot be changed"
];

merged = cascMerge[previous, rows];

assert[Head[merged] === Tabular, "create a typed result table"];

members = Tabular[Map[
    AssociationThread[{"Year", "Division", "Problem"}, #]&
    ,
    {
        {2001, "FOF", "ABC001-1"},
        {2026, "UEQ", "ABC002-1"},
        {2026, "UEQ", "ABC002-1"},
        {2026, "FOF", "ABC003-1"},
        {2026, "FNT", "ABC003-1"},
        {2026, "FOF", "ABC004-1"},
        {2026, "FOF", "ABSENT"}
    }
]];

selection = cascEditionGroups[Normal[merged], members, 2026];

assert[
    (Length /@ selection) === <|"All" -> 3, "FNT" -> 1, "FOF" -> 2, "UEQ" -> 1, "Shared" -> 1|>,
    "count a shared problem once overall and once in each division"
];

assert[
    Lookup[selection["Shared"], "Problem"] === {"ABC003-1"},
    "duplicates within one division do not count as overlap"
];

firstRow = First[Normal[merged]];

assert[
    firstRow["THVMCheck"] === "VerifiedGood" && firstRow["StrictCheck"] === "Unknown",
    "two checker profiles"
];

assert[
    firstRow["PreviousVampireStatus"] === "Unsatisfiable" && firstRow["EarlierTHVMStatus"] === "GaveUp",
    "history"
];

assert[Normal[merged[All, "PairOrder"]] === {0, 3, 2, 1}, "restore manifest order"];

assert[
    Normal[merged[All, "THVMStatus"]] === {"Unsatisfiable", "Satisfiable", "GaveUp", "Timeout"},
    "join by problem"
];

assert[cascManifest[merged] === cascManifest[previous], "preserve problem metadata"];

assert[FailureQ[cascMerge[previous, Most[rows]]], "reject incomplete input"];

partial = ReplacePart[
    rows,
    1 -> Join[
        ReplacePart[Take[First[rows], 19], 12 -> 0],
        run["NoProof", 0, 0],
        run["NoProof", 0, 0]
    ]
];

assert[Head[cascMerge[previous, partial]] === Tabular, "partial output has no replay"];

Do[
    assert[FailureQ[cascMerge[previous, ReplacePart[rows, change]]], ToString[change]]
    ,
    {
        change
        ,
        {
            {2, 3} -> "ABC001-1",
            {1, 1} -> 1,
            {1, 4} -> "SAT",
            {2, 5} -> "T",
            {1, 7} -> -1.,
            {2, 6} -> "-",
            {1, 13} -> "",
            {1, 11} -> 0,
            {1, 20} -> "NoProof",
            {1, 21} -> 0.,
            {1, 27} -> "Unsatisfiable",
            {3, 21} -> 0.1,
            {3, 30} -> 125,
            {3, 27} -> "VerifiedGood",
            {1, 20} -> Missing["NotAvailable"]
        }
    }
];

totals = cascSummary[Normal[merged]];

assert[
    Lookup[totals, {"Tested", "THVM", "Vampire", "Common", "Neither"}] === {4, 2, 0, 0, 2}, "partition"
];

assert[
    Lookup[totals, {"THVMGained", "THVMLost", "VampireGained", "VampireLost"}] === {2, 0, 0, 4},
    "churn"
];

assert[
    totals["StrictGood"] === 0 && totals["Refutations"] === 1,
    "count checked proofs separately"
];

paired = MapThread[
    Join[#1, <|"VampireStatus" -> #2, "VampireTime" -> #3|>]&,
    {
        Normal[merged],
        {"Unsatisfiable", "Unsatisfiable", "Theorem", "Timeout"},
        {0.1, 0.001, 15.1, 15.}
    }
];

totals = cascSummary[paired];

assert[
    Lookup[totals, {"Common", "Opposite", "THVMFaster", "VampireFaster"}] === {1, 1, 1, 0},
    "compare times on agreement"
];

assert[totals["VampireBy15"] === 2 && totals["Vampire"] === 3, "apply elapsed cutoff"];

assert[Length[Normal @ cascBy[paired, "FirstProver"]] === 2, "group starting order"];

Get[FileNameJoin[{DirectoryName[$InputFileName, 3], "tools", "casc", "benchmark_report.wl"}]];

tagged = cascVersions[merged, "123abc", "5.1.2"];

assert[
    Normal[tagged[All, "VampireVersion"]] === ConstantArray["5.1.2", 4],
    "retain Vampire release"
];

assert[
    Normal[tagged[All, "THVMRevision"]] === ConstantArray["123abc", 4],
    "retain FindProof revision"
];

view = CASCGraphics`explorerData[paired, cascEditionGroups[paired, members, 2026]];

assert[First[view["J13  /  Shared"]["Final"]] === 1, "overlapping division filter"];

assert[view["All problems"]["15 s"] === {4, 2, 2, 0, 4}, "notebook elapsed cutoff"];

assert[view["Category  /  CNF"]["Final"] === {4, 2, 3, 0, 4}, "notebook category"];

assert[view["Division  /  UEQ"]["Final"] === view["All problems"]["Final"], "notebook division"];

before = cascVersions[Tabular[paired], "123abc", "5.0.1"];

compare = cascComparison[tagged, before];

assert[ListQ[compare], "matched repeated run"];

overall = First[Normal[cascChanges[compare]]];

assert[
    Lookup[overall, {"Tested", "ControlTHVM", "THVM", "ControlVampire", "Vampire"}] === {
        4,
        2,
        2,
        3,
        0
    },
    "compare both complete runs"
];

assert[
    Lookup[overall, {"THVMGained", "THVMLost", "VampireGained", "VampireLost"}] === {0, 0, 0, 3},
    "same build control"
];

assert[
    Lookup[overall, {"OnlyTHVM", "OnlyVampire", "Both", "Neither", "Other"}] === {0, 0, 0, 1, 3},
    "stable one-sided answers require both pairs"
];

assert[FailureQ[cascComparison[tagged, tagged]], "different releases required"];

assert[
    FailureQ[cascComparison[tagged, Tabular[ReplacePart[Normal[before], {2, "Expected"} -> "Theorem"]]]],
    "mismatched header"
];

assert[
    FailureQ[cascComparison[tagged, cascVersions[merged, "456def", "5.0.1"]]], "equal builds required"
];

assert[
    FailureQ[cascComparison[tagged, Tabular[Reverse[Normal[before]]]]],
    "reject mismatched pairs"
];

assert[FailureQ[cascComparison[tagged, Tabular[Rest[Normal[before]]]]], "reject missing pairs"];

assert[
    CASCGraphics`explorerData[compare, cascEditionGroups[compare, members, 2026]]["All problems"]["Final"]
    === {4, 2, 0, 2, 3, 0, 4}
    ,
    "notebook distinguishes control from historical scores"
];

Print["CASC table checks passed"]
