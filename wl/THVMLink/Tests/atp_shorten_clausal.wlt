VerificationTest[
    With[{args = WolframInstitute`THVMLink`ATP`Private`atpClausalArguments},
        args[{"Clausal", "ShortenProof" -> Automatic}, Automatic] === args["Clausal", Automatic]
    ],
    True,
    TestID -> "ATP/shortening/inherit-default"
]

VerificationTest[
    Table[
        Take[WolframInstitute`THVMLink`ATP`Private`atpClausalArguments[
            {"Clausal", "ShortenProof" -> value}, Automatic
        ], -2],
        {value, {True, False}}
    ],
    {{{0, -1, -1}, {0, 2^34, 0}}, {{0, -1, -1}, {0, 2^35, 0}}},
    TestID -> "ATP/shortening/keep-default-portfolio"
]

VerificationTest[
    Take[WolframInstitute`THVMLink`ATP`Private`atpClausalArguments[
        {"Clausal", "Strategy" -> "Superposition", "ShortenProof" -> False,
            "AgeWeightRatio" -> {2^32 - 1, 7}, "ForwardGroundJoinability" -> True,
            "THFComprehension" -> True},
        Automatic
    ], -2],
    {{3, -1, -1}, {0, 2^35 + 2^34 - 1, 7}},
    TestID -> "ATP/shortening/independent-age-and-strategy-bits"
]

VerificationTest[
    With[{
        plan = {{1, {"CASC", "ShortenProof" -> True}}, {All, {"Clausal", "ShortenProof" -> False}}}
    },
        WolframInstitute`THVMLink`ATP`Private`atpClausalPlan[
            {"Clausal", "SearchSchedule" -> plan}, plan, Automatic
        ][[All, 2, -1]]
    ],
    {{0, 2^34, 0}, {0, 2^35, 0}},
    TestID -> "ATP/shortening/schedule-stages"
]

VerificationTest[
    Table[
        First[WolframInstitute`THVMLink`ATP`Private`atpClausalArguments[
            {"Clausal", "Strategy" -> "GoalWeightedCompletion", "GoalWeightMode" -> 2,
                "ShortenProof" -> value},
            100
        ]]["Completion"],
        {value, {Automatic, True, False}}
    ],
    {{100, 2, 4, 1, 1, 1}, {100, 2^32 + 2, 4, 1, 1, 1}, {100, 2^33 + 2, 4, 1, 1, 1}},
    TestID -> "ATP/shortening/goal-weighted-completion"
]

VerificationTest[
    And @@ Table[
        FailureQ[Quiet[Catch[WolframInstitute`THVMLink`ATP`Private`atpClausalArguments[
            {"Clausal", "Strategy" -> strategy, "ShortenProof" -> 1}, Automatic
        ], "TATPError"]]],
        {strategy, {Automatic, "GoalWeightedCompletion"}}
    ],
    True,
    TestID -> "ATP/shortening/reject-nonboolean"
]

VerificationTest[
    Module[{calls = {}, observe, text, expr, f, x, a},
        observe[_, seconds_, options___] := (
            AppendTo[calls, {seconds, Last[{options}]}];
            <|"SZS" -> "Unsatisfiable", "Proof" -> ""|>
        );
        Block[{
            WolframInstitute`THVMLink`ATP`Private`atpTptpRunText = observe,
            WolframInstitute`THVMLink`ATP`Private`atpClausalRunText = (
                <|"SZS" -> "Error", "Proof" -> ""|>&
            )
        },
            text = TFindProof[
                "TPTP" -> "cnf(ax,axiom,f(X)=X).\ncnf(g,negated_conjecture,f(a)!=a).",
                "Status", Method -> {"CASC", "ShortenProof" -> False}, TimeConstraint -> 12
            ];
            expr = TFindProof[f[a] == a, {ForAll[x, f[x] == x]}, "Status",
                Method -> {"Clausal", "ShortenProof" -> True}, TimeConstraint -> 15
            ]
        ];
        {text, expr, calls}
    ],
    {"Unsatisfiable", "Proved", {{12, {0, 2^35, 0}}, {15, {0, 2^34, 0}}}},
    TestID -> "ATP/shortening/text-and-expression-use-library-budget"
]
