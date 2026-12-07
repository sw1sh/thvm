---
Template: TechNote
Name: CASCBenchmarks
Title: 7. CASC and TPTP Benchmarks
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/CASCBenchmarks
Keywords: [CASC, TPTP, benchmarks, Vampire, TFindProof, theorem proving, ATP, TProofObject, FOF, UEQ, TFA, THF, FNT]
RelatedGuides: [THVMLink]
RelatedTutorials: [ATP, AtpMethods, Disproof, TPTPImport, Waldmeister]
---

[TFindProof]() runs its full automated theorem proving (ATP) portfolio inside the Wolfram Kernel through `THVMLink`'s LibraryLink library, without launching any external binary. This tutorial loads the benchmark datasets bundled as paclet assets of `WolframInstitute/THVMLink`, compares in-process [TFindProof]() against Vampire 5.0.1 across all 26 CADE ATP System Competition (CASC) editions (2001 `CASC-JC` through 2026 `CASC-J13`) and separately across the full Thousands of Problems for Theorem Provers (TPTP) v10.0.0 library (all 27,053 problems), and reproduces representative problems live inside the kernel.

| | |
| --- | --- |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASCBenchmarks"]</code> | head-to-head results across all 26 CASC editions (2001 to 2026) and historical official winners |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "TPTPBenchmarks"]</code> | full TPTP v10.0.0 (27,053 problems at 5s) and stratified 300-problem cross-category (15s) results |
| <code>[PacletObject]()["WolframInstitute/THVMLink"]["AssetLocation", "CASCSamples"]</code> | ten self-contained representative CASC and TPTP problems across all ten logic classes |
| <code>[TFindProof]()["TPTP" -> *text*, "Status", [TimeConstraint]() -> 5]</code> | run the in-process CASC portfolio on TPTP text inside the Wolfram Kernel |
| <code>[TFindProof]()["TPTP" -> *text*]</code> | return a general [TProofObject]() with derivation graph and verifier |

## Experimental setup and assets

All head-to-head measurements were collected sequentially on the same 32-CPU x86-64 Linux host (1 core per problem, zero CPU overlap between provers) against TPTP v10.0.0:

- **In-process `TFindProof`**: `TFindProof["TPTP" -> text, "Status", TimeConstraint -> w]` inside Wolfram 15.0.1 with `THVM_FINDPROOF` unset and no external `FindProof` binary (`$TPTPInProcess === True`). One unified portfolio handles all problem classes automatically.
- **Vampire 5.0.1**: official release binary (`commit 1b13eaf`), invoked with `--mode casc --cores 1 --memory_limit 2048 -t w`, and with `--mode portfolio --schedule casc_sat` on non-theorem and satisfiable divisions (`SAT`, `FNT`, `TFN`, `THN`, `TNT`). Note that the public Vampire 5.0.1 release binary parses and proves typed higher-order (`THF`) problems natively, but runs a generic first-order schedule on them rather than the separate competition higher-order build; official historical CASC scoreboard figures are included alongside the same-hardware numbers for transparency.

Load the three paclet assets into one Association:

```wl
assets = AssociationMap[
    Import[PacletObject["WolframInstitute/THVMLink"]["AssetLocation", #], "RawJSON"] &,
    {"CASCBenchmarks", "TPTPBenchmarks", "CASCSamples"}
];
```

Inspect the top-level CASC summary across all 26 editions (9,824 unique CASC problems present in TPTP v10.0.0 out of 10,769 selected across 2001 to 2026):

```wl
Dataset[KeyTake[assets["CASCBenchmarks"]["metadata"], {
    "editions_count", "year_range", "time_limit_sec",
    "unique_casc_problems_tested", "unique_thvm_solved",
    "unique_vampire_solved", "unique_thvm_only",
    "unique_vampire_only", "unique_mismatches"
}]]
```

## All 26 CASC editions (2001 to 2026)

At a uniform 5-second wall-clock limit across all 9,824 unique CASC problems present in TPTP v10.0.0, in-process [TFindProof]() solves **5,398 / 9,824 (54.95%)** compared with Vampire 5.0.1's **5,564 / 9,824 (56.64%)**, with **0 soundness mismatches**. In-process [TFindProof]() wins 7 of the 26 editions outright (`CASC-J7`, `CASC-25`, `CASC-J8`, `CASC-26`, `CASC-J9`, `CASC-27`, and `CASC-J11`) and finishes within 8 problems on `CASC-J13` (2026: 454 vs 462).

Plot solve rate (%) across all 26 CASC editions from 2001 (`CASC-JC`) through 2026 (`CASC-J13`):

