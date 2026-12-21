(* Render the paired CASC comparison directly from the measurements. *)
Clear[cascReport];

Begin["CASCGraphics`"]

ink = Darker[StandardBlue, .77];

muted = Blend[{ink, White}, .32];

faint = Blend[{ink, White}, .83];

pale = Blend[{ink, White}, .955];

blue = Darker[StandardBlue, .26];

orange = Darker[StandardOrange, .18];

steel = Blend[{StandardBlue, ink}, .65];

count[n_Integer] := ToString[NumberForm[n, DigitBlock -> 3, NumberSeparator -> ","]]

delta[n_Integer] := If[n > 0, "+", ""] <> count[n]

decimal[n_, d_ : 1] := ToString[NumberForm[N[n], {12, d}, NumberPadding -> {"", "0"}]]

rate[n_, total_] := decimal[100 n / total] <> "%"

color[n_] := Which[
    n > 0,
        blue
    ,
    n < 0,
        orange
    ,
    True,
        muted
]

label[text_, x_, y_, size_ : 14, c_ : ink, bold_ : False, align_ : -1] := Text[
    Style[
        text,
        FontFamily -> "Helvetica",
        FontSize -> size,
        FontColor -> c,
        FontWeight -> If[bold, Bold, Plain]
    ]
    ,
    {x, -y}
    ,
    {align, 0}
]

right[text_, x_, y_, args___] := label[text, x, y, args, 1]

center[text_, x_, y_, args___] := label[text, x, y, args, 0]

rule[x_, y_, u_, v_, c_ : faint, w_ : 1] := {c, AbsoluteThickness[w], Line[{{x, -y}, {u, -v}}]}

band[x_, y_, u_, v_, c_ : pale] := {c, Rectangle[{x, -v}, {u, -y}]}

mark[x_, y_, c_, r_ : 4] := {
    c, If[c === blue, Disk[{x, -y}, r], Polygon[{{x - r, -y}, {x, -y + r}, {x + r, -y}, {x, -y - r}}]]
}

key[y_] := {
    mark[529, y, blue],
    label["FindProof", 540, y, 13, blue, True],
    mark[632, y, orange, 5],
    label["Vampire " <> cascVersionLabel, 643, y, 13, orange, True]
}

page[number_, title_, subtitle_, content_] := Graphics[
    {
        label["THVM    /    AUTOMATED THEOREM PROVING", 42, 34, 12, blue, True]
        ,
        right[
            "CASC   2001-2026      /      " <> ToString[number] <> "  OF  " <> ToString[pageCount],
            758,
            34,
            12,
            muted,
            True
        ]
        ,
        rule[42, 54, 758, 54, ink, 1.5]
        ,
        label[title, 42, 92, 31, ink, True]
        ,
        label[subtitle, 42, 130, 15, muted]
        ,
        content
        ,
        rule[42, 987, 758, 987]
        ,
        label[
            "TPTP 10.0.0    /    15 seconds each    /    One pinned core    /    Linux x86-64",
            42,
            1008,
            12,
            muted
        ]
        ,
        right[
            "FindProof " <> cascRevisionLabel <> "     /     Vampire " <> cascVersionLabel,
            758,
            1008,
            12,
            ink,
            True
        ]
    }
    ,
    ImageSize -> 850
    ,
    AspectRatio -> 1036/800
    ,
    PlotRange -> {{0, 800}, {-1036, 0}}
    ,
    PlotRangePadding -> None
    ,
    ImagePadding -> 0
    ,
    Background -> White
]

times[rows_, key_] := Pick[
    Lookup[rows, key <> "Time"],
    Abs[cascPolarity /@ Lookup[rows, key <> "Status"]],
    1
]

