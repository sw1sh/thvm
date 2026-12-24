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

On 9,824 distinct problems from 26 editions of the CADE ATP System Competition (CASC), [TFindProof]() reports **7,744 solves (78.83%)** and [Vampire 5.1.2](https://github.com/vprover/vampire/releases/tag/v5.1.2) reports **8,075 (82.20%)**. Each prover gets one core and 15 seconds per problem. FindProof leads by 94 in unit equational logic (UEQ). Vampire leads by 182 in first-order form (FOF). The results below distinguish the two Vampire releases and separate proof checking from search.

**Correction.** The [TFindProof]() counts from build `18c457485` are about 100 too high. That build could give two integers the same symbol after a search lane gave up, and then prove typed arithmetic (TFA) conjectures by false evaluations. It reported 273 of the 307 TFA problems, against 241 for Vampire. With only that defect fixed it solves 176 of them in a new paired run under the same limits. No other category contains interpreted arithmetic. The tables below keep the original measurements until a complete new run replaces them.

Solve counts and speed on common problems answer different questions. On the **7,382** problems where both provers reach the same conclusion, [TFindProof]() finishes first 2,759 times and Vampire 4,623 times. The comparison below separates those timings from total time spent on all problems and from proof checking.

The five measurements use the [Thousands of Problems for Theorem Provers (TPTP) library](https://tptp.org/TPTP/), version 10.0.0. The 300-problem samples and five-second library run use earlier builds of [TFindProof](). A separate 15-second run uses Vampire 5.0.1 as a control with the same FindProof build. Each count records the number of conclusive responses under the solver limit.

| Problem set | Limit | [TFindProof]() | Vampire | Release | Platform |
| --- | --- | --- | --- | --- | --- |
| 300 problems, 30 per category | 15 s | **260** | **239** | 5.0.1 | macOS, Arm64 |
| 9,824 distinct CASC problems | 15 s | **7,744** | **8,075** | 5.1.2 | Linux, x86-64 |
| Same CASC problems, control | 15 s | 7,727 | 6,654 | 5.0.1 | Linux, x86-64 |
| All 27,053 TPTP problems | 5 s | 14,921 | 14,865 | 5.0.1 | Linux, x86-64 |
| The same 300 problems | 120 s | 250 | 247 | 5.0.1 | Linux, x86-64 |

Start with the individual results, find the problems that explain each difference and check an arithmetic proof in the Wolfram Kernel. The tables and the ten example inputs ship with the paclet. The examples run with the paclet alone.

## Count the outcomes

Import the eight Parquet assets as [Tabular]() objects.

```wl
tables = AssociationMap[
    Import[PacletObject["WolframInstitute/THVMLink"]["AssetLocation", #], "Parquet"] &,
    {"TPTPSample15s", "CASC15s", "CASC15sV501", "TPTPResults", "CASC120s",
        "CASCEditions", "CASCOfficial", "CASCSamples"}
];
```

The five timing tables have one row per problem. The other tables record competition membership, official division results and self-contained inputs.

```wl
Tabular @ KeyValueMap[
    <|"Asset" -> #1, "Rows" -> Length[#2], "Columns" -> Length[ColumnKeys[#2]]|> &,
    tables
]
```
<!-- => A table of eight assets and their dimensions -->

Count a solve when the prover returns a conclusive [SZS (Sutcliffe-Zimmer-Schulz) status](https://tptp.org/Seminars/SZSOntologies/Presentation.html). Assign opposite signs to refutation and satisfiability statuses. Timeouts, errors and other inconclusive responses have sign zero. Check the proof separately.

```wl
polarity[status_] := Which[
    MemberQ[{"Theorem", "Unsatisfiable", "ContradictoryAxioms"}, status], 1,
    MemberQ[{"Satisfiable", "CounterSatisfiable"}, status], -1,
    True, 0
]
```

Add two Boolean columns for solves. Flag opposite conclusions between the provers independently of disagreements with the TPTP header. In the raw columns, `THVM` denotes the in-process prover used by [TFindProof]().

```wl
outcomes[tab_] := TransformColumns[tab, {
    "THVMSolved" -> Function[polarity[#THVMStatus] != 0],
    "VampireSolved" -> Function[polarity[#VampireStatus] != 0],
    "Opposite" -> Function[polarity[#THVMStatus] polarity[#VampireStatus] < 0],
    "HeaderConflict" -> Function[
        polarity[#Expected] polarity[#THVMStatus] < 0 ||
        polarity[#Expected] polarity[#VampireStatus] < 0
    ]
}]
```

Apply the same test to every timed run.

```wl
runs = outcomes /@ KeyTake[tables, {"TPTPSample15s", "CASC15s", "CASC15sV501", "TPTPResults", "CASC120s"}];
```

Count the overlap before comparing the totals. A problem solved by both contributes once to each total and zero to the difference.

```wl
Tabular @ KeyValueMap[
    Function[{name, tab},
        With[{
            a = Count[Normal[tab[All, "THVMSolved"]], True],
            b = Count[Normal[tab[All, "VampireSolved"]], True],
            both = Length[Select[tab, #THVMSolved && #VampireSolved &]]
        },
            <|"Asset" -> name, "THVM" -> a, "Vampire" -> b, "Both" -> both,
              "THVM only" -> a - both,
              "Vampire only" -> b - both, "Neither" -> Length[tab] - a - b + both,
              "Opposite" -> Length[Select[tab, #Opposite &]]|>
        ]
    ],
    runs
]
```
<!-- => Five runs with no opposite conclusions -->

Use [AggregateRows]() to count solves for any grouping. A positive difference favors [TFindProof]().

```wl
scores[tab_, keys_] := TransformColumns[
    AggregateRows[tab, {
        "Tested" -> Function[Length[#Problem]],
        "THVM" -> Function[Count[#THVMSolved, True]],
        "Vampire" -> Function[Count[#VampireSolved, True]]
    }, keys],
    "Difference" -> Function[#THVM - #Vampire]
]
```

## Run both provers on the same machine

The 15-second sample uses build `5b589c6a` of [TFindProof]() and the macOS release build of Vampire 5.0.1. Each prover sees the same 30 problems in each of ten categories. Equal category sizes give a small category the same influence on this total as a large one.

Check that the 15-second and 120-second samples contain exactly the same problem names and category assignments. Because the machines and builds differ, comparing their totals cannot isolate the effect of extra time.

```wl
SameQ @@ (Sort[Normal[#[All, {"Problem", "Category"}]]] & /@
    Lookup[runs, {"TPTPSample15s", "CASC120s"}])
```
<!-- => True -->

Compare counts out of 30 for each category, starting with the largest advantage for [TFindProof]().

```wl
sampleScores = SortBy[scores[runs["TPTPSample15s"], "Category"], -#Difference &]
```
<!-- => Ten categories with 30 problems in each -->

Draw the pairs of bars in the same order. The largest differences favor [TFindProof]() in `THF` (21 to 11) and `FNT` (30 to 24). Vampire leads in `CNF` (26 to 24) and `SAT` (30 to 29).

```wl
BarChart[
    Values[Normal[sampleScores[All, {"THVM", "Vampire"}]]],
    ChartLabels -> {Placed[Normal[sampleScores[All, "Category"]], Below], None},
    ChartStyle -> {StandardBlue, StandardOrange},
    ChartLegends -> Placed[{"TFindProof", "Vampire 5.0.1"}, Above],
    PlotLabel -> "Same machine, 15 seconds per problem",
    Frame -> True, FrameLabel -> {None, "Solved out of 30"},
    ImagePadding -> {{46, 8}, {26, 28}},
    PlotRange -> {0, 30}, GridLines -> {None, Automatic}, ImageSize -> Large
]
```
<!-- => Ten pairs of bars giving the number of solves out of 30 -->

A cumulative solve-time plot answers a different question. At any time on the horizontal axis, how many of the reported solves have finished? Sample elapsed times more closely near zero to show the short runs. Include process overhead even when it takes the last point past the requested limit.

```wl
solvePlot[tab_, limit_, title_, version_: "5.0.1"] := Module[{times, grid, curve},
    times = {
        Normal[Select[tab, #THVMSolved &][All, "THVMTime"]],
        Normal[Select[tab, #VampireSolved &][All, "VampireTime"]]
    };
    grid = Union[Subdivide[0., 1., 50], Subdivide[1., N[limit], 140], {Max[limit, times]}];
    curve[elapsed_] := Table[{t, Total[UnitStep[t - elapsed]]}, {t, grid}];
    ListLinePlot[
        curve /@ times,
        PlotStyle -> {Directive[StandardBlue, Thick], Directive[StandardOrange, Thick, Dashed]},
        PlotLegends -> Placed[{"TFindProof", "Vampire " <> version}, Above],
        PlotLabel -> title, Frame -> True, Axes -> False,
        FrameLabel -> {"Elapsed seconds", "Cumulative solves"},
        PlotRange -> All, GridLines -> {None, Automatic}, ImageSize -> Large
    ]
]
```

At one second Vampire leads 203 to 185. At five seconds [TFindProof]() leads 240 to 229. These are elapsed times in the same 15-second run. A shorter solver limit could change the strategies a prover tries.

```wl
solvePlot[runs["TPTPSample15s"], 15, "300 problems on the same Mac"]
```
<!-- => The curves end at 260 and 239 -->

Both solvers reach a conclusion on the same 232 problems. [TFindProof]() alone solves 28 and Vampire alone solves seven. List the seven in increasing order of Vampire's elapsed time. Each took [TFindProof]() to its time limit.

```wl
SortBy[
    Select[runs["TPTPSample15s"], #VampireSolved && ! #THVMSolved &][
        All, {"Problem", "Category", "THVMStatus", "VampireStatus", "VampireTime"}
    ],
    #VampireTime &
]
```
<!-- => Seven timeouts, starting with SWW603_2 -->

The first row illustrates how a strategy can change an answer. Vampire solved `SWW603_2` in 0.302 seconds. The [TFindProof]() portfolio ran out of time. In a separate experiment on the same input, a single strategy that restricted rewriting to equations reached its 560-step limit. Allowing the same rules to rewrite terms inside predicates such as `mem` and `distinct` gave a proof in **276 steps**. The strict checker verified all 176 records against the input. Changing a cited rewrite rule or an original axiom left the proof unverified. The table keeps the timed result.

## Replay the sample refutations

A timed status alone cannot tell us whether the prover supplied a checkable proof. Repeat each [TFindProof]() refutation with proof output enabled. The `RepeatStatus` column records the new run. If the exact timed SZS status recurs and a certificate is present, check that certificate against the original TPTP input. Run `FindProof --check` in strict mode with external proof search disabled. It can still use bounded internal proof search.

```wl
repeats = Select[runs["TPTPSample15s"], polarity[#THVMStatus] == 1 &];
```

All 189 refutations reproduced the timed status. On build `5b589c6a`, strict replay returned `VerifiedGood` for **70**, `Unknown` for **119** and `VerifiedBad` for **0**. The 71 satisfiability and countermodel reports were outside this proof check. Each check has a 13-second budget. For every `VerifiedGood` proof, repeat the check with the same certificate and one unrelated first-order axiom in place of the original problem. A dash marks an unperformed check. `Unknown` means that the checker reached no verdict.

```wl
SortBy[
    AggregateRows[repeats, {"Cases" -> Function[Length[#Problem]]},
        {"RepeatStatus", "StrictCheck", "ControlCheck"}],
    -#Cases &
]
```
<!-- => The strict checker accepted 70 of 189 refutations -->

None of the 70 controls verified. The checker rejected 69 and returned `Unknown` on one. Break down the original proof checks by category. The typed categories `TF0`, `TF1`, `TFA`, `THF` and `TXF` account for 114 of the 119 unresolved checks.

```wl
SortBy[
    AggregateRows[repeats, {
        "Refutations" -> Function[Length[#Problem]],
        "Verified" -> Function[Count[#StrictCheck, "VerifiedGood"]],
        "Unknown" -> Function[Count[#StrictCheck, "Unknown"]]
    }, "Category"],
    -#Unknown &
]
```
<!-- => Eight categories with at least one refutation -->

Look at the arithmetic problem `ARI047_1`. The conjecture asks whether −4 ≥ −4. The prover simplified it to `$true` before writing the input line of the proof. The strict checker on this build could not verify the connection to the original conjecture.

```wl
Select[repeats, #Problem === "ARI047_1" &][
    All, {"Problem", "Expected", "THVMStatus", "RepeatStatus", "StrictCheck"}
]
```
<!-- => Theorem in both runs and Unknown on strict replay -->

## Check the same proofs with a second build

Hold the problems and proof texts fixed. The checker from `8ca50caf` reads each saved proof again with `THVM_PROOFCHECK_STRICT=native`. It checks more typed proof rules and requires a recognized inference name for each untyped step. Both builds can use bounded internal proof search to establish a consequence.

The second checker also fixes an error in the first one. A proof could copy its conjecture and label the copy as a negation. That can give a false refutation. The new checker examines the cited premise and verifies the negation. All 70 proofs that passed the earlier check still pass.

```wl
SortBy[
    AggregateRows[repeats, {"Cases" -> Function[Length[#Problem]]},
        {"StrictCheck", "NativeCheck"}],
    -#Cases &
]
```
<!-- => 118 newly verified, 70 verified by both builds and one unresolved -->

The new checker verifies **188 of the 189** saved proofs. Test each accepted proof twice. First replace the input with an unrelated axiom. Then restore the original input and change the name of the first inference to an unsupported rule.

```wl
AggregateRows[
    Select[repeats, #NativeCheck === "VerifiedGood" &],
    {"Cases" -> Function[Length[#Problem]]},
    {"ChangedInputCheck", "ChangedRuleCheck"}
]
```
<!-- => 135 changed inputs rejected and 53 unresolved, all 188 changed rules unresolved -->

None of the 376 altered cases verified. These controls test the connection to the input and the treatment of unknown rules. They give no evidence about the 71 satisfiability and countermodel reports.

```wl
Select[repeats, #NativeCheck =!= "VerifiedGood" &][
    All, {"Problem", "Category", "THVMStatus", "StrictCheck", "NativeCheck"}
]
```
<!-- => DAT033_1 is the only saved proof still unverified -->

In `DAT033_1`, two included axiom files use the same labels. The saved certificate cites a fact about removing an element where it needs a fact about adding one. Tracking the exact input occurrence fixes three source formulas. A fresh 68-record proof then verifies against the original problem and both includes. The table keeps `Unknown` for the saved certificate.

## Try one strategy per problem

Can [TFindProof]() solve each of the seven problems when given a suitable strategy? Choose a strategy for each problem after examining the timed runs. Use build `8ca50caf` and the complete original input. Compare the search effort and the number of records in each verified proof. The search for `LCL093-1` counts critical pair selections. The other searches count iterations of the given-clause loop.

| Problem | Strategy choice | Search effort | Proof records |
| --- | --- | --- | --- |
| `SWW603_2` | Rewrite inside predicates | 276 steps | 176 |
| `SWV953-1` | Select the smallest negative literal | 95 steps | Model |
| `ITP397_1` | Give priority to units that mention a goal constant | 2,899 steps | 176 |
| `LCL093-1` | Encode the Horn clauses as equations | 3,731 selections | 261 |
| `ALG412-1` | Check subsumption again at selection | 3,262 steps | 207 |
| `ITP267_4` | Filter typed premises and prioritize goal units | 112 steps | 177 |
| `COM290_1` | Keep projection axioms for constructors in the goal | 170 steps | 79 |

The checker at `8ca50caf` verified all six proofs against their original inputs. Replacing the input or changing an inference name left each proof unverified. For `SWV953-1`, a separate interpretation over the natural numbers satisfies all 45 clauses. For each clause, [Z3](https://github.com/Z3Prover/z3) found no assignment that violates it. Changing the interpretation of one constructor caused 18 clauses to fail.

The seven experiments use the problem name to choose a strategy. A portfolio must choose without knowing which strategy succeeds. The timed result stays at **260 to 239**. Even the order of clause selection can depend on the time limit. For example, the strategy for `ALG412-1` uses the time left to estimate how many clauses the prover can process.

## Compare with the longer sample run

Inspect the earlier Linux run category by category. With a 120-second limit [TFindProof]() solved 250 and Vampire solved 247. They shared 225 solves. The largest differences were in `THF` (20 to 10) and first-order problems with satisfiable input, `FNT` (23 to 29).

```wl
SortBy[scores[runs["CASC120s"], "Category"], -#Difference &]
```
<!-- => Ten rows with THF first -->

Vampire had solved 232 of these problems after 15 seconds in the longer run, compared with 217 for [TFindProof](). The order reversed later in the run.

```wl
solvePlot[runs["CASC120s"], 120, "300 problems on Linux, 120-second limit"]
```
<!-- => The curves end at 250 and 247 -->

## Find the source of the CASC difference

The competition lists from 2001 through 2026 contain 10,769 distinct names. The timing table covers the 9,824 present in TPTP 10.0.0. Both provers solve 7,382 of them. The **362** solves unique to [TFindProof]() and the **693** unique to Vampire account for the difference of 331. Neither prover solves the remaining 1,387.

Use the 15-second table without joining it to the competition lists yet. This counts a problem once even if it appeared in several editions.

```wl
casc = runs["CASC15s"];
```

Group by the eight TPTP categories in this table. In `THF` the count is 1,639 to 1,796. In unit equational logic (`UEQ`) the count is 676 to 582.

```wl
SortBy[scores[casc, "Category"], -#Difference &]
```
<!-- => Eight categories with UEQ first -->

Compare the 2,326 higher-order inputs with the remaining 7,498 problems. Vampire leads by 157 in typed higher-order logic (THF). Vampire leads by 174 across the other seven categories combined.

```wl
scores[
    TransformColumns[casc, "Group" -> Function[If[#Category === "THF", "THF", "Other"]]],
    "Group"
]
```
<!-- => Differences of -157 for THF and -174 for Other -->

The table retains the previous measurements for both provers. From build `6a30a395` to `18c457485`, the [TFindProof]() count went from **7,244 to 7,744**. It gained 525 solves and lost 25. Vampire went from **6,487 to 8,075** with 1,661 gains and 73 losses. That comparison spans two releases and different machines.

```wl
changes = TransformColumns[casc, {
    "Gained" -> Function[#THVMSolved && polarity[#PreviousTHVMStatus] == 0],
    "Lost" -> Function[! #THVMSolved && polarity[#PreviousTHVMStatus] != 0]
}];
```

Count gains and losses separately. The `PreviousTHVMTime` and `PreviousVampireTime` columns retain the elapsed times from the preceding comparison. `EarlierTHVMStatus` and `EarlierTHVMTime` record build `268a8213`.

```wl
SortBy[
    AggregateRows[changes, {
        "Before" -> Function[Count[#PreviousTHVMStatus, s_ /; polarity[s] != 0]],
        "Gained" -> Function[Count[#Gained, True]],
        "Lost" -> Function[Count[#Lost, True]],
        "After" -> Function[Count[#THVMSolved, True]]
    }, "Category"],
    -#Gained &
]
```
<!-- => FOF gained 96 and lost 12 -->

Use the control run to compare the two Vampire releases on the same host. Both runs started FindProof afresh on each input. A change in the FindProof count shows how much the result can vary with the same build.

```wl
With[{summary = Function[tab,
    <|
        "FindProof build" -> First[Normal[tab[All, "THVMRevision"]]],
        "Vampire release" -> First[Normal[tab[All, "VampireVersion"]]],
        "FindProof" -> Count[Normal[tab[All, "THVMSolved"]], True],
        "Vampire" -> Count[Normal[tab[All, "VampireSolved"]], True],
        "Verified" -> Count[Normal[tab[All, "StrictCheck"]], "VerifiedGood"]
    |>
]},
    Tabular[summary /@ Lookup[runs, {"CASC15sV501", "CASC15s"}]]
]
```
<!-- => Two fresh runs of FindProof with Vampire 5.0.1 and 5.1.2 -->

In `UEQ`, FindProof solved 677 and Vampire 5.0.1 solved 576 in the control. Against 5.1.2 the counts were 676 and 582. In `FOF`, the corresponding pairs were 2,617 and 2,721, then 2,629 and 2,811.

The biggest change between the two Vampire runs is in `THF`. The count moves from 512 to 1,796. The 5.1.2 logs record a dedicated higher-order schedule on 2,089 problems. In the 5.0.1 control, 2,090 higher-order inputs went through a general first-order schedule.

## Compare elapsed times

In the first second [TFindProof]() reports 4,678 solves and Vampire reports 6,502. At five seconds the counts are 7,080 and 7,614. A cutoff at exactly 15 elapsed seconds counts 7,744 and 8,073. Startup and output can put a conclusive response past that cutoff.

```wl
solvePlot[casc, 15, "9,824 distinct CASC problems on Linux", "5.1.2"]
```
<!-- => The curves end at 7,744 and 8,075 -->

Plot `UEQ` and `FOF` separately. After one second the counts in `UEQ` are 561 for [TFindProof]() and 390 for Vampire. In `FOF` they are 1,146 and 2,209.

```wl
Column[Map[
    Function[category,
        solvePlot[Select[casc, #Category === category &], 15, category, "5.1.2"]
    ],
    {"UEQ", "FOF"}
]]
```
<!-- => Two pairs of cumulative solve curves -->

Restrict the speed comparison to matching conclusions. Retain the two times for each problem as a pair. A point above the diagonal means that [TFindProof]() finished first.

```wl
pairedTimes = Values @ Normal[
    Select[casc, #THVMSolved && #VampireSolved && ! #Opposite &][All, {"THVMTime", "VampireTime"}]
];
```

Draw both axes on the same logarithmic scale. The points nearest the diagonal have similar elapsed times.

```wl
With[{range = MinMax[Flatten[pairedTimes]]},
    ListLogLogPlot[
        {
            Select[pairedTimes, First[#] < Last[#] &],
            Select[pairedTimes, First[#] >= Last[#] &],
            Transpose[{range, range}]
        },
        Joined -> {False, False, True},
        PlotStyle -> {
            Directive[StandardBlue, Opacity[.35], PointSize[.005]],
            Directive[StandardOrange, Opacity[.35], PointSize[.005]],
            Directive[StandardGray, Dashed]
        },
        PlotRange -> {range, range}, AspectRatio -> 1,
        Frame -> True, Axes -> False, GridLines -> Automatic,
        FrameLabel -> {"TFindProof seconds", "Vampire seconds"},
        PlotLabel -> "Time on matching answers", ImageSize -> Large
    ]
]
```
<!-- => Matching answers and an equal-time diagonal -->

Sum the elapsed times on the paired subset and then on all problems. An unsuccessful search can consume the whole allowance, so the two comparisons can favor different provers.

```wl
With[{allTimes = Values @ Normal[casc[All, {"THVMTime", "VampireTime"}]]},
    <|
        "TFindProof first" -> Count[pairedTimes, {t_, v_} /; t < v],
        "Vampire first" -> Count[pairedTimes, {t_, v_} /; v < t],
        "Tied" -> Count[pairedTimes, {t_, v_} /; t == v],
        "Paired seconds" -> Round[Total[pairedTimes], .1],
        "All hours" -> Round[Total[allTimes] / 3600, .01]
    |>
]
```
<!-- => 2,759 TFindProof wins, 4,623 Vampire wins and 0 ties -->

On common solves the totals are 10,974.6 seconds for [TFindProof]() and 4,951.6 for Vampire. Summed over the entire input set, the corresponding elapsed times are 11.44 and 9.35 hours across workers.

## Distinguish an answer from a checked proof

The new run recorded 6,396 [TFindProof]() refutations. After both solver timers stopped, the same checker ran in two modes. `THVMCheck` reports the proof-text result. `StrictCheck` requests replay against the original problem, with automated theorem proving disabled as a fallback. The strict mode returned **4,425** `VerifiedGood`, **1,971** `Unknown` and **0** `VerifiedBad`. An `Unknown` verdict leaves a proof unresolved. In `UEQ`, strict replay accepted 676 of 676 refutations. In `FOF` it accepted 2,391 of 2,628.

```wl
SortBy[
    AggregateRows[casc, {"Cases" -> Function[Length[#Problem]]},
        {"THVMStatus", "THVMCheck", "StrictCheck"}],
    -#Cases &
]
```
<!-- => Counts by answer and both checker verdicts -->

The dash means that the checker did not run. The 1,348 satisfiability and countermodel reports and all Vampire answers have no replay verdict from this experiment. Inspect the proof-text flags and the FindProof runs stopped by a process or file limit.

```wl
Select[
    casc,
    #THVMCheck === "VerifiedBad" || MemberQ[{"Signal25", "HardTimeout"}, #THVMStatus] &
][
    All, {"Problem", "Category", "THVMStatus", "THVMCheck", "StrictCheck", "VampireStatus"}
]
```
<!-- => The flagged proofs, Signal25 and HardTimeout -->

The proof-text checker flags the negation of a translated conjecture in 4 typed traces. Strict replay reads the original input. For example, it returns `VerifiedGood` on `SWW577_2` and `Unknown` on `SWW599_2`.

For `SYN870-1` the solver printed `Satisfiable` but reached the 128 MiB file limit while writing its finite model. The 25-second process guard stopped `SWV541-1.010`. Both runs count as unsolved.

A strategy inside Vampire 5.1.2 printed `Satisfiable` for `LCL698^1` and then failed. The portfolio's final status was `Timeout` and its exit code was 1. This was the only run in either comparison where two different statuses appeared. The table uses the final timeout.

Opposite solver conclusions and disagreements with the input header measure different things. List the latter, keeping each input's expected status next to both solver responses.

```wl
Map[
    Function[tab,
        Select[tab, #HeaderConflict &][All, {"Problem", "Expected", "THVMStatus", "VampireStatus"}]
    ],
    Lookup[runs, {"CASC15s", "TPTPResults"}]
]
```
<!-- => One CASC header conflict and two in the full TPTP run -->

Both provers return `CounterSatisfiable` for `KRS180+1`, whose header says `Theorem`. The [TPTP errata](https://tptp.org/TPTP/Distribution/BuggedProblems-v10.0.0.txt) record a correction to its conjecture. In the five-second run [TFindProof]() also disagrees with the header of [SYN000-3](https://seetptp.tptp.org/file/TPTPWorld/TPTP/Problems/SYN/SYN000-3.p). The file describes a parser test and explicitly discounts its logical status. Both rows remain in the data.

## Compare editions and divisions

A problem can recur in several editions or divisions. Select the membership columns needed for each comparison, remove duplicate rows with [DeleteDuplicates]() and then join by problem name. An inner join leaves out the 945 historical names absent from the timing table.

```wl
members[keys_] := JoinAcross[
    Tabular[DeleteDuplicates[Normal[tables["CASCEditions"][All, Append[keys, "Problem"]]]]],
    casc, "Problem", "Inner"
]
```

Count each problem once per edition. Across 26 editions this gives 29,726 appearances.

```wl
byYear = SortBy[scores[members[{"Year", "Edition"}], {"Year", "Edition"}], #Year &];
```

[TFindProof]() leads on 3 sets of inputs and Vampire leads on 23. The most recent set contains 1,250 available problems from CASC-J13. The count there is 890 to 872. The two prover builds stay fixed across the plot. Movement along the horizontal axis changes the problems.

```wl
With[{rates = Function[key,
    {#Year, 100. #[key] / #Tested} & /@ Normal[byYear]
]},
    ListLinePlot[
        rates /@ {"THVM", "Vampire"},
        PlotStyle -> {Directive[StandardBlue, Thick], Directive[StandardOrange, Thick, Dashed]},
        PlotMarkers -> {Automatic, Small},
        PlotLegends -> Placed[{"TFindProof", "Vampire 5.1.2"}, Above],
        Frame -> True, Axes -> False, FrameLabel -> {"Edition year", "Solved (%)"},
        PlotLabel -> "15-second results on each edition's problems",
        PlotRange -> {All, {0, 100}}, GridLines -> {None, Automatic}, ImageSize -> Large
    ]
]
```
<!-- => Annual solve rates on 26 sets of competition problems -->

Look at the four divisions of CASC-J13. The unit equational lead of 84 is large enough to put [TFindProof]() ahead on the 1,250 distinct problems, even with fewer solves in `FOF` and `THF`.

```wl
j13 = Select[members[{"Year", "Division"}], #Year == 2026 &];
SortBy[scores[j13, {"Division"}], #Division &]
```
<!-- => UEQ 330 to 246, FOF 260 to 271, FNT 96 to 83 and THF 268 to 316 -->

Adding those four scores counts 100 problems twice. They occur in both `FOF` and `FNT`. Select them by name and check the contribution of the overlap.

```wl
With[{names = Function[division, Normal[Select[j13, #Division == division &][All, "Problem"]]]},
    With[{shared = Intersection[names["FOF"], names["FNT"]]},
        scores[Select[j13, #Division == "FOF" && MemberQ[shared, #Problem] &], {"Division"}]
    ]
]
```
<!-- => 100 problems, 64 solves for TFindProof and 44 for Vampire -->

Use the same colors for grouped solve rates. Each row contributes a pair of percentages.

```wl
rateChart[rows_, key_, title_, version_: "5.0.1"] := BarChart[
    ({100. #THVM, 100. #Vampire} / #Tested &) /@ rows,
    ChartLabels -> {Placed[Lookup[rows, key], Below], None},
    ChartStyle -> {StandardBlue, StandardOrange},
    ChartLegends -> Placed[{"TFindProof", "Vampire " <> version}, Above],
    Frame -> True, FrameLabel -> {None, "Solved (%)"},
    ImagePadding -> {{46, 8}, {26, 28}},
    PlotLabel -> title, PlotRange -> {0, 100},
    GridLines -> {None, Automatic}, ImageSize -> Large
]
```

Compare all 11 divisions. Within a division, count a problem only once across all years. The divisions overlap, so adding their counts would count some problems twice.

```wl
rateChart[
    SortBy[Normal[scores[members[{"Division"}], "Division"]], #Division &],
    "Division", "Distinct problems per CASC division, 15 seconds", "5.1.2"
]
```
<!-- => Eleven pairs of bars by division -->

For a breakdown that adds up to 9,824, use `ReferenceDivision`. This column records the one division assigned to each problem in the benchmark manifest. For example, the manifest assigns 2,097 problems to `THF`. The TPTP category `THF` also includes the 129 assigned to `THN` and the 100 assigned to `TNT`.

```wl
SortBy[scores[casc, "ReferenceDivision"], #ReferenceDivision &]
```
<!-- => Eleven disjoint groups totaling 9824 problems -->

Official scores use the inputs, machines and limits of each competition. For example, [CASC-J13](https://tptp.org/CASC/J13/index.html) allowed 180 seconds per problem. Join the recent results on year, edition and division, retaining both the available problem count and the official total.

```wl
With[{keys = {"Year", "Edition", "Division"}},
    SortBy[
        JoinAcross[
            scores[Select[members[keys], #Year >= 2021 &], keys],
            tables["CASCOfficial"], keys, "Left"
        ][All, {"Year", "Division", "Tested", "THVM", "Vampire", "OfficialTotal", "OfficialWinner", "OfficialSolved"}],
        {#Year, #Division} &
    ]
]
```
<!-- => Scored results with historical competition totals -->

## Examine the full TPTP library

At five seconds on all 27,053 problems, the earlier Wolfram Kernel run recorded 14,921 solves for [TFindProof]() and 14,865 for Vampire. They shared 12,778 solves. The difference of only 56 hides 2,143 solves unique to [TFindProof]() and 2,087 unique to Vampire.

Show all 13 categories, including the 481 problems classified as `NX0`, `NH0` or `OTHER`.

```wl
rateChart[
    SortBy[Normal[scores[runs["TPTPResults"], "Category"]], #Category &],
    "Category", "TPTP 10.0.0, five seconds"
]
```
<!-- => Thirteen pairs of bars by category -->

The TPTP rating describes difficulty. Keep problems with no rating separate from those rated zero.

```wl
tier[r_] := Which[
    MissingQ[r], "Unrated",
    r == 0, "0.00",
    r <= 0.25, "0.01-0.25",
    r <= 0.5, "0.26-0.50",
    r <= 0.75, "0.51-0.75",
    r < 1, "0.76-0.99",
    True, "1.00"
]
```

Among the 4,452 problems rated above zero and at most 0.25, [TFindProof]() solved 4,117 (92.5%) and Vampire solved 3,294 (74.0%). [TFindProof]() also solved 61 problems rated 1.00.

```wl
rateChart[
    SortBy[Normal[scores[
        TransformColumns[runs["TPTPResults"], "RatingBand" -> Function[tier[#Rating]]],
        "RatingBand"
    ]], #RatingBand &],
    "RatingBand", "Five-second solve rates by difficulty"
]
```
<!-- => Seven pairs of bars including the unrated problems -->

The five-second table includes 15 conclusive Vampire responses whose measured time exceeded five seconds. At exactly five elapsed seconds the Vampire count is 14,850.

```wl
solvePlot[runs["TPTPResults"], 5, "All 27,053 TPTP problems"]
```
<!-- => The curves end at 14921 and 14865 -->

Restrict the five-second run to the same 9,824 names used in the CASC comparison. [TFindProof]() solved 5,851 at five seconds and 7,744 at 15 seconds. The time limit, portfolio and host all changed between these runs.

```wl
With[{paired = JoinAcross[
    casc[All, {"Problem", "Category", "THVMSolved"}],
    RenameColumns[runs["TPTPResults"][All, {"Problem", "THVMSolved"}], "THVMSolved" -> "Earlier"],
    "Problem", "Inner"
]},
    SortBy[
        AggregateRows[paired, {
            "Tested" -> Function[Length[#Problem]],
            "FiveSeconds" -> Function[Count[#Earlier, True]],
            "FifteenSeconds" -> Function[Count[#THVMSolved, True]]
        }, "Category"],
        #Category &
    ]
]
```
<!-- => Eight categories comparing the five-second and 15-second runs -->

## Check a proof in the Wolfram Kernel

The ten inputs in `CASCSamples` contain all their own premises. They exercise ten kinds of input without reading external axiom files. Check that the library provides the in-process solver.

```wl
$TPTPInProcess
```
<!-- => True -->

Use [AbsoluteTiming]() around each [TFindProof]() call to measure the time the caller waits, including the Wolfram Language interface.

```wl
live = Tabular @ Map[
    Function[s,
        With[{result = AbsoluteTiming[
            TFindProof["TPTP" -> s["TPTP"], "Status", TimeConstraint -> 5]
        ]},
            <|"Problem" -> s["Problem"], "Category" -> s["Category"],
              "Expected" -> s["Expected"], "Reported" -> Last[result],
              "Seconds" -> Round[First[result], 0.001]|>
        ]
    ],
    Normal[tables["CASCSamples"]]
]
```
<!-- => Ten live status reports and elapsed times -->

Check whether every live call reproduces the stored expected status.

```wl
AllTrue[Normal[live], #Expected === #Reported &]
```
<!-- => True -->

Omit the `"Status"` property to obtain a [TProofObject]() for the arithmetic problem `ARI721_1`.

```wl
proof = TFindProof[
    "TPTP" -> First[Normal[Select[tables["CASCSamples"], #Problem === "ARI721_1" &][All, "TPTP"]]],
    TimeConstraint -> 5
]
```
<!-- => A TProofObject for a proved theorem in typed arithmetic -->

Run the proof object's verifier. Its report records six steps and one semantic check. This verifier operates on the Wolfram proof object. The checks in `StrictCheck` use the separate native checker and the original problem file.

```wl
proof["ProofFunction"][]
```
<!-- => Success with 6 steps checked and 1 semantic check -->

Label the proof graph with the rule used at each step. Point to a vertex to inspect the statement.

```wl
With[{steps = proof["ProofAssociation"]},
    Graph[proof["ProofGraph"],
        VertexLabels -> KeyValueMap[
            #1 -> Placed[Lookup[#2["Proof"], "Rule", #2["Role"]], After] &,
            steps
        ],
        EdgeStyle -> Directive[StandardBlue, Arrowheads[0.022]],
        VertexSize -> 0.22, ImageSize -> Large,
        ImagePadding -> {{16, 123}, {19, 19}}
    ]
]
```
<!-- => A five-vertex graph ending in resolution -->

## Reproduce the measurements

For a single problem, <code>[TFindProof]()["TPTP" -> *text*, "Status", [TimeConstraint]() -> 15]</code> calls the in-process LibraryLink solver. The executable `bin/tptp_inproc` calls the same entry point without starting a kernel. The tables count the status returned under the requested solver limit. The time columns record elapsed seconds.

**Same-machine sample.** Follow the steps in `bench/README.md` under "TPTP sample against Vampire" with the engine at `5b589c6a`, Vampire 5.0.1 and a copy of [TPTP 10.0.0](https://tptp.org/TPTP/Distribution/TPTP-v10.0.0.tgz).

Run `tools/casc/benchmark_sample.py` from the source tree containing this tutorial. It reads only the problem selection and metadata from `CASC120s` and records paired results, raw logs and binary hashes.

On macOS Arm64, one solver ran at a time with one search slot. The runner sorted problem names and alternated which prover ran first, giving each prover the first run on 150 problems. Each process had a 15-second solver limit, a 20-second external timeout and a 1,400 MiB process-group memory guard. Timing included startup. The timed run omitted `--proof` for [TFindProof](). Vampire emitted 179 proofs in competition mode despite `--proof off`. Its elapsed times include that output. Neither external guard fired. All solves finished within 15 elapsed seconds.

On this Mac the Homebrew build of Vampire reported translating instruction limits into time limits and warned that it did not recognize the internal options `sil` and `i`. On 30 problems it also warned that the `z3` choice of Boolean satisfiability (SAT) solver was unavailable. All 30 `THF` logs reported a general first-order schedule. The results describe this release and configuration.

The follow-up script `tools/casc/replay_sample.py` verifies the solver hash before rerunning refutations. It writes the extended table to a separate directory. The measured solver used `-O2` and the checker used `-O1`.

Run `tools/casc/recheck_sample.py` on that directory with `FindProof` built at `8ca50caf` using `-O1`. The script compares the saved problem with the TPTP input and the certificate with the solver log. It adds the three later verdicts, the SHA-256 digest of the main problem file and the digest of the proof. Only the checker runs in this pass. The original solver timings and answers stay fixed.

Run `tools/casc/sample_followup.py` with both executables built at `8ca50caf` and Z3 on the search path. The file `tools/casc/sample_strategies.tsv` lists the seven strategy settings and their time and step limits. The script saves the search traces, proof checks and model verification separately from the benchmark.

**CASC on Linux.** Follow the paired benchmark instructions in `bench/casc/README.md`. The timing run used build `18c457485`, Vampire 5.1.2 (`ace333a`) and a 32-vCPU AMD EPYC 9255 Linux host. Fourteen workers ran pairs concurrently, each on one logical CPU. Each pair launched two fresh processes in sequence. The starting prover alternated over a fixed permutation. The same comparison with Vampire 5.0.1 (`1b13eaf`) produced `CASC15sV501`. Both solvers were asked for proof output. The timer covered process creation through exit. Each process had a 4 GiB address-space limit, a 128 MiB per-file limit and a 25-second external time limit. The `THVMCPUTime` and `VampireCPUTime` columns give CPU seconds. The `MaxRSSKiB` suffix denotes peak resident memory in kibibytes.

`FindProof --check --szs` ran separately in the proof-text and strict modes with a 20-second internal limit and a 40-second process guard. The `Previous` columns preserve the earlier Linux results from FindProof build `6a30a395` and Vampire 5.0.1 on separate hosts.

**Other Linux runs.** The five-second library run and the 120-second sample used earlier builds of [TFindProof]() in Wolfram 15.0.1. The provers ran in separate passes on the 32-vCPU host. The Linux reference was Vampire 5.0.1, commit `1b13eaf`.

**Vampire options.** The comparison requests one core with `--cores 1` and the time limit with `-t`. It uses `--mode portfolio --schedule casc_sat` for satisfiability categories and `--mode casc` otherwise. The 300-problem sample sends `SAT` and `FNT` to the satisfiability schedule. The Linux runner also assigns `TFN`, `THN` and `TNT` to this schedule when those labels occur in the input list. The macOS run uses `--memory_limit 1400 --proof off`. The Linux runs used `--memory_limit 2048`.