```wl
With[{editions = assets["CASCBenchmarks"]["editions"]},
    ListLinePlot[
        {{#["year"], #["totals"]["thvm_pct"]} & /@ editions, {#["year"], #["totals"]["vampire_pct"]} & /@ editions},
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotMarkers -> {Automatic, Small},
        PlotLegends -> Placed[{"TFindProof (in-process WL, 5s)", "Vampire 5.0.1 (casc + casc_sat, 5s)"}, Above],
        Frame -> True,
        FrameLabel -> {"CASC Edition Year (2001 CASC-JC through 2026 CASC-J13)", "Problems Solved (%)"},
        PlotLabel -> "All 26 CASC Editions: In-Process TFindProof vs Vampire 5.0.1 (5s Wall)",
        PlotRange -> {{2000.5, 2026.5}, {25, 90}},
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

Compare unique-problem solve rates by CASC division across the 26 editions (`FOF`, `MIX`, `UEQ`, `EPR`, `FNT`, `SAT`, `TFA`, `TFN`, `THF`):

```wl
With[{
    divOrder = {"FOF", "MIX", "UEQ", "EPR", "FNT", "SAT", "TFA", "TFN", "THF"},
    divSummary = assets["CASCBenchmarks"]["division_summary"]
},
    BarChart[
        {divSummary[#]["thvm_unique_pct"], divSummary[#]["vampire_unique_pct"]} & /@ divOrder,
        ChartLabels -> {Placed[divOrder, Below], None},
        ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
        ChartLegends -> Placed[{"TFindProof (in-process WL, 5s)", "Vampire 5.0.1 (casc + casc_sat, 5s)"}, Above],
        Frame -> True,
        FrameLabel -> {"CASC Division (Unique TPTP v10.0.0 Problems)", "Solved (%)"},
        PlotLabel -> "CASC Division Solve Rates Across All 26 Editions (5s Wall)",
        PlotRange -> {0, 100},
        GridLines -> {None, Automatic},
        ImageSize -> Large
    ]
]
```

Plot the cumulative solve-time cactus curve over all 9,824 unique CASC problems up to the 5-second cutoff:

```wl
With[{cactus = assets["CASCBenchmarks"]["cactus_unique_5s"]},
    ListLinePlot[
        {cactus["thvm"], cactus["vampire"]},
        PlotStyle -> {Directive[RGBColor[0.12, 0.47, 0.71], Thick], Directive[RGBColor[0.84, 0.15, 0.16], Thick, Dashed]},
        PlotLegends -> Placed[{"TFindProof (in-process WL)", "Vampire 5.0.1"}, Above],
        Frame -> True,
        FrameLabel -> {"Wall Time Cutoff (s)", "Cumulative Unique CASC Problems Solved"},
        PlotLabel -> "Solve-Time Profile Across 9,824 Unique CASC Problems (2001 to 2026)",
        GridLines -> Automatic,
        ImageSize -> Large
    ]
]
```

Inspect a summary table of recent editions (`CASC-28` through `CASC-J13`), showing same-hardware 5-second scores alongside the published historical CASC division winners (which ran with full competition multi-core budgets of 120 to 300 seconds):

```wl
Dataset @ Flatten @ Map[
    Function[ed,
        KeyValueMap[
            Function[{div, d},
                <|
                    "Edition" -> "CASC-" <> ed["edition"] <> " (" <> ToString[ed["year"]] <> ")",
                    "Division" -> div,
                    "Tested" -> d["tested_tptp10"],
                    "TFindProof (5s)" -> d["thvm_solved"],
                    "Vampire 5.0.1 (5s)" -> d["vampire_solved"],
                    "Official Winner (CASC)" -> d["official_winner"],
                    "Official Score" -> d["official_winner_solved"]
                |>
            ],
            ed["divisions"]
        ]
    ],
    Select[assets["CASCBenchmarks"]["editions"], #["year"] >= 2021 &]
]
```

## Full TPTP v10.0.0 library (all 27,053 problems)

Separately from CASC selection, both provers were evaluated across the entire TPTP v10.0.0 release (all 27,053 problems) at a 5-second wall-clock limit. In-process [TFindProof]() solves **13,653 / 27,053 (50.47%)** versus Vampire 5.0.1's **14,865 / 27,053 (54.95%)**, including **1,855 problems solved by in-process [TFindProof]() that Vampire 5.0.1 did not solve within 5 seconds** (among them 181 `FOF`, 46 `TXF`, 32 `TFA`, 32 `TF0`, 31 `CNF`, 30 `UEQ`, 16 `TF1`, 16 `SAT`, and 1,468 `THF` problems).

Compare solve rates across all 10 standard TPTP v10.0.0 categories (`CNF`, `FNT`, `FOF`, `SAT`, `TF0`, `TF1`, `TFA`, `THF`, `TXF`, `UEQ`):

```wl
With[{
    cats = assets["TPTPBenchmarks"]["full_tptp10_5s"]["main_10_categories"],
    catData = assets["TPTPBenchmarks"]["full_tptp10_5s"]["categories"]
},
    BarChart[
        {catData[#]["thvm_pct"], catData[#]["vampire_pct"]} & /@ cats,
        ChartLabels -> {Placed[cats, Below], None},
        ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
        ChartLegends -> Placed[{"TFindProof (in-process WL, 5s)", "Vampire 5.0.1 (casc + casc_sat, 5s)"}, Above],
        Frame -> True,
        FrameLabel -> {"TPTP v10.0.0 Category", "Solved (%)"},
        PlotLabel -> "Full TPTP v10.0.0 Library (27,053 Problems): Category Solve Rates (5s Wall)",
        PlotRange -> {0, 100},
        GridLines -> {None, Automatic},
        ImageSize -> Large
    ]
]
```

Break down the full 27,053-problem TPTP v10.0.0 evaluation by official TPTP difficulty rating bucket (`0.00` easiest through `1.00` hardest). On the `0.01-0.25` rating tier (4,452 problems), in-process [TFindProof]() solves **90.7%** versus Vampire 5.0.1's **74.0%**, and solves 8 rating-`1.00` problems within 5 seconds:

```wl
With[{buckets = assets["TPTPBenchmarks"]["full_tptp10_5s"]["rating_buckets"]},
    BarChart[
        {#["thvm_pct"], #["vampire_pct"]} & /@ buckets,
        ChartLabels -> {Placed[#["bucket"] & /@ buckets, Below], None},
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
```

Plot the cumulative solve-time cactus curve across all 27,053 TPTP v10.0.0 problems:

```wl
With[{cactus = assets["TPTPBenchmarks"]["full_tptp10_5s"]["cactus_5s"]},
    ListLinePlot[
        {cactus["thvm"], cactus["vampire"]},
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

## Stratified 300-problem TPTP v10.0.0 suite (15s)

At a longer 15-second wall-clock limit on a stratified 300-problem TPTP v10.0.0 sample (30 problems drawn from each of the 10 main categories; note that this is a balanced TPTP v10.0.0 cross-category benchmark rather than a single CASC year), in-process [TFindProof]() solves **237 / 300 (79.0%)** versus Vampire 5.0.1's **236 / 300 (78.7%)**, with 0 soundness mismatches, beating or tying Vampire 5.0.1 on 6 of the 10 categories (`CNF`, `TF1`, `TFA`, `THF`, `TXF`, and overall):

```wl
With[{
    cats = assets["TPTPBenchmarks"]["full_tptp10_5s"]["main_10_categories"],
    s300Cats = assets["TPTPBenchmarks"]["stratified_300_15s"]["categories"]
},
    BarChart[
        {s300Cats[#]["thvm_solved"], s300Cats[#]["vampire_solved"]} & /@ cats,
        ChartLabels -> {Placed[cats, Below], None},
        ChartStyle -> {RGBColor[0.12, 0.47, 0.71], RGBColor[0.84, 0.15, 0.16]},
        ChartLegends -> Placed[{"TFindProof (in-process WL, 15s: 237/300)", "Vampire 5.0.1 (15s: 236/300)"}, Above],
        Frame -> True,
        FrameLabel -> {"TPTP v10.0.0 Category (30 Problems Each)", "Problems Solved (out of 30)"},
        PlotLabel -> "Stratified 300-Problem TPTP v10.0.0 Benchmark (15s Wall)",
        PlotRange -> {0, 32},
        GridLines -> {None, Automatic},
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

Reproduce all 10 self-contained CASC and TPTP sample problems bundled in the `"CASCSamples"` paclet asset (spanning `FOF`, `UEQ`, `FNT`, `CNF`, `SAT`, `TF0`, `TF1`, `TFA`, `TXF`, and `THF`) directly inside the Wolfram Kernel:

```wl
liveResults = Map[
    Function[s,
        With[{res = AbsoluteTiming[TFindProof["TPTP" -> s["tptp"], "Status", TimeConstraint -> 5]]},
            <|
                "Problem" -> s["name"],
                "Category" -> s["category"],
                "Expected" -> s["expected_status"],
                "LiveStatus" -> res[[2]],
                "Match" -> (res[[2]] === s["expected_status"]),
                "LiveSec" -> Round[res[[1]], 0.001]
            |>
        ]
    ],
    assets["CASCSamples"]["samples"]
];
```

Inspect the live in-process outcomes across all 10 logic classes:

```wl
Dataset[liveResults]
```

Confirm that every live solve matches its recorded SZS status:

```wl
AllTrue[liveResults, TrueQ[#["Match"]] &]
```
<!-- => True -->

Calling [TFindProof]() on a TPTP problem with no property specification returns a general [TProofObject]() directly, carrying the proof type, logic, derivation graph, and rule-dispatched verifier. Prove the `TFA` arithmetic CASC sample (`ARI721_1`) in-process:

```wl
proof = TFindProof[
    "TPTP" -> SelectFirst[assets["CASCSamples"]["samples"], #["category"] === "TFA" &]["tptp"],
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
