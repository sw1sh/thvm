---
Template: TechNote
Name: CASCBenchmarks
Title: 7. CASC and TPTP Benchmarks
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/CASCBenchmarks
Keywords: [CASC, TPTP, benchmarks, Vampire, TFindProof, theorem proving, ATP, TProofObject, Tabular, Parquet, FOF, UEQ, TFA, THF, FNT]
RelatedGuides: [THVMLink]
RelatedTutorials: [ATP, AtpMethods, Disproof, TPTPImport, Waldmeister]
---

[TFindProof]() runs its full automated theorem proving (ATP) portfolio inside the Wolfram Kernel through `THVMLink`'s LibraryLink library, without launching any external binary. This tutorial loads the raw per-problem benchmark tables bundled as Apache Parquet (`Tabular`) paclet assets of `WolframInstitute/THVMLink`, computes every aggregation and chart live in Wolfram Language with [Tabular](), compares in-process [TFindProof]() against Vampire 5.0.1 across all 26 CADE ATP System Competition (CASC) editions (2001 `CASC-JC` through 2026 `CASC-J13`), across the entire Thousands of Problems for Theorem Provers (TPTP) v10.0.0 library (all 27,053 problems), and at the official 120-second CASC wall-clock timeout, and reproduces representative problems live inside the kernel.

| | |
| --- | --- |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASC15s"]</code> | raw 15-second per-problem outcomes across all 9,824 unique CASC problems in TPTP v10.0.0 (`Tabular`) |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASCEditions"]</code> | raw problem-to-division membership across all 26 CASC editions, 2001 to 2026 (`Tabular`) |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASCOfficial"]</code> | raw historical official CASC division totals and winning scores (`Tabular`) |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "TPTPResults"]</code> | raw 5-second per-problem outcomes across all 27,053 TPTP v10.0.0 problems (`Tabular`) |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASC120s"]</code> | raw 120-second official-timeout outcomes on 300 stratified TPTP v10.0.0 problems (`Tabular`) |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASCSamples"]</code> | ten self-contained representative CASC and TPTP problems across all ten logic classes (`Tabular`) |
| <code>[TFindProof]()["TPTP" -> *text*, "Status", [TimeConstraint]() -> 15]</code> | run the in-process CASC portfolio on TPTP text inside the Wolfram Kernel |

## Experimental setup and raw Tabular assets

All measurements run against TPTP v10.0.0 on x86-64 Linux, one CPU per problem:

- **In-process `TFindProof`**: the portfolio that `TFindProof["TPTP" -> text, "Status", TimeConstraint -> w]` runs inside the Wolfram Kernel through the THVMLink library, with no external `FindProof` binary (`$TPTPInProcess === True`). One unified portfolio handles all problem classes automatically. The 15-second table measures the current release, run through `bin/tptp_inproc`, the same library entry without a kernel, on 16-vCPU machines with 14 problems at a time. The 5-second and 120-second tables measure an earlier build, before the portfolio changes the 15-second table reflects, run in Wolfram 15.0.1 on a 32-vCPU host with no overlap between provers.
- **Vampire 5.0.1**: official release binary (`commit 1b13eaf`), invoked on the 32-vCPU host with `--mode portfolio --schedule casc --cores 1 -t w -p off` on theorem divisions and `--mode portfolio --schedule casc_sat` on non-theorem and satisfiable divisions (`SAT`, `FNT`, `TFN`, `THN`, `TNT`). The public Vampire 5.0.1 release binary parses and proves typed higher-order (`THF`) problems natively, but runs a generic first-order schedule on them rather than the separate competition higher-order build. Official historical CASC scoreboard figures are joined in alongside these numbers for comparison.

Only raw per-problem records are stored in the paclet assets. Load all six Parquet assets directly as native [Tabular]() objects:

```wl
tables = AssociationMap[
    Import[PacletObject["WolframInstitute/THVMLink"]["AssetLocation", #], "Parquet"] &,
    {"CASC15s", "CASCEditions", "CASCOfficial", "TPTPResults", "CASC120s", "CASCSamples"}
];
```

Inspect the dimensions of the six raw [Tabular]() assets:

