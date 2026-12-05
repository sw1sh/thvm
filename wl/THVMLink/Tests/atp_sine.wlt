VerificationTest[
    With[{axioms = {f[x_] == g[x_], f[x_] == h[x_], h[x_] == k[x_]}},
        Map[Function[pair,
            Length[TRelevantAxioms[ForAll[{x, y}, f[x] == f[y]], axioms,
                Method -> {"AxiomRelevance" -> {"SInE", "SineTolerance" -> 1,
                    "SineDepth" -> pair[[1]], "SineGenerality" -> pair[[2]]}}]["Kept"]]
        ], {{1, 0}, {1, 3}, {0, 3}}]
    ],
    {0, 2, 3},
    TestID -> "ATP/relevant/SInE-generality-and-depth"
]
