VerificationTest[
    FailureQ[TShortenProof[File["missing-source"], File["unused-target"]]],
    True,
    TestID -> "ATPShorten/missing-proof"
]

VerificationTest[
    FailureQ[TShortenProof[File["missing-source"], File["unused-target"], MaxIterations -> 0]],
    True,
    TestID -> "ATPShorten/invalid-iterations"
]

VerificationTest[
    Module[{dir = CreateDirectory[], file, output, run, result},
        file = FileNameJoin[{dir, "input.p"}];
        output = FileNameJoin[{dir, "short.proof"}];
        Export[
            file,
            "cnf(ax,axiom,neg(neg(X)) = X).\ncnf(g,negated_conjecture,neg(neg(a)) != a).\n",
            "Text"
        ];
        run = RunProcess[
            {
                $AtpClausalProver,
                "--preset=waldmeister",
                "--fof-sat=0",
                "--proof",
                "--wall=5",
                "input.p"
            },
            ProcessDirectory -> dir
        ];
        file = FileNameJoin[{dir, "in.proof"}];
        Export[file, run["StandardOutput"], "Text"];
        result = TShortenProof[File[file], File[output]];
        With[{
            ok = AssociationQ[result]
            && result["Output"] === File[output]
            && result["After"] <= result["Before"]
            && FileExistsQ[output]
            && FailureQ[TShortenProof[File[file], File[output]]]
        },
            DeleteDirectory[dir, DeleteContents -> True];
            ok
        ]
    ]
    ,
    True
    ,
    TestID -> "ATPShorten/checked-result"
]