summaryPage[rows_, s_] := Module[{
    n = s["Tested"],
    a,
    b,
    d,
    ta,
    tb,
    breaks,
    x,
    y,
    max,
    step,
    grid,
    trace,
    blocks,
    cuts,
    score,
    timing,
    endpoint
},
    {a, b, d} = Lookup[s, {"THVM", "Vampire", "Difference"}];
    {ta, tb} = times[rows, #]& /@ {"THVM", "Vampire"};
    score[name_, value_, share_, left_, c_] := {
        label[name, left, 184, 15, c, True],
        label[value, left, 224, 37, c, True],
        label[share, left, 261, 15, muted]
    };
    blocks = Lookup[s, {"Common", "THVMOnly", "VampireOnly", "Neither", "Opposite"}];
    cuts = 42 + 716 Accumulate[Prepend[blocks, 0]] / n;
    endpoint = Max[15., ta, tb];
    x[t_] := Rescale[Log10[t], Log10[{.001, endpoint}], {101, 742}];
    step = 10 ^ Floor[Log10[Max[a, b]]] If[Max[a, b] >= 5 10 ^ Floor[Log10[Max[a, b]]], 2, 1];
    max = step Ceiling[Max[a, b] / step];
    y[k_] := Rescale[k, {0, max}, {706, 460}];
    grid = Union[10. ^ Subdivide[-3., Log10[endpoint], 340], {.01, .1, 1., 5., 15., endpoint}];
    trace[ts_] := Table[{x[t], -y[Total[UnitStep[t - ts]]]}, {t, grid}];
    breaks = {.001, .01, .1, 1., 5., 15.};
    timing[name_, ts_, height_, c_] := {
        label[name, 44, height, 15, c, True]
        ,
        MapThread[
            right[count[#1], #2, height, 15, ink, True]&,
            {
                Append[Total[UnitStep[# - ts]]& /@ {.1, 1., 5., 15.}, Length[ts]],
                {274, 385, 495, 616, 753}
            }
        ]
    };
    page[
        1
        ,
        "FindProof and Vampire on CASC problems"
        ,
        count[n]
        <>
        " distinct inputs from 26 competitions. A solve means a conclusive answer from the prover."
        ,
        {
            score["FindProof", count[a], rate[a, n] <> " solved", 42, blue]
            ,
            score["Vampire " <> cascVersionLabel, count[b], rate[b, n] <> " solved", 302, orange]
            ,
            score[
                "FindProof minus Vampire",
                delta[d],
                decimal[100 d / n] <> " percentage points",
                564,
                ink
            ]
            ,
            rule[266, 179, 266, 269]
            ,
            rule[528, 179, 528, 269]
            ,
            Table[
                If[ blocks[[i]] > 0,
                    band[
                        cuts[[i]],
                        302,
                        cuts[[i + 1]],
                        325,
                        {steel, blue, orange, faint, StandardRed}[[i]]
                    ],
                    {}
                ]
                ,
                {i, 5}
            ]
            ,
            MapThread[
                {
                    band[#1, 349, #1 + 9, 358, #2],
                    label[#3, #1 + 15, 353, 13, muted],
                    label[count[#4], #1 + 15, 377, 19, ink, True]
                }&
                ,
                {
                    {42, 200, 393, 576, 669},
                    {steel, blue, orange, faint, StandardRed},
                    {"Both agree", "Only FindProof", "Only Vampire", "Neither", "Opposite"},
                    blocks
                }
            ]
            ,
            label["Solves by elapsed time", 42, 425, 20, ink, True]
            ,
            key[425]
            ,
            Table[
                {rule[101, y[k], 742, y[k]], right[count[k], 89, y[k], 12, muted, False]},
                {k, 0, max, step}
            ]
            ,
            MapThread[
                {rule[x[#1], 460, x[#1], 706, pale], center[#2, x[#1], 725, 12, muted, False]}&,
                {breaks, {"1 ms", "10 ms", "100 ms", "1 s", "5 s", "15 s"}}
            ]
            ,
            {blue, AbsoluteThickness[3], Line[trace[ta]]}
            ,
            {orange, AbsoluteThickness[2.5], AbsoluteDashing[{6, 3}], Line[trace[tb]]}
            ,
            center["Elapsed time on a logarithmic scale", 412, 752, 13, muted, False]
            ,
            label["Answers returned", 44, 790, 13, muted, True]
            ,
            MapThread[
                right[#1, #2, 790, 13, muted, True]&,
                {
                    {"By 0.1 s", "By 1 s", "By 5 s", "By 15 s", "Final solves"},
                    {274, 385, 495, 616, 753}
                }
            ]
            ,
            rule[42, 804, 758, 804]
            ,
            timing["FindProof", ta, 826, blue]
            ,
            timing["Vampire", tb, 860, orange]
            ,
            rule[42, 881, 758, 881]
            ,
            label[
                "Both timers include startup, search and proof output. The checkers ran afterwards.",
                42,
                912,
                14,
                muted
            ]
            ,
            label[
                "The 15 s column uses measured elapsed time. The last column also counts answers that",
                42,
                936,
                14,
                muted
            ]
            ,
            label[
                "arrived later under the same solver limit. Shorter limits could change the search schedule.",
                42,
                957,
                14,
                muted
            ]
        }
    ]
]

groupChart[rows_, key_, top_, step_] := Module[{x, drawRow},
    x[percentage_] := Rescale[percentage, {0, 100}, {212, 483}];
    drawRow[row_, position_] := Module[{n, a, b, d, y, p, q},
        y = top + 32 + step (First[position] - 1);
        {n, a, b, d} = Lookup[row, {"Tested", "THVM", "Vampire", "Difference"}];
        p = x[100 a / n];
        q = x[100 b / n];
        {
            label[row[key], 45, y, 14, ink, True],
            right[count[n], 157, y, 14, muted, False],
            rule[p, y - 2, q, y + 2, muted, 1.4],
            mark[p, y - 2, blue],
            mark[q, y + 2, orange, 5],
            right[count[a], 580, y, 14, blue, True],
            right[count[b], 676, y, 14, orange, True],
            right[delta[d], 751, y, 14, color[d], True]
        }
    ];
    {
        label["Group", 45, top, 12, muted, True]
        ,
        right["Inputs", 157, top, 12, muted, True]
        ,
        right["FindProof", 580, top, 12, blue, True]
        ,
        right["Vampire", 676, top, 12, orange, True]
        ,
        right["Gap", 751, top, 12, muted, True]
        ,
        rule[42, top + 15, 758, top + 15]
        ,
        Table[
            band[42, v - step / 2, 758, v + step / 2],
            {v, top + 32 + step, top + 32 + step (Length[rows] - 1), 2 step}
        ]
        ,
        Table[
            {
                center[ToString[i] <> "%", x[i], top, 12, muted, False],
                rule[x[i], top + 16, x[i], top + 32 + step (Length[rows] - .5)]
            }
            ,
            {i, 0, 100, 25}
        ]
        ,
        MapIndexed[drawRow, rows]
    }
]

logicPage[stats_] := Module[{groups, categories, divisions, other, thf},
    groups = AssociationThread[
        Normal[stats["Group"][All, "Group"]],
        Normal[stats["Group"][All, "Difference"]]
    ];
    categories = ReverseSortBy[Normal[stats["Category"]], #Difference&];
    divisions = Normal[stats["ReferenceDivision"]];
    {thf, other} = Lookup[groups, {"THF", "Other"}];
    page[
        2
        ,
        "How the problem mix affects the result"
        ,
        "Dots show solve rates. The gap is the FindProof count minus the Vampire count."
        ,
        {
            label["TPTP categories", 42, 178, 20, ink, True]
            ,
            key[178]
            ,
            groupChart[categories, "Category", 215, 30]
            ,
            label[
                "The gap is "
                <> delta[thf]
                <> " on typed higher-order problems (THF) and " <> delta[other]
                <> " across the other seven categories."
                ,
                42
                ,
                494
                ,
                14
                ,
                ink
                ,
                True
            ]
            ,
            label[
                Switch[ cascVersionLabel,
                    "5.1.2",
                        "Vampire 5.1.2 selected a dedicated higher-order schedule on THF inputs."
                    ,
                    "5.0.1",
                        "Vampire 5.0.1 selected its general first-order schedule on most THF inputs."
                    ,
                    _,
                        "Counts depend on the prover versions and schedules used in this run."
                ]
                ,
                42
                ,
                516
                ,
                14
                ,
                muted
            ]
            ,
            label["Reference divisions", 42, 567, 20, ink, True]
            ,
            key[567]
            ,
            groupChart[divisions, "ReferenceDivision", 601, 27]
            ,
            label[
                "Each table counts every problem once. The first uses TPTP categories. The second uses",
                42,
                945,
                14,
                muted
            ]
            ,
            label[
                "the competition division assigned in the benchmark list, even for recurring problems.",
                42,
                966,
                14,
                muted
            ]
        }
    ]
]

speedPage[rows_, s_] := Module[{common, logs, lo, hi, cells, bins, width, x, y, tile, most, ruler, wins, cost},
    common = Select[rows, cascPolarity[#THVMStatus] cascPolarity[#VampireStatus] == 1&];
    logs = Log10[Lookup[common, {"THVMTime", "VampireTime"}]];
    lo = Floor[2 Min[-3.5, logs]] / 2;
    hi = Ceiling[2 Max[1.5, logs]] / 2;
    bins = 8 (hi - lo);
    width = 363 / bins;
    x[i_] := 93 + width i;
    y[i_] := 573 - width i;
    cells = Counts[Clip[Floor[8 (logs - lo)], {0, bins - 1}]];
    most = Max[Values[cells]];
    tile[{i_, j_}, n_] := band[
        x[i]
        ,
        y[j + 1]
        ,
        x[i + 1] - .4
        ,
        y[j] - .4
        ,
        Blend[
            {
                White
                ,
                Which[
                    i < j,
                        blue
                    ,
                    i > j,
                        orange
                    ,
                    True,
                        muted
                ]
            }
            ,
            .26 + .74 Log[1 + n] / Log[1 + most]
        ]
    ];
    ruler[t_, name_] := With[{k = 8 (t - lo)},
        {
            rule[x[0], y[k], x[bins], y[k]],
            rule[x[k], y[0], x[k], y[bins]],
            right[name, 83, y[k], 12, muted, False],
            center[name, x[k], 593, 12, muted, False]
        }
    ];
    wins[title_, n_, height_, c_] := {
        label[title, 502, height, 15, c, True],
        label[count[n], 502, height + 33, 29, c, True],
        right[rate[n, s["Common"]], 750, height + 33, 19, c, True]
    };
    cost[name_, metric_, unit_, height_] := {
        label[name, 48, height, 14],
        right[decimal[s["THVM" <> metric] / unit, 2], 589, height, 15, blue, True],
        right[decimal[s["Vampire" <> metric] / unit, 2], 751, height, 15, orange, True]
    };
    page[
        3
        ,
        "Which prover finishes first?"
        ,
        count[s["Common"]]
        <> " problems received matching conclusions. Only these enter the paired speed comparison."
        ,
        {
            label["Vampire elapsed time", 43, 182, 15, ink, True]
            ,
            band[x[0], y[bins], x[bins], y[0], Lighter[pale, .55]]
            ,
            MapThread[ruler, {{-3, -2, -1, 0, 1}, {"1 ms", "10 ms", "100 ms", "1 s", "10 s"}}]
            ,
            KeyValueMap[tile, cells]
            ,
            {
                muted, AbsoluteDashing[{4, 3}], AbsoluteThickness[1.2], Line[{{x[0], -y[0]}, {x[bins], -y[bins]}}]
            }
            ,
            center["FindProof elapsed time", 275, 621, 15, ink, True]
            ,
            wins["FindProof faster", s["THVMFaster"], 221, blue]
            ,
            wins["Vampire faster", s["VampireFaster"], 305, orange]
            ,
            label["Tied at the recorded precision", 502, 385, 13, muted]
            ,
            right[count[s["EqualTime"]], 750, 385, 14, muted, True]
            ,
            rule[502, 413, 753, 413]
            ,
            label["Vampire time / FindProof time", 502, 445, 15, ink, True]
            ,
            label["Median", 502, 479, 14, muted]
            ,
            right[decimal[s["MedianRatio"], 2], 750, 479, 17, ink, True]
            ,
            label["Geometric mean", 502, 510, 14, muted]
            ,
            right[decimal[s["GeometricRatio"], 2], 750, 510, 17, ink, True]
            ,
            label["A ratio below one means", 502, 553, 14, muted]
            ,
            label["Vampire finished sooner.", 502, 575, 14, muted]
            ,
            label[
                "Both axes are logarithmic. Each square groups similar timings. Darker squares contain more",
                42,
                656,
                14,
                muted
            ]
            ,
            label[
                "problems, up to " <> count[most] <> " in one square. The diagonal marks equal time.",
                42,
                677,
                14,
                muted
            ]
            ,
            label["Time across problems", 42, 730, 20, ink, True]
            ,
            right["FindProof", 589, 731, 14, blue, True]
            ,
            right["Vampire", 751, 731, 14, orange, True]
            ,
            rule[42, 751, 758, 751]
            ,
            cost["Matching conclusions only, elapsed hours", "CommonSeconds", 3600, 775]
            ,
            cost["All problems, elapsed hours", "TotalSeconds", 3600, 809]
            ,
            cost["All problems, CPU hours", "CPUSeconds", 3600, 843]
            ,
            cost["Penalized mean per input (PAR-2), seconds", "PAR2", 1, 877]
            ,
            rule[42, 902, 758, 902]
            ,
            label[
                "Elapsed hours sum the process times across workers. They include unsuccessful runs on the",
                42,
                933,
                14,
                muted
            ]
            ,
            label[
                "full set. PAR-2 counts each inconclusive run as 30 seconds and each solve at its actual time.",
                42,
                955,
                14,
                muted
            ]
        }
    ]
]

auditPage[rows_, s_, years_] := Module[
    {x, y, year, f, v, lower, upper, marks, yearly, head, body, history, checks, tag, change, ref}
    ,
    year = Lookup[years, "Year"];
    {f, v} = 100. Lookup[years, #] / Lookup[years, "Tested"]& /@ {"THVM", "Vampire"};
    lower = Max[0, 10 Floor[(Min[f, v] - 3) / 10]];
    upper = Min[100, 10 Ceiling[(Max[f, v] + 3) / 10]];
    x[t_] := Rescale[t, MinMax[year], {97, 737}];
    y[p_] := Rescale[p, {lower, upper}, {375, 221}];
    marks = MapThread[Sign[#1 - #2]&, {f, v}];
    yearly[values_, c_] := {
        {
            c,
            AbsoluteThickness[2.3],
            If[c === orange, AbsoluteDashing[{6, 3}], AbsoluteDashing[{}]],
            Line[Transpose[{x[year], -y[values]}]]
        }
        ,
        MapThread[mark[x[#1], y[#2], c, 3.5]&, {year, values}]
    };
    head[titles_, h_] := {
        MapThread[right[#1, #2, h, 13, muted, True]&, {titles, {344, 455, 556, 658, 751}}],
        rule[42, h + 14, 758, h + 14]
    };
    body[name_, c_, values_, h_] := {
        label[name, 46, h, 14, c, True],
        MapThread[right[#1, #2, h, 15, ink, True]&, {values, {344, 455, 556, 658, 751}}]
    };
    history[name_, prefix_, c_, h_] := body[
        name
        ,
        c
        ,
        {
            count[s["Previous" <> prefix]],
            count[s[prefix <> "Gained"]],
            count[s[prefix <> "Lost"]],
            count[s[prefix]],
            delta[s[prefix] - s["Previous" <> prefix]]
        }
        ,
        h
    ];
    ref = Select[rows, cascPolarity[#THVMStatus] == 1&];
    checks[name_, field_, h_] := Module[{values},
        values = Lookup[Counts[Lookup[ref, field]], {"VerifiedGood", "Unknown", "VerifiedBad"}, 0];
        body[name, ink, count /@ Join[values, {Length[ref] - Total[values], Length[ref]}], h]
    ];
    tag = "FindProof led on "
    <> count[Count[marks, 1]]
    <> " editions, Vampire on " <> count[Count[marks, -1]]
    <> "." <> Switch[ Count[marks, 0],
        0,
            " No edition ended in a tie."
        ,
        1,
            " One edition ended in a tie."
        ,
        _,
            " They tied on " <> count[Count[marks, 0]] <> " editions."
    ];
    change = count[Length[ref]] <> " FindProof refutations";
    page[
        4
        ,
        "Editions, previous runs and proof checks"
        ,
        "Both prover builds stay fixed across the plot. Each year selects a different set of problems."
        ,
        {
            label["Solve rate by edition", 42, 179, 20, ink, True]
            ,
            key[179]
            ,
            Table[
                {rule[97, y[p], 737, y[p]], right[ToString[p] <> "%", 84, y[p], 12, muted, False]},
                {p, lower, upper, If[upper - lower > 60, 20, 10]}
            ]
            ,
            Table[center[ToString[t], x[t], 395, 12, muted, False], {t, First[year], Last[year], 5}]
            ,
            yearly[f, blue]
            ,
            yearly[v, orange]
            ,
            label[tag, 42, 432, 14, ink, True]
            ,
            label[
                "A recurring problem counts once in each edition in which it appeared.",
                42,
                455,
                14,
                muted
            ]
            ,
            label["Changes since the earlier benchmark", 42, 503, 20, ink, True]
            ,
            head[{"Previous", "Gained", "Lost", "Current", "Net"}, 538]
            ,
            history["FindProof", "THVM", blue, 573]
            ,
            history["Vampire", "Vampire", orange, 605]
            ,
            rule[42, 626, 758, 626]
            ,
            label[
                "Both runs covered the same names. Differences include hardware, load and run-to-run variation.",
                42,
                652,
                14,
                muted
            ]
            ,
            label[
                "The earlier benchmark used FindProof 6a30a395 and Vampire 5.0.1.",
                42,
                673,
                14,
                muted
            ]
            ,
            label["Replay of " <> change, 42, 724, 20, ink, True]
            ,
            head[{"Verified", "Unknown", "Flagged", "Other", "Total"}, 761]
            ,
            checks["Proof text only", "THVMCheck", 796]
            ,
            checks["Strict with original input", "StrictCheck", 828]
            ,
            rule[42, 849, 758, 849]
            ,
            label[
                "Verified and flagged mean VerifiedGood and VerifiedBad. Unknown leaves the proof unresolved.",
                42,
                878,
                14,
                muted
            ]
            ,
            label[
                "The same FindProof checker ran in two modes after solving. Satisfiability reports and Vampire",
                42,
                901,
                14,
                muted
            ]
            ,
            label[
                "proofs received no replay in this comparison. The top-line counts use solver answers.",
                42,
                924,
                14,
                muted
            ]
            ,
            label[
                "At least one prover disagreed with the TPTP header on "
                <> count[s["HeaderConflict"]]
                <> If[s["HeaderConflict"] == 1, " input.", " inputs."]
                ,
                42
                ,
                960
                ,
                14
                ,
                ink
                ,
                True
            ]
        }
    ]
]

(* Precompute the small interactive table. The notebook needs no file paths,
   packages, initialization cells or solver executables. *)
explorerData[rows_, selection_] := Module[{groups, summarize, deadlines},
    deadlines = <|
        "50 ms" -> .05,
        "100 ms" -> .1,
        "500 ms" -> .5,
        "1 s" -> 1.,
        "2 s" -> 2.,
        "5 s" -> 5.,
        "10 s" -> 10.,
        "15 s" -> 15.,
        "Final" -> Infinity
    |>;
    groups = Join[
        <|"All problems" -> rows|>,
        KeySort @ GroupBy[rows, "Category  /  " <> #Category&],
        KeySort @ GroupBy[rows, "Division  /  " <> #ReferenceDivision&],
        KeyMap["J13  /  " <> #&, selection]
    ];
    summarize[group_] := Module[{durations, score},
        durations = times[group, #]& /@ If[ KeyExistsQ[First[group], "ControlVampireVersion"],
            {"THVM", "Vampire", "ControlTHVM", "ControlVampire", "PreviousTHVM", "PreviousVampire"},
            {"THVM", "Vampire", "PreviousTHVM", "PreviousVampire"}
        ];
        score[limit_] := Prepend[Count[#, n_ /; n <= limit]& /@ durations, Length[group]];
        score /@ deadlines
    ];
    summarize /@ groups
]

explorer[values_] := DynamicModule[
    {subset = "All problems", cutoff = "Final"}
    ,
    Column[
        {
            Row[
                {
                    PopupMenu[Dynamic[subset], Keys[values]],
                    Spacer[18],
                    SetterBar[Dynamic[cutoff], Keys[First[values]]]
                }
            ]
            ,
            Dynamic[
                With[{v = values[subset][cutoff]},
                    Column[
                        {
                            Row[
                                {
                                    v[[1]],
                                    " inputs     |     FindProof ",
                                    v[[2]],
                                    "     |     Vampire ",
                                    v[[3]],
                                    "     |     Difference ",
                                    v[[2]] - v[[3]]
                                }
                            ]
                            ,
                            BarChart[
                                100. Partition[Rest[v], 2] / First[v]
                                ,
                                ChartStyle -> {StandardBlue, StandardOrange}
                                ,
                                ChartLabels
                                -> {
                                    If[Length[v] == 7, {"Primary", "Control", "Earlier"}, {"Current", "Earlier"}],
                                    None
                                }
                                ,
                                ChartLegends -> Placed[{"FindProof", "Vampire"}, Above]
                                ,
                                Frame -> True
                                ,
                                FrameLabel -> {None, "Solved (%)"}
                                ,
                                Axes -> False
                                ,
                                PlotRange -> {0, 100}
                                ,
                                GridLines -> {None, Automatic}
                                ,
                                ImageSize -> 560
                            ]
                        }
                    ]
                ]
                ,
                TrackedSymbols :> {subset, cutoff}
            ]
        }
        ,
        Spacings -> 1.5
    ]
]

writeNotebook[file_, rows_, pages_, selection_] := Put[
    Notebook[
        Join[
            {
                Cell["CASC    /    FindProof and Vampire", "Title"]
                ,
                Cell[
                    "Choose a subset and a cutoff in the measured run. Final includes every conclusive answer under the solver limit.",
                    "Text"
                ]
                ,
                Cell[
                    If[ KeyExistsQ[First[rows], "ControlVampireVersion"],
                        "Primary uses Vampire "
                        <> rows[[1, "VampireVersion"]]
                        <> ". Control uses " <> rows[[1, "ControlVampireVersion"]]
                        <>
                        " with the same FindProof build. Earlier uses FindProof 6a30a395 and Vampire 5.0.1."
                        ,
                        "Current uses Vampire "
                        <> rows[[1, "VampireVersion"]]
                        <> ". Earlier uses FindProof 6a30a395 and Vampire 5.0.1."
                    ]
                    ,
                    "Text"
                ]
                ,
                Cell[BoxData[ToBoxes[explorer[explorerData[rows, selection]]]], "Output"]
            }
            ,
            Cell[BoxData[ToBoxes[#]], "Output", PageBreakAbove -> True]& /@ pages
        ]
        ,
        WindowTitle -> "CASC benchmark"
        ,
        StyleDefinitions -> "Default.nb"
    ]
    ,
    file
]

focusChart[rows_, category_, title_, top_] := Module[{subset, s, n, x, y, ta, tb, xticks, grid, trace, metric, summary},
    subset = Select[rows, #Category == category&];
    s = cascSummary[subset];
    n = s["Tested"];
    {ta, tb} = times[subset, #]& /@ {"THVM", "Vampire"};
    xticks = {.001, .01, .1, 1., 5., 15.};
    x[t_] := Rescale[Log10[t], Log10[{.001, Max[15., ta, tb]}], {92, 443}];
    y[p_] := Rescale[p, {0, 100}, {top + 239, top + 66}];
    grid = Union[10. ^ Subdivide[-3., Log10[Max[15., ta, tb]], 200], xticks, {Max[15., ta, tb]}];
    trace[ts_] := Table[{x[t], -y[100. Total[UnitStep[t - ts]] / n]}, {t, grid}];
    metric[name_, a_, b_, h_] := {
        label[name, 480, top + h, 13, muted],
        right[count[s[a]], 668, top + h, 14, blue, True],
        right[count[s[b]], 750, top + h, 14, orange, True]
    };
    summary = count[s["Common"]]
    <> " matching answers. " <> count[s["THVMOnly"]]
    <> " unique to FindProof and " <> count[s["VampireOnly"]]
    <> " unique to Vampire.";
    {
        label[title <> "   /   " <> category, 42, top, 19, ink, True]
        ,
        right[count[n] <> " inputs", 755, top, 15, muted, True]
        ,
        Table[
            {rule[92, y[p], 443, y[p]], right[ToString[p] <> "%", 79, y[p], 12, muted, False]}, {
                p,
                0,
                100,
                25
            }
        ]
        ,
        MapThread[
            {rule[x[#1], y[0], x[#1], y[100], pale], center[#2, x[#1], top + 258, 12, muted, False]}&,
            {xticks, {"1 ms", "10 ms", "100 ms", "1 s", "5 s", "15 s"}}
        ]
        ,
        {blue, AbsoluteThickness[2.7], Line[trace[ta]]}
        ,
        {orange, AbsoluteThickness[2.3], AbsoluteDashing[{6, 3}], Line[trace[tb]]}
        ,
        right["FindProof", 668, top + 48, 13, blue, True]
        ,
        right["Vampire", 750, top + 48, 13, orange, True]
        ,
        rule[480, top + 62, 753, top + 62]
        ,
        metric["By 1 second", "THVMBy1", "VampireBy1", 85]
        ,
        metric["By 5 seconds", "THVMBy5", "VampireBy5", 117]
        ,
        metric["All solves", "THVM", "Vampire", 149]
        ,
        metric["Earlier run", "PreviousTHVM", "PreviousVampire", 181]
        ,
        rule[480, top + 201, 753, top + 201]
        ,
        metric["Faster in pair", "THVMFaster", "VampireFaster", 228]
        ,
        label[summary, 42, top + 302, 14, ink, True]
        ,
        label[
            "Strict replay verified "
            <> count[s["StrictGood"]]
            <> " of " <> count[s["Refutations"]]
            <> " FindProof refutations."
            ,
            42
            ,
            top + 326
            ,
            14
            ,
            muted
        ]
    }
]

focusPage[rows_] := page[
    5
    ,
    "Unit equations and first-order problems"
    ,
    "Each curve shows the share of the category solved by that elapsed time on a logarithmic scale."
    ,
    {
        focusChart[rows, "UEQ", "Unit equational logic", 185],
        rule[42, 551, 758, 551],
        focusChart[rows, "FOF", "First-order form", 593],
        label[
            "Faster in pair counts wins on matching answers. Categories use TPTP labels.",
            42,
            962,
            13,
            muted
        ]
    }
]

editionPage[rows_] := Module[{all = First[rows], divisions, shared, headline, speedHeader, foot, speedRow},
    divisions = Select[rows, ! MemberQ[{"All", "Shared"}, #Group]&];
    shared = Last[rows];
    headline[x_, metric_, n_, c_] := {
        label[metric, x, 179, 15, c, True],
        label[n, x, 224, 34, c, True]
    };
    speedHeader[x_, title_] := right[title, x, 638, 13, muted, True];
    speedRow[row_, pos_] := Module[{i = First[pos], y, bold},
        y = 673 + 33 (i - 1);
        bold = row["Group"] === "All";
        {
            If[EvenQ[i], band[42, y - 16, 758, y + 16], Nothing],
            label[row["Group"], 48, y, 14, ink, bold],
            right[count[row["Common"]], 208, y, 14, ink, bold],
            right[count[row["THVMFaster"]], 310, y, 14, blue, bold],
            right[count[row["VampireFaster"]], 407, y, 14, orange, bold],
            right[decimal[row["THVMCommonSeconds"]], 509, y, 14, blue, bold],
            right[decimal[row["VampireCommonSeconds"]], 608, y, 14, orange, bold],
            right[
                count[row["StrictGood"]] <> " / " <> count[row["Refutations"]],
                751,
                y,
                14,
                ink,
                bold
            ]
        }
    ];
    foot = count[shared["Tested"]]
    <> " inputs occur in both FOF and FNT. They count once in the overall result.";
    page[
        6
        ,
        "The CASC-J13 selection"
        ,
        count[all["Tested"]]
        <> " distinct inputs from 2026. Each solver used one core and a 15-second limit."
        ,
        {
            headline[42, "FindProof", count[all["THVM"]], blue]
            ,
            headline[326, "Vampire " <> cascVersionLabel, count[all["Vampire"]], orange]
            ,
            headline[590, "Difference", delta[all["Difference"]], ink]
            ,
            rule[266, 166, 266, 246]
            ,
            rule[532, 166, 532, 246]
            ,
            label["Solve rates by division", 42, 292, 20, ink, True]
            ,
            key[292]
            ,
            groupChart[divisions, "Group", 329, 36]
            ,
            label[foot, 42, 519, 15, ink, True]
            ,
            label[
                "On these shared inputs FindProof solved "
                <> count[shared["THVM"]]
                <> " and Vampire solved " <> count[shared["Vampire"]]
                <> "."
                ,
                42
                ,
                546
                ,
                14
                ,
                muted
            ]
            ,
            label["Elapsed time and proof checks", 42, 599, 20, ink, True]
            ,
            label["Group", 48, 638, 13, muted, True]
            ,
            speedHeader[208, "Matched"]
            ,
            speedHeader[310, "First (FP)"]
            ,
            speedHeader[407, "First (V)"]
            ,
            speedHeader[509, "FP (s)"]
            ,
            speedHeader[608, "V (s)"]
            ,
            speedHeader[751, "Strict replay"]
            ,
            rule[42, 653, 758, 653]
            ,
            MapIndexed[speedRow, rows]
            ,
            rule[42, 856, 758, 856]
            ,
            label[
                "Matched counts equal conclusions. First counts the faster prover on each match.",
                42,
                887,
                14,
                muted
            ]
            ,
            label[
                "FP and V give the total seconds FindProof and Vampire used on those matches.", 42, 912, 14, muted
            ]
            ,
            label[
                "Strict replay counts verified FindProof proofs out of its reported refutations.",
                42,
                937,
                14,
                muted
            ]
            ,
            label[
                "These are fresh runs. Official competition results use separate systems and limits.",
                42,
                962,
                14,
                muted
            ]
        }
    ]
]

releasePage[changes_, control_] := Module[{
    old = control,
    new = cascVersionLabel,
    data = Normal[changes],
    block,
    fields,
    at,
    headers,
    stable,
    sizes,
    bar,
    maximum
},
    at = {98, 167, 248, 316, 371, 419, 539, 608, 685, 752};
    fields = {
        "Group",
        "Tested",
        "ControlTHVM",
        "THVM",
        "THVMGained",
        "THVMLost",
        "ControlVampire",
        "Vampire",
        "VampireGained",
        "VampireLost"
    };
    headers = {"Group", "Inputs", "First", "Second", "New", "Lost", old, new, "New", "Lost"};
    block[g_, i_] := With[{y = 240 + 29 (i - 1), bold = i <= 2},
        {
            If[OddQ[i], band[42, y - 14, 758, y + 14], Nothing]
            ,
            label[g["Group"], 48, y, 14, ink, bold]
            ,
            Table[
                right[
                    count[g[fields[[j]]]]
                    ,
                    at[[j]]
                    ,
                    y
                    ,
                    14
                    ,
                    Which[
                        j == 2,
                            muted
                        ,
                        j < 7,
                            blue
                        ,
                        True,
                            orange
                    ]
                    ,
                    bold
                ]
                ,
                {j, 2, 10}
            ]
        }
    ];
    stable = Select[data, MemberQ[{"All", "Non-THF", "FOF", "UEQ"}, #Group]&];
    sizes = Lookup[#, {"OnlyTHVM", "OnlyVampire"}]& /@ stable;
    maximum = Ceiling[Max[1/20, Max[Flatten[sizes / Lookup[stable, "Tested"]]]], 1/20];
    bar[g_, i_] := Module[{y = 709 + 50 (i - 1), a, b},
        {a, b} = sizes[[i]];
        {
            label[g["Group"], 44, y + 8, 15, ink, True]
            ,
            Table[
                With[{k = sizes[[i, j]], c = If[j == 1, blue, orange], t = y + 17 (j - 1)},
                    {
                        band[134, t - 5, 635, t + 5],
                        band[134, t - 5, 134 + 501 k / (maximum g["Tested"]), t + 5, c],
                        right[count[k], 689, t, 13, c, True],
                        right[rate[k, g["Tested"]], 756, t, 13, c, True]
                    }
                ]
                ,
                {j, 2}
            ]
        }
    ];
    page[
        7
        ,
        "What changed between runs?"
        ,
        "The first run used Vampire " <> old <> ". The second used Vampire " <> new <> "."
        ,
        {
            center["FindProof", 319, 172, 16, blue, True]
            ,
            center["Vampire", 615, 172, 16, orange, True]
            ,
            rule[186, 188, 430, 188, blue, 1.4]
            ,
            rule[466, 188, 758, 188, orange, 1.4]
            ,
            label["Group", 48, 207, 13, muted, True]
            ,
            Table[right[headers[[j]], at[[j]], 207, 13, muted, True], {j, 2, 10}]
            ,
            MapIndexed[block[#1, First[#2]]&, data]
            ,
            label[
                "New counts problems solved only on the second run. Lost counts those solved only on the first.",
                42,
                542,
                14,
                ink
            ]
            ,
            label[
                "FindProof used the same executable in both runs. Its counts can vary with timing.",
                42,
                566,
                14,
                muted
            ]
            ,
            rule[42, 593, 758, 593]
            ,
            label["Solved by only one prover in both runs", 42, 634, 21, ink, True]
            ,
            {blue, Rectangle[{135, -672}, {152, -662}]}
            ,
            label["FindProof only", 162, 667, 14, blue, True]
            ,
            {orange, Rectangle[{313, -672}, {330, -662}]}
            ,
            label["Vampire only", 340, 667, 14, orange, True]
            ,
            right["Scale   0 to " <> count[100 maximum] <> "%", 635, 667, 13, muted, False]
            ,
            right["Count", 689, 667, 13, muted, True]
            ,
            right["Share", 756, 667, 13, muted, True]
            ,
            MapIndexed[bar[#1, First[#2]]&, stable]
            ,
            rule[42, 898, 758, 898]
            ,
            label[
                "Each bar counts inputs where one prover gave the same answer twice and the other",
                42,
                925,
                14,
                muted
            ]
            ,
            label[
                "gave no conclusive answer in either run. Shares use the group's full input count.",
                42,
                948,
                14,
                muted
            ]
        }
    ]
]

End[]

cascReport[folder_, table_Tabular, stats_, editions_Tabular, control_ : None] := Module[{rows, s, pages, base, extra = control =!= None, changes, selection, latest},
    rows = If[extra, cascComparison[table, control], Normal[table]];
    If[FailureQ[rows], Return[{rows}]];
    If[ extra,
        changes = cascChanges[rows];
        If[FailureQ[cascExport[FileNameJoin[{folder, "Releases.tsv"}], changes]], Return[{$Failed}]]
    ];
    selection = cascEditionGroups[rows, editions, 2026];
    latest = KeyValueMap[Join[<|"Group" -> #1|>, cascSummary[#2]]&, selection];
    If[ FailureQ[cascExport[FileNameJoin[{folder, "CASC-J13.tsv"}], Tabular[latest]]],
        Return[{$Failed}]
    ];
    s = First[Normal[stats["Overall"]]];
    pages = Block[{
        CASCGraphics`cascVersionLabel = rows[[1, "VampireVersion"]],
        CASCGraphics`cascRevisionLabel = rows[[1, "THVMRevision"]],
        CASCGraphics`pageCount = If[extra, 7, 6]
    },
        {
            CASCGraphics`summaryPage[rows, s],
            CASCGraphics`logicPage[stats],
            CASCGraphics`speedPage[rows, s],
            CASCGraphics`auditPage[rows, s, Normal[stats["Year"]]],
            CASCGraphics`focusPage[rows],
            CASCGraphics`editionPage[latest],
            If[extra, CASCGraphics`releasePage[changes, rows[[1, "ControlVampireVersion"]]], Nothing]
        }
    ];
    CASCGraphics`writeNotebook[FileNameJoin[{folder, "CASC.nb"}], rows, pages, selection];
    MapIndexed[
        Function[{graphic, k},
            base = FileNameJoin[{folder, "CASC-" <> ToString[First[k]]}];
            Export[base <> ".pdf", graphic, "PDF"]
        ]
        ,
        pages
    ]
]