```wl
Tabular @ KeyValueMap[<|"Asset" -> #1, "Rows" -> Length[#2], "Columns" -> Length[ColumnKeys[#2]]|> &, tables]
```

Define a helper that annotates any raw benchmark [Tabular]() with boolean solved and soundness-mismatch columns from the raw SZS status strings:

```wl
annotateSolved[tab_Tabular] := With[{
    solved = {"Theorem", "Unsatisfiable", "ContradictoryAxioms", "Satisfiable", "CounterSatisfiable"},
    unsat = {"Theorem", "Unsatisfiable", "ContradictoryAxioms"},
    sat = {"Satisfiable", "CounterSatisfiable"}
},
    TransformColumns[
        tab,
        {
            "THVMSolved" -> Function[MemberQ[solved, #THVMStatus]],
            "VampireSolved" -> Function[MemberQ[solved, #VampireStatus]],
            "Mismatch" -> Function[
                (MemberQ[unsat, #THVMStatus] && MemberQ[sat, #VampireStatus]) ||
                (MemberQ[sat, #THVMStatus] && MemberQ[unsat, #VampireStatus])
            ]
        }
    ]
];
```

Define a cumulative solve-time cactus curve helper over a wall-time grid:

```wl
cactusCurve[times_List, grid_List] := With[{t = #}, {t, Total[UnitStep[t - times]]}] & /@ grid;
```

Annotate the 15-second CASC table (`casc15`), the 5-second full TPTP v10.0.0 table (`tptp`), and the 120-second official-timeout table (`tptp120`):

```wl
casc15 = annotateSolved[tables["CASC15s"]];
```

```wl
tptp = annotateSolved[tables["TPTPResults"]];
```

```wl
tptp120 = annotateSolved[tables["CASC120s"]];
```

Join the raw CASC edition membership table with `casc15` to build the per-edition 15-second CASC view:

```wl
cascJoined = JoinAcross[tables["CASCEditions"], casc15, "Problem", "Inner"];
```

Compute the top-level 15-second summary across all 26 CASC editions live from `casc15`:

```wl
Tabular[{<|
    "Editions" -> Length[Union[Normal[tables["CASCEditions"][All, "Edition"]]]],
    "UniqueCASCProblems" -> Length[casc15],
    "THVMSolved" -> Count[Normal[casc15[All, "THVMSolved"]], True],
    "VampireSolved" -> Count[Normal[casc15[All, "VampireSolved"]], True],
    "THVMOnly" -> Length[Select[casc15, #THVMSolved && !#VampireSolved &]],
    "VampireOnly" -> Length[Select[casc15, !#THVMSolved && #VampireSolved &]],
    "Mismatches" -> Count[Normal[casc15[All, "Mismatch"]], True]
|>}]
```

## All 26 CASC editions (2001 to 2026, 15-second wall limit)

At a 15-second wall-clock limit across all 9,824 unique CASC problems present in TPTP v10.0.0, in-process [TFindProof]() solves **6,737 / 9,824 (68.58%)**, compared with Vampire 5.0.1 (`casc` + `casc_sat`) at **6,487 / 9,824 (66.03%)**, with **1,250 problems solved only by in-process [TFindProof]()** and 1,000 only by Vampire, **0 soundness mismatches** and **0 crashes**. In-process [TFindProof]() solves more than Vampire in 15 of the 26 editions, from `CASC-J5` (2010) through `CASC-J13` (2026) except `CASC-29` and `CASC-30`. The lead comes from `THF` (1,584 vs 499, 68.1% vs 21.5%), where the public Vampire binary runs a first-order schedule; Vampire solves more in every other category, 5,988 against 5,153 outside `THF`.

Aggregate solve rates per CASC edition live with [AggregateRows]() and plot 2001 (`CASC-JC`) through 2026 (`CASC-J13`):

