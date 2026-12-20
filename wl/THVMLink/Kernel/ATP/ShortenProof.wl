(* ::Package:: *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

SetUsage[
    TShortenProof,
                        "TShortenProof[File[src$], File[dst$]] shortens a single-goal FindProof completion certificate, verifies it by strict replay and writes it beside the original. It returns an association with the original and final inference counts, the number of improvements and the output file.
The option \"Hints\" supplies other certificate files proved from the same axiom. MaxIterations bounds feedback passes. \"SearchDepth\", \"TermLimit\" and \"StateLimit\" bound the search from each endpoint."
];

$AtpClausalProver;

Begin["`Private`"];

$shortenProofScript = FileNameJoin[{DirectoryName[$InputFileName, 3], "Assets", "shorten_proof.py"}];

Options[TShortenProof] = {
    "Hints" -> {},
    MaxIterations -> 3,
    "SearchDepth" -> 5,
    "TermLimit" -> 7,
    "StateLimit" -> 25000
};

TShortenProof[File[src_String], File[dst_String], OptionsPattern[]] := Module[{hints = OptionValue["Hints"], limits, paths, output, checker, command, run, info},
    limits = OptionValue[{MaxIterations, "SearchDepth", "TermLimit", "StateLimit"}];
    If[ ! MatchQ[hints, {File[_String]...}] || ! AllTrue[limits, IntegerQ[#] && Positive[#]&],
        Return[Failure["InvalidProofOptions", <|"Limits" -> limits, "Hints" -> hints|>]]
    ];
    paths = ExpandFileName /@ Prepend[First /@ hints, src];
    output = ExpandFileName[dst];
    If[ ! AllTrue[paths, FileType[#] === File&]
    || FileExistsQ[output]
    || DirectoryName[output] =!= DirectoryName[First[paths]],
        Return[Failure["InvalidProofFiles", <|"Sources" -> paths, "Output" -> output|>]]
    ];
    checker = $AtpClausalProver;
    If[! StringQ[checker], Return[Failure["FindProofUnavailable", <||>]]];
    command = Join[
        {
            "uv",
            "run",
            "--no-project",
            "python",
            $shortenProofScript,
            "--checker",
            ExpandFileName[checker],
            "-o",
            output
        }
        ,
        Riffle[{"--passes", "--depth", "--limit", "--states"}, ToString /@ limits]
        ,
        paths
    ];
    run = Quiet[RunProcess[command]];
    If[ ! AssociationQ[run] || run["ExitCode"] =!= 0,
        Return[Failure[
            "ShorteningFailed", <|"Reason" -> If[AssociationQ[run], run["StandardError"], "Cannot start uv."]|>
        ]]
    ];
    info = Quiet[ImportString[run["StandardOutput"], "RawJSON"]];
    If[ ! AssociationQ[info] || ! FileExistsQ[output],
        Return[Failure["MissingProofOutput", <|"Output" -> output|>]]
    ];
    Append[info, "Output" -> File[output]]
];

End[];

EndPackage[];
