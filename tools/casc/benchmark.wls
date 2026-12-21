#!/usr/bin/env wolframscript
(* Run from the repository root. See bench/README.md for the paired Linux run. *)
directory = DirectoryName[$InputFileName];

assets = FileNameJoin[{DirectoryName[directory, 2], "wl", "THVMLink", "Assets"}];

Get[FileNameJoin[{directory, "benchmark_tables.wl"}]];

fail[reason_] := (
    Print[reason];
    Exit[1]
)

ensure[result_] := If[FailureQ[result], fail["Could not write result"], result]

args = Rest[$ScriptCommandLine];

If[ ! MatchQ[
    args
    ,
    {"plan" | "report", _String}
    | {"plan" | "report", _String, _String}
    | {"report", _String, _String, _String}
    | {"collect", _String, _String, _String, _String}
],
    fail[
        "Expected plan OUTPUT [INPUT] or report OUTPUT [INPUT [CONTROL]] or collect OUTPUT INPUT.parquet THVM_REV VAMPIRE_VERSION"
    ]
];

{mode, folder} = Take[args, 2];

If[! DirectoryQ[folder], CreateDirectory[folder, CreateIntermediateDirectories -> True]];

path[name_] := FileNameJoin[{folder, name}]

input = If[Length[args] >= 3, args[[3]], FileNameJoin[{assets, "casc_15s.parquet"}]];

load[file_] := Replace[Import[file, "Parquet"], tab_Tabular :> cascInputs[tab]]

table = load[input];

If[Head[table] =!= Tabular || Length[table] != 9823, fail["Expected the CASC15s asset with 9,823 permitted rows"]];

Switch[ mode,
    "plan",
        ensure[Export[path["manifest.tsv"], cascManifest[table], "TSV", "TextDelimiters" -> None]]
    ,
    "collect",
        files = path["table." <> ToString[#]]& /@ Range[0, 24];
        If[! AllTrue[files, FileExistsQ], fail["Incomplete CASC run"]];
        rows = Join @@ (cascReadResults /@ files);
        If[ FileExistsQ[path["integrity.tsv"]],
            rows = cascFinalRows[rows, Rest[cascReadResults[path["integrity.tsv"]]]];
            If[FailureQ[rows], fail[rows]]
        ];
        measured = cascMerge[table, rows];
        If[Head[measured] =!= Tabular, fail[measured]];
        measured = cascVersions[measured, args[[4]], args[[5]]];
        result = path["casc_15s.parquet"];
        If[ExpandFileName[result] == ExpandFileName[input], fail["Output would overwrite input"]];
        ensure[Export[result, measured, "Parquet"]];
        If[Normal[Import[result, "Parquet"]] =!= Normal[measured], fail["Parquet round trip failed"]];
        Print[result]
    ,
    "report",
        If[ ! SubsetQ[ColumnKeys[table], Join[cascFields, {"THVMRevision", "VampireVersion"}]],
            fail["Expected paired results with strict checks"]
        ];
        editions = Import[FileNameJoin[{assets, "casc_editions.parquet"}], "Parquet"];
        control = Switch[ Length[args],
            2,
                load[FileNameJoin[{assets, "casc_15s_v501.parquet"}]]
            ,
            4,
                load[Last[args]]
            ,
            _,
                None
        ];
        If[control =!= None && Head[control] =!= Tabular, fail["Expected a paired control"]];
        stats = cascStatistics[table, editions];
        ensure[cascExport[path["Results.tsv"], table]];
        KeyValueMap[ensure[cascExport[path[#1 <> ".tsv"], #2]]&, stats];
        Print[First[Normal[stats["Overall"]]]];
        Get[FileNameJoin[{directory, "benchmark_report.wl"}]];
        Scan[ensure, cascReport[folder, table, stats, editions, control]]
]