```wl
With[{
    byEdition = SortBy[
        TransformColumns[
            AggregateRows[
                cascJoined,
                {
                    "Tested" -> Function[Length[#THVMSolved]],
                    "THVMSolved" -> Function[Count[#THVMSolved, True]],
                    "VampireSolved" -> Function[Count[#VampireSolved, True]]
                },
                {"Edition", "Year"}
            ],
            {
                "THVMPct" -> Function[Round[100.0 #THVMSolved / #Tested, 0.01]],
                "VampirePct" -> Function[Round[100.0 #VampireSolved / #Tested, 0.01]]
            }
        ],
        #Year &
    ]
},
    ListLinePlot[
        {
            Values[Normal[byEdition[All, {"Year", "THVMPct"}]]],
            Values[Normal[byEdition[All, {"Year", "VampirePct"}]]]
        },
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotMarkers -> {Automatic, Small},
        PlotLegends -> Placed[{"TFindProof (in-process, 15s)", "Vampire 5.0.1 (casc + casc_sat, 15s)"}, Above],
        Frame -> True,
        FrameLabel -> {"CASC Edition Year (2001 CASC-JC through 2026 CASC-J13)", "Problems Solved (%)"},
        PlotLabel -> "All 26 CASC Editions: In-Process TFindProof vs Vampire 5.0.1 (15s Wall)",
        PlotRange -> {{2000.5, 2026.5}, {25, 95}},
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

Deduplicate `(Division, Problem)` pairs and compare unique-problem 15-second solve rates across the 9 major CASC divisions (`FOF`, `MIX`, `UEQ`, `EPR`, `FNT`, `SAT`, `TFA`, `TFN`, `THF`):

```wl
With[{
    divOrder = {"FOF", "MIX", "UEQ", "EPR", "FNT", "SAT", "TFA", "TFN", "THF"},
    divUnique = JoinAcross[
        Tabular[Map[<|"Division" -> #[[1]], "Problem" -> #[[2]]|> &,
            Union[Normal[tables["CASCEditions"][All, {"Division", "Problem"}]]]]],
        casc15,
        "Problem",
        "Inner"
    ]
},
    With[{
        byDiv = Association @ Map[
            Function[r, r["Division"] -> {Round[100.0 r["THVM"] / r["Tested"], 0.1], Round[100.0 r["Vamp"] / r["Tested"], 0.1]}],
            Normal @ AggregateRows[
                divUnique,
                {
                    "Tested" -> Function[Length[#THVMSolved]],
                    "THVM" -> Function[Count[#THVMSolved, True]],
                    "Vamp" -> Function[Count[#VampireSolved, True]]
                },
                "Division"
            ]
        ]
    },
        BarChart[
            Lookup[byDiv, divOrder],
            ChartLabels -> {Placed[divOrder, Below], None},
            ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
            ChartLegends -> Placed[{"TFindProof (in-process, 15s)", "Vampire 5.0.1 (casc + casc_sat, 15s)"}, Above],
            Frame -> True,
            FrameLabel -> {"CASC Division (Unique TPTP v10.0.0 Problems)", "Solved (%)"},
            PlotLabel -> "CASC Division Solve Rates Across All 26 Editions (15s Wall)",
            PlotRange -> {0, 100},
            GridLines -> {None, Automatic},
            ImageSize -> Large
        ]
    ]
]
```

Compute and plot the cumulative solve-time cactus curve over all 9,824 unique CASC problems up to the 15-second cutoff:

```wl
With[{
    grid = Subdivide[0.0, 15.0, 60],
    thvmTimes = Normal[Select[casc15, #THVMSolved &][All, "THVMTime"]],
    vampTimes = Normal[Select[casc15, #VampireSolved &][All, "VampireTime"]]
},
    ListLinePlot[
        {cactusCurve[thvmTimes, grid], cactusCurve[vampTimes, grid]},
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotLegends -> Placed[{"TFindProof (in-process, 15s)", "Vampire 5.0.1 (casc + casc_sat, 15s)"}, Above],
        Frame -> True,
        FrameLabel -> {"Wall Time Cutoff (s)", "Cumulative Unique CASC Problems Solved"},
        PlotLabel -> "Solve-Time Profile Across 9,824 Unique CASC Problems (15s Wall)",
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

Compare the 15-second solves of the current release with the 5-second solves of the earlier build, category by category, by joining `casc15` with the 5-second `tptp` table; the difference combines the longer time limit with the portfolio changes between the two builds:

```wl
With[{
    joined = JoinAcross[
        casc15[All, {"Problem", "Category", "THVMSolved"}],
        RenameColumns[tptp[All, {"Problem", "THVMSolved"}], "THVMSolved" -> "THVMSolved5s"],
        "Problem",
        "Inner"
    ]
},
    SortBy[
        TransformColumns[
            AggregateRows[
                joined,
                {
                    "UniqueCASC" -> Function[Length[#THVMSolved]],
                    "Solved5s" -> Function[Count[#THVMSolved5s, True]],
                    "Solved15s" -> Function[Count[#THVMSolved, True]]
                },
                "Category"
            ],
            "Delta" -> Function[#Solved15s - #Solved5s]
        ],
        -#Delta &
    ]
]
```

Join recent per-division 15-second aggregates (`CASC-28` through `CASC-J13`, 2021 to 2026) with `tables["CASCOfficial"]` to show the 15-second scores alongside the published historical CASC division winners (which ran with full competition multi-core budgets of 120 to 300 seconds):

```wl
With[{
    recentDivs = AggregateRows[
        Select[cascJoined, #Year >= 2021 &],
        {
            "Tested" -> Function[Length[#THVMSolved]],
            "TFindProof (15s)" -> Function[Count[#THVMSolved, True]],
            "Vampire 5.0.1 (15s)" -> Function[Count[#VampireSolved, True]]
        },
        {"Edition", "Year", "Division"}
    ]
},
    SortBy[
        JoinAcross[recentDivs, tables["CASCOfficial"], {"Edition", "Year", "Division"}, "Left"][
            All,
            {"Edition", "Year", "Division", "Tested", "TFindProof (15s)", "Vampire 5.0.1 (15s)", "OfficialWinner", "OfficialSolved"}
        ],
        {#Year, #Division} &
    ]
]
```

## Full TPTP v10.0.0 library (all 27,053 problems)

Separately from CASC selection, both provers were evaluated across the entire TPTP v10.0.0 release (all 27,053 problems) at a 5-second wall-clock limit, with the earlier build of the portfolio. In-process [TFindProof]() solves **14,921 / 27,053 (55.15%)** versus Vampire 5.0.1's **14,865 / 27,053 (54.95%)** (+56 solves overall), with **0 soundness mismatches against Vampire** and **0 crashes**, including **2,143 problems solved by in-process [TFindProof]() that Vampire 5.0.1 did not solve within 5 seconds**.

Aggregate the full 27,053-problem table across all 10 standard TPTP v10.0.0 categories (`CNF`, `FNT`, `FOF`, `SAT`, `TF0`, `TF1`, `TFA`, `THF`, `TXF`, `UEQ`):

```wl
With[{
    mainCats = {"CNF", "FNT", "FOF", "SAT", "TF0", "TF1", "TFA", "THF", "TXF", "UEQ"}
},
    With[{
        byCat = AggregateRows[
            Select[tptp, MemberQ[mainCats, #Category] &],
            {
                "Total" -> Function[Length[#THVMSolved]],
                "THVMSolved" -> Function[Count[#THVMSolved, True]],
                "VampireSolved" -> Function[Count[#VampireSolved, True]]
            },
            "Category"
        ]
    },
        With[{
            byCatPct = Association @ Map[
                Function[r, r["Category"] -> {Round[100.0 r["THVMSolved"] / r["Total"], 0.1], Round[100.0 r["VampireSolved"] / r["Total"], 0.1]}],
                Normal[byCat]
            ]
        },
            BarChart[
                Lookup[byCatPct, mainCats],
                ChartLabels -> {Placed[mainCats, Below], None},
                ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
                ChartLegends -> Placed[{"TFindProof (in-process WL, 5s: 14,921/27,053)", "Vampire 5.0.1 (5s: 14,865/27,053)"}, Above],
                Frame -> True,
                FrameLabel -> {"TPTP v10.0.0 Category", "Solved (%)"},
                PlotLabel -> "Full TPTP v10.0.0 Library (27,053 Problems): Category Solve Rates (5s Wall)",
                PlotRange -> {0, 100},
                GridLines -> {None, Automatic},
                ImageSize -> Large
            ]
        ]
    ]
]
```

Bin all 27,053 problems live into official TPTP difficulty rating tiers (`0.00` easiest through `1.00` hardest). On the `0.01-0.25` rating tier (4,452 problems), in-process [TFindProof]() solves **92.5%** versus Vampire 5.0.1's **74.0%**, and solves **61 rating-`1.00` problems** within 5 seconds:

```wl
With[{
    ratingOrder = {"0.00", "0.01-0.25", "0.26-0.50", "0.51-0.75", "0.76-0.99", "1.00", "Unrated"},
    ratingBucket = Function[r,
        Which[
            MissingQ[r], "Unrated",
            r == 0.0, "0.00",
            r <= 0.25, "0.01-0.25",
            r <= 0.50, "0.26-0.50",
            r <= 0.75, "0.51-0.75",
            r < 1.0, "0.76-0.99",
            True, "1.00"
        ]
    ]
},
    With[{
        byRating = Association @ Map[
            Function[r, r["Bucket"] -> {Round[100.0 r["THVM"] / r["Total"], 0.1], Round[100.0 r["Vamp"] / r["Total"], 0.1]}],
            Normal @ AggregateRows[
                TransformColumns[tptp, "Bucket" -> Function[ratingBucket[#Rating]]],
                {
                    "Total" -> Function[Length[#THVMSolved]],
                    "THVM" -> Function[Count[#THVMSolved, True]],
                    "Vamp" -> Function[Count[#VampireSolved, True]]
                },
                "Bucket"
            ]
        ]
    },
        BarChart[
            Lookup[byRating, ratingOrder],
            ChartLabels -> {Placed[ratingOrder, Below], None},
            ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
            ChartLegends -> Placed[{"TFindProof (in-process WL, 5s)", "Vampire 5.0.1 (casc + casc_sat, 5s)"}, Above],
            Frame -> True,
            FrameLabel -> {"TPTP v10.0.0 Difficulty Rating Bucket", "Solved (%)"},
            PlotLabel -> "Full TPTP v10.0.0 Solve Rate by Difficulty Rating (27,053 Problems, 5s)",
            PlotRange -> {0, 100},
            GridLines -> {None, Automatic},
            ImageSize -> Large
        ]
    ]
]
```

Plot the cumulative solve-time cactus curve across all 27,053 TPTP v10.0.0 problems:

```wl
With[{
    grid = Subdivide[0.0, 5.0, 50],
    thvmTimes = Normal[Select[tptp, #THVMSolved &][All, "THVMTime"]],
    vampTimes = Normal[Select[tptp, #VampireSolved &][All, "VampireTime"]]
},
    ListLinePlot[
        {cactusCurve[thvmTimes, grid], cactusCurve[vampTimes, grid]},
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotLegends -> Placed[{"TFindProof (in-process WL)", "Vampire 5.0.1"}, Above],
        Frame -> True,
        FrameLabel -> {"Wall Time Cutoff (s)", "Cumulative TPTP v10.0.0 Problems Solved"},
        PlotLabel -> "Full TPTP v10.0.0 Solve-Time Profile (27,053 Problems, 5s Wall)",
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

## Official 120-second CASC timeout (300 stratified problems)

At the official CASC wall-clock time limit of 120 seconds per problem on a stratified 300-problem TPTP v10.0.0 suite (30 problems drawn from each of the 10 main categories), the earlier build of in-process [TFindProof]() solves **250 / 300 (83.3%)**, ahead of Vampire 5.0.1's **247 / 300 (82.3%)**, with **0 soundness mismatches** and **0 crashes**, leading on `THF` (20 vs 10), `TXF` (28 vs 25), and `TF0` (24 vs 22), tying on `TFA` (27 vs 27) and `TF1` (26 vs 26), and within one solve on `SAT` (29 vs 30), `UEQ` (25 vs 26), and `FOF` (24 vs 25):

```wl
With[{
    mainCats = {"CNF", "FNT", "FOF", "SAT", "TF0", "TF1", "TFA", "THF", "TXF", "UEQ"},
    byCat120 = Association @ Map[
        Function[r, r["Category"] -> {r["THVM"], r["Vamp"]}],
        Normal @ AggregateRows[
            tptp120,
            {
                "THVM" -> Function[Count[#THVMSolved, True]],
                "Vamp" -> Function[Count[#VampireSolved, True]]
            },
            "Category"
        ]
    ]
},
    BarChart[
        Lookup[byCat120, mainCats],
        ChartLabels -> {Placed[mainCats, Below], None},
        ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
        ChartLegends -> Placed[{"TFindProof (in-process WL, 120s: 250/300)", "Vampire 5.0.1 (120s: 247/300)"}, Above],
        Frame -> True,
        FrameLabel -> {"TPTP v10.0.0 Category (30 Problems Each)", "Problems Solved (out of 30)"},
        PlotLabel -> "Official 120-Second CASC Timeout Benchmark (300 Stratified TPTP v10.0.0 Problems)",
        PlotRange -> {0, 32},
        GridLines -> {None, Automatic},
        ImageSize -> Large
    ]
]
```

Compare how both provers scale from 0 to 120 seconds across the 300 stratified problems:

```wl
With[{
    grid = {0.05, 0.1, 0.25, 0.5, 1, 2, 5, 10, 15, 30, 60, 90, 120},
    thvmTimes = Normal[Select[tptp120, #THVMSolved &][All, "THVMTime"]],
    vampTimes = Normal[Select[tptp120, #VampireSolved &][All, "VampireTime"]]
},
    ListLinePlot[
        {cactusCurve[thvmTimes, grid], cactusCurve[vampTimes, grid]},
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotMarkers -> {Automatic, Small},
        PlotLegends -> Placed[{"TFindProof (in-process WL)", "Vampire 5.0.1"}, Above],
        Frame -> True,
        FrameLabel -> {"Wall Time Cutoff (s)", "Cumulative Problems Solved (out of 300)"},
        PlotLabel -> "Solve-Time Scaling up to Official 120-Second CASC Timeout",
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

## Live in-process reproduction in Wolfram Language

Verify that the native in-process LibraryLink entry is active (no external `FindProof` binary is needed):

```wl
$TPTPInProcess
```
<!-- => True -->

Reproduce all 10 self-contained CASC and TPTP sample problems bundled in the `"CASCSamples"` [Tabular]() asset (spanning `FOF`, `UEQ`, `FNT`, `CNF`, `SAT`, `TF0`, `TF1`, `TFA`, `TXF`, and `THF`) directly inside the Wolfram Kernel:

```wl
liveResults = Tabular @ Map[
    Function[s,
        With[{res = AbsoluteTiming[TFindProof["TPTP" -> s["TPTP"], "Status", TimeConstraint -> 5]]},
            <|
                "Problem" -> s["Problem"],
                "Category" -> s["Category"],
                "Expected" -> s["Expected"],
                "LiveStatus" -> res[[2]],
                "Match" -> (res[[2]] === s["Expected"]),
                "LiveSec" -> Round[res[[1]], 0.001]
            |>
        ]
    ],
    Normal[tables["CASCSamples"]]
]
```

Confirm that every live solve matches its expected SZS status:

```wl
AllTrue[Normal[liveResults[All, "Match"]], TrueQ]
```
<!-- => True -->

Calling [TFindProof]() on a TPTP problem with no property specification returns a general [TProofObject]() directly, carrying the proof type, logic, derivation graph, and rule-dispatched verifier. Prove the `TFA` arithmetic CASC sample (`ARI721_1`) in-process:

```wl
proof = TFindProof[
    "TPTP" -> First[Normal[Select[tables["CASCSamples"], #Category === "TFA" &][All, "TPTP"]]],
    TimeConstraint -> 5
]
```
<!-- => a TProofObject summary box: Type TypedArithmetic, Status Theorem -->

Verify the in-process derivation with its native `"ProofFunction"`:

```wl
proof["ProofFunction"][]
```

Display the layered derivation graph of the in-process proof:

```wl
proof["ProofGraph"]
```
