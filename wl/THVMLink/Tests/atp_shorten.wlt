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
        run = WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[file, "bare", 5];
        file = FileNameJoin[{dir, "in.proof"}];
        Export[file, run, "Text"];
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

VerificationTest[
    Module[{p, q, rows, step},
        p = FindEquationalProof[a == c, {a == b, b == c}];
        rows = p[[4, "Proof"]];
        step[n_, input_, statement_, orientation_, rule_] := {"SubstitutionLemma", n} ->
            <|"Statement" -> statement, "Proof" -> <|"Input" -> input, "Position" -> {},
                "Construct" -> {"Axiom", 1}, "Orientation" -> orientation, "Rule" -> rule,
                "OutputExpression" -> statement, "ConstructSide" -> 1, "InputOrientation" -> 1, "Side" -> 1|>|>;
        rows = Join[Most[rows], {
            step[2, {"SubstitutionLemma", 1}, HoldForm[b == c], -1, a -> b],
            step[3, {"SubstitutionLemma", 2}, HoldForm[a == c], 1, b -> a],
            Last[rows] /. {"SubstitutionLemma", 1} -> {"SubstitutionLemma", 3}}];
        p = ReplacePart[p, {4, "Proof"} -> rows];
        q = TShortenProof[p];
        Head[q] === ProofObject && p[[2]] === q[[2]] && p[[3]] === q[[3]] &&
            Length[q[[4, "Proof"]]] === 5 && Length[p[[4, "Proof"]]] === 7 &&
            MatchQ[WolframInstitute`THVMLink`ATP`Private`atpProofCheck[q], _Success] &&
            FailureQ[Quiet[TShortenProof[ReplacePart[p, {4, "Proof"} -> {}]]]]
    ],
    True,
    TestID -> "ATPShorten/replay-and-prune-object"
]

VerificationTest[
    Module[{dir = CreateDirectory[], input, result},
        input = FileNameJoin[{dir, "problem.p"}];
        Export[input, "cnf(ax,axiom,f(f(X)) = X).\ncnf(g,negated_conjecture,f(f(a)) != a).\n", "Text"];
        result = Block[{$AtpClausalProver = None},
            TShortenProof[File[input], File[FileNameJoin[{dir, "result"}]]]];
        DeleteDirectory[dir, DeleteContents -> True];
        AssociationQ[result] && result["After"] === 1
    ],
    True,
    TestID -> "ATPShorten/problem-to-certificate"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, problem, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        problem = StringJoin[
            "/* sample proof\n% SZS output start CNFRefutation\n*/\n",
            "cnf (one,axiom,p(X,file(X))=inference(X)) .\n",
            "cnf (q,negated_conjecture,p(a,file(a))!=inference(a)) .\n"];
        Export[path["in.p"], problem, "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], TimeConstraint -> 0];
        again = TShortenProof[File[path["out"]], File[path["again"]], TimeConstraint -> 0];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], again["After"]}
    ],
    {1, 1},
    TestID -> "ATPShorten/distinguish-cnf-function-names-from-proof-annotations"
]

VerificationTest[
    Module[{dir = CreateDirectory[], input, output, result},
        input = FileNameJoin[{dir, "problem.p"}];
        output = FileNameJoin[{dir, "out"}];
        Export[input, "cnf(ax,axiom,f(X)=X).\ncnf(g,negated_conjecture,f(a)!=a).\n", "Text"];
        result = Block[{WolframInstitute`THVMLink`ATP`$TPTPInProcess = False},
            TShortenProof[File[input], File[output], TimeConstraint -> 0]];
        With[{ok = MatchQ[result, Failure["FindProofUnavailable", _]] && ! FileExistsQ[output]},
            DeleteDirectory[dir, DeleteContents -> True];
            ok]
    ],
    True,
    TestID -> "ATPShorten/missing-library-does-not-launch-a-prover"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, proof, results, altered},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], "cnf(a,axiom,f(X)=g(X)).\ncnf(b,axiom,g(X)=h(X)).\n" <>
            "cnf(q,negated_conjecture,f(a)!=h(a)).\n", "Text"];
        proof = StringJoin[
            "cnf(t0, axiom, f(X) = g(X), file('in.p',a)).\n",
            "cnf(t1, axiom, g(Y) = h(Y), file('in.p')).\n",
            "cnf(t2, plain, f(Z) = h(Z), inference(cp, [status(thm)], [t0, t1])).\n",
            "cnf(goal_0, negated_conjecture, f(a) != h(a), file('in.p')).\n",
            "cnf(g0_0, plain, h(a) != h(a), inference(rw, [status(thm)], [goal_0, t2])).\n",
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_0])).\n"];
        altered = StringReplace[proof, #]& /@ {"f(X)" -> "k(X)", "f(a)" -> "k(a)",
            "h(Z)" -> "h(W)", "h(a) != h(a)" -> "g(a) != h(a)", "t0, t1" -> "t0, t0",
            "file('in.p',a)" -> "file('in.p',b)", "file('in.p',a)" -> "inference(fake), file('in.p',a)"};
        results = Block[{$AtpClausalProver = None, WolframInstitute`THVMLink`ATP`$TPTPInProcess = False},
            Table[
                Export[path["trace"], text, "Text"];
                With[{answer = TShortenProof[File[path["trace"]], File[path["out"]], TimeConstraint -> 0]},
                    {AssociationQ[answer], FileExistsQ[path["out"]]}],
                {text, Append[altered, proof]}]];
        DeleteDirectory[dir, DeleteContents -> True];
        results
    ],
    Append[ConstantArray[{False, False}, 7], {True, True}],
    TestID -> "ATPShorten/standalone-strict-replay-rejects-corruption-before-output"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, prove, text, detour, result, bad, other},
        path[name_] := FileNameJoin[{dir, name}];
        prove[f_] := (
            Export[path[f], StringReplace[
                "cnf(ax,axiom,neg(neg(X)) = X).\ncnf(g,negated_conjecture,neg(neg(a)) != a).\n",
                "neg(" -> f <> "("], "Text"];
            WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[path[f], "bare", 5]
        );
        text = prove["neg"];
        detour = StringReplace[text, {
            "cnf(g0_0," -> StringJoin[
                "cnf(extra, plain, neg(neg(neg(neg(a)))) != a, inference(rw, [status(thm)], [goal_0, t0])).\n",
                "cnf(back, plain, neg(neg(a)) != a, inference(rw, [status(thm)], [extra, t0])).\n",
                "cnf(g0_0,"],
            "[goal_0, " -> "[back, "
        }];
        Export[path["proof"], detour, "Text"];
        Export[path["hint"], text, "Text"];
        Export[path["other"], prove["rev"], "Text"];
        Export[path["bad"], StringReplace[detour, "neg(neg(neg(neg(a))))" -> "bad"], "Text"];
        result = TShortenProof[File[path["proof"]], File[path["out"]], "Hints" -> {File[path["hint"]]}];
        bad = TShortenProof[File[path["bad"]], File[path["fail"]]];
        other = TShortenProof[File[path["hint"]], File[path["fail"]], "Hints" -> {File[path["other"]]}];
        With[{ok = AssociationQ[result] && result["Before"] === 3 && result["After"] === 1 &&
            ! StringContainsQ[Import[path["out"], "Text"], "inference(orient,"] &&
            FailureQ[bad] && FailureQ[other] && ! FileExistsQ[path["fail"]]},
            DeleteDirectory[dir, DeleteContents -> True];
            ok
        ]
    ],
    True,
    TestID -> "ATPShorten/detour-corruption-and-hints"
]

VerificationTest[
    Module[{p, q, axioms = {a == b, b == c, a == c}},
        p = ReplacePart[FindEquationalProof[a == c, Take[axioms, 2]], 3 -> axioms];
        q = TShortenProof[p, TimeConstraint -> 2];
        Head[q] === ProofObject && q[[2]] === p[[2]] && q[[3]] === axioms &&
            Length[q[[4, "Proof"]]] === 3 &&
            MatchQ[WolframInstitute`THVMLink`ATP`Private`atpProofCheck[q], _Success] &&
            TShortenProof[p, TimeConstraint -> 0] === p
    ],
    True,
    TestID -> "ATPShorten/reprove-from-original-axioms"
]

VerificationTest[
    Module[{bound},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        {bound[a == d, {a == b, b == c, c == d}],
            bound[{a == c, c == a, c == e}, {a == b, b == c, c == d, d == e}],
            bound[{a == c, b == d}, {a == b, b == c, c == d}],
            bound[f[a] == f[c], {a == b, b == c}], bound[a == c, {a == b}],
            bound[a == c, {a == b, b == c, ForAll[x, f[x] == x]}]}
    ],
    {{3, 7}, {5, 12}, {4, 9}, {2, 5}, None, None},
    TestID -> "ATPShorten/lower-bound-rows-and-inferences-for-independent-object-goals"
]

VerificationTest[
    Module[{bound, axioms, p, q},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {ForAll[{x, y}, f[x, y] == g[y, x]], ForAll[{u, v}, g[u, v] == k[u, v]]};
        p = TFindProof[f[a, b] == k[b, a], axioms, TimeConstraint -> 2];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 2], "unexpected"]
        ];
        {bound[f[a, b] == k[b, a], axioms], bound[f[a, b] == k[a, b], axioms],
            bound[f[f[a, b], c] == k[c, k[b, a]], axioms],
            bound[f[a, b] == k[b, a], Append[axioms, ForAll[{x, y}, g[x, y] == k[y, x]]]],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {2, 5}}
    ],
    {{2, 5}, None, {3, 6}, None, True},
    TestID -> "ATPShorten/certify-flat-quantified-object-steps-after-aligning-slots"
]

VerificationTest[
    Module[{bound, goal, axioms, p, q},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == k[y]], a == b, b == c};
        goal = f[a] == k[c];
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 3], "unexpected"]
        ];
        {bound[goal, axioms], bound[h[f[a], f[b]] == h[k[b], k[c]], axioms],
            bound[goal, Append[axioms, f[a] == k[c]]],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {4, 9}}
    ],
    {{4, 9}, {5, 10}, None, True},
    TestID -> "ATPShorten/certify-mixed-constant-and-quantified-object-rewrites"
]

VerificationTest[
    Module[{bound, goal, axioms, unrelated},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == k[y]], a == b, b == c};
        goal = f[a] == k[c];
        unrelated = Join[axioms, {h[a] == t[c], ForAll[x, j[h[x]] == t[x]]}];
        {bound[goal, unrelated], bound[{goal, h[a] == t[c]}, unrelated],
            bound[goal, Append[unrelated, ForAll[x, g[x] == h[x]]]],
            bound[goal, Append[unrelated, ForAll[{x, y}, g[x] == j[y]]]]}
    ],
    {{4, 9}, None, None, None},
    TestID -> "ATPShorten/project-only-unreachable-rules-out-of-the-object-bound"
]

VerificationTest[
    Module[{bound, goal, axioms, p, q},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == k[y]], a == b};
        goal = ForAll[a, f[a] == k[a]];
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 3], "unexpected"]
        ];
        {bound[goal, axioms], bound[ForAll[a, f[a] == k[b]], axioms],
            bound[ForAll[{a, b}, f[a] == k[b]], axioms],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {2, 5}}
    ],
    {{2, 5}, None, None, True},
    TestID -> "ATPShorten/keep-universal-target-variables-rigid-in-the-object-bound"
]

VerificationTest[
    Module[{bound, axioms},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == k[y]]};
        {bound[f[1] == k[1], axioms], bound[f[1] == k[2], axioms],
            bound[f["X"] == k["X"], axioms], bound[f["X"] == k["Y"], axioms],
            bound[f[1] == k["1"], axioms], bound[f["X"] == k[a], Append[axioms, "X" == a]]}
    ],
    {{2, 5}, None, {2, 5}, None, None, {3, 7}},
    TestID -> "ATPShorten/keep-literal-object-arguments-distinct-from-pattern-variables"
]

VerificationTest[
    Module[{bound, axioms},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        axioms = {a == b, b == c, h[b] == z};
        {bound[a == c, axioms], bound[k[a] == k[c], axioms],
            bound[h[a] == h[c], axioms], bound[a == c, Append[axioms, a == z]],
            bound[k[a] == k[c], Append[axioms, ForAll[x, f[x] == g[x]]]]}
    ],
    {{2, 5}, {2, 5}, None, None, {2, 5}},
    TestID -> "ATPShorten/exclude-unreachable-ground-contexts-before-testing-root-overlap"
]

VerificationTest[
    Module[{p, q, axioms, goal = a == e},
        axioms = {a == b, b == c, c == d, d == e};
        p = ReplacePart[TFindProof[goal, axioms, TimeConstraint -> 2],
            3 -> Join[axioms, {a == x, x == y, y == e}]];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 2], "unexpected"]
        ];
        MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {3, 7} &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]
    ],
    True,
    TestID -> "ATPShorten/skip-object-portfolio-at-ground-distance-and-row-bound"
]

VerificationTest[
    Module[{bound, goal, axioms, p, q},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        goal = h[a, k[c], a] == h[c, k[a], c];
        axioms = {a == b, b == c};
        p = WolframInstitute`THVMLink`ATP`Private`shortGround[
            TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 3], "unexpected"]
        ];
        {bound[goal, axioms], bound[goal, Append[axioms, h[c, k[a], c] == d]],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {4, 7}}
    ],
    {{4, 7}, None, True},
    TestID -> "ATPShorten/certify-repeated-nested-arguments-in-a-ground-proof-object"
]

VerificationTest[
    Module[{bound, goal, axioms, p, q},
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        goal = h[a, c] == h[b, d];
        axioms = {a == p1, p1 == p2, p2 == p3, p3 == p4, p4 == b,
            c == q1, q1 == q2, q2 == q3, q3 == q4, q4 == d,
            a == x, d == x, x == k, k == l, l == m, m == y, y == b, y == c};
        p = WolframInstitute`THVMLink`ATP`Private`shortGround[
            TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 3], "unexpected"]
        ];
        {bound[goal, axioms], MatchQ[q, _ProofObject] &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {9, 18}}
    ],
    {{9, 18}, True},
    TestID -> "ATPShorten/certify-joint-object-improvement-through-longer-individual-routes"
]

VerificationTest[
    Module[{goal, original, axioms, p, q, ground, score},
        goal = h[a, c] == h[b, d];
        original = {a == p1, p1 == p2, p2 == p3, p3 == b, c == q1, q1 == q2, q2 == q3, q3 == d};
        axioms = Join[original, {a == x, d == x, x == k, k == l, l == y, y == b, y == c}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ReplacePart[ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original],
            3 -> axioms];
        q = ground[p, goal, axioms, True];
        {score[p], score[q], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {{8, 17}, {8, 16}, True},
    TestID -> "ATPShorten/share-a-joint-object-path-to-break-an-inference-tie"
]

VerificationTest[
    Module[{endpoints, edges, shared},
        endpoints = WolframInstitute`THVMLink`ATP`Private`shortJointEndpoints;
        edges = {{a, u}, {c, u}, {u, v}, {v, w}, {w, b}, {v, z}, {z, d},
            {a, x}, {c, x}, {x, k}, {k, l}, {l, y}, {y, b}, {y, d}};
        shared[items_] := Sort[Keys[endpoints[{{a, b}, {c, d}},
            MapIndexed[{First[#2], #}&, items], Function[t, {}]]]];
        {shared[edges], shared[Reverse[edges]], shared[Take[edges, 7]]}
    ],
    {{x, y}, {x, y}, {}},
    TestID -> "ATPShorten/prefer-a-reusable-chain-over-a-single-edge-at-equal-cost"
]

VerificationTest[
    Module[{calls = 0, bundle},
        bundle = WolframInstitute`THVMLink`ATP`Private`atpProveBundle[a == b, {a == b},
            Method -> "Portfolio", TimeConstraint -> 2,
            "AcceptProof" -> Function[proof, ++calls >= 2]];
        {calls, Length[bundle["PortfolioTrace"]], Head[bundle["ProofObject"]]}
    ],
    {2, 2, ProofObject},
    TestID -> "ATPShorten/portfolio-continues-past-first-proof"
]

VerificationTest[
    Module[{trace = TFindProof[a == b, {a == b}, "PortfolioTrace", Method -> "Portfolio", TimeConstraint -> 2]},
        Length[trace] === 1 && TrueQ[trace[[1, "Proved"]]]
    ],
    True,
    TestID -> "ATPShorten/default-portfolio-still-stops"
]

VerificationTest[
    Module[{p = FindEquationalProof[a == c, {a == b, b == c}], q},
        q = TShortenProof[p, Method -> "AllPresets", TimeConstraint -> 2];
        Head[q] === ProofObject && q[[2]] === p[[2]] && q[[3]] === p[[3]] &&
            FailureQ[TShortenProof[p, TimeConstraint -> -1]] &&
            FailureQ[TShortenProof[p, Method -> "unknown"]]
    ],
    True,
    TestID -> "ATPShorten/native-preset-portfolio"
]

VerificationTest[
    Module[{a, b, rules, support, paths},
        {a, b} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b"};
        rules = With[{x = a, y = b}, {x -> {y, 3}, x -> {y, 2}, x -> {y, 1}}];
        support = <|3 -> {0, 1, 3}, 2 -> {0, 2}, 1 -> {0, 1}|>;
        paths = WolframInstitute`THVMLink`ATP`Private`shortRadius[
            a, rules, 1, 2, 10, support];
        Sort[Last /@ paths[b]]
    ],
    {{0, 1}, {0, 2}},
    TestID -> "ATPShorten/retain-incomparable-ancestors"
]

VerificationTest[
    Module[{a, b, z, rules, support, left, right, edges, path},
        {a, b, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "z"};
        rules = {a -> {b, 1}, a -> {b, 2}, a -> {b, 3}, z -> {b, 4}};
        support = <|1 -> {0, 1}, 2 -> {0, 2}, 3 -> {0, 3, 5}, 4 -> {0, 3, 4, 5}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 1, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left[b]], Length[right[b]], Last /@ path}
    ],
    {2, 1, {3, 4}},
    TestID -> "ATPShorten/recover-third-citation-when-the-opposite-route-pays-for-it"
]

VerificationTest[
    Module[{a, b, c, d, z, rules, support, left, right, edges, path},
        {a, b, c, d, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "c", "d", "z"};
        rules = {a -> {b, 1}, a -> {b, 2}, a -> {b, 3}, b -> {c, 0}, z -> {d, 4}, d -> {c, 0}};
        support = <|0 -> {0}, 1 -> {0, 1}, 2 -> {0, 2}, 3 -> {0, 3, 5}, 4 -> {0, 3, 4, 5}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 4, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {KeyExistsQ[right, b], Last /@ path}
    ],
    {False, {3, 0, 0, 4}},
    TestID -> "ATPShorten/reconnect-displaced-prefix-at-a-later-meeting-term"
]

VerificationTest[
    Module[{a, b, d, z, rules, support, left, right, edges, path},
        {a, b, d, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "d", "z"};
        rules = {a -> {b, 1}, z -> {d, 2}, d -> {b, 3}};
        support = AssociationMap[{0}&, Range[3]];
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left], Length[right], Intersection[Keys[left], Keys[right]], Last /@ path}
    ],
    {2, 2, {}, {1, 3, 2}},
    TestID -> "ATPShorten/cross-into-known-opposite-terms-without-growing-the-radius"
]

VerificationTest[
    Module[{a, b, d, z, rules, support, left, right, edges, path},
        {a, b, d, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "f(k)", "d", "z"};
        rules = Join[{a -> {b, 1}, z -> {d, 2}},
            WolframInstitute`THVMLink`ATP`Private`shortRules[
                <|3 -> {WolframInstitute`THVMLink`ATP`Private`shortTerm["f(X)"], d}|>]];
        support = AssociationMap[{0}&, Range[3]];
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left], Length[right], Intersection[Keys[left], Keys[right]], Last /@ path}
    ],
    {2, 2, {}, {1, 3, 2}},
    TestID -> "ATPShorten/recheck-first-radius-for-one-way-erasing-crossings"
]

VerificationTest[
    Module[{a, b, d, z, rules, support, left, right, edges},
        {a, b, d, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "d", "z"};
        rules = Join[{a -> {b, 1}, z -> {d, 2}}, Table[d -> {b, i}, {i, 3, 300}]];
        support = AssociationMap[{0}&, Range[300]];
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        {Length[edges], Max[Last /@ edges]}
    ],
    {258, 258},
    TestID -> "ATPShorten/bound-additional-crossings-at-state-limit"
]

VerificationTest[
    Module[{a, b, z, rules, support, left, right, edges},
        {a, b, z} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "z"};
        rules = Join[{z -> {b, 3}}, Table[a -> {b, i}, {i, 1, 520}]];
        support = AssociationMap[{0, #}&, Range[520]];
        support[1] = {0, 1, 521};
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 1, 2, 2, support, Length];
        {Length[DeleteDuplicates[edges]], MemberQ[edges, {Sort[{a, b}], 1}],
            Length[left[b]], Length[right[b]]}
    ],
    {515, True, 2, 1},
    TestID -> "ATPShorten/bound-discarded-citations-and-recover-displaced-first-route"
]

VerificationTest[
    Module[{a, b, c, rules, support, paths},
        {a, b, c} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "c"};
        rules = {a -> {b, 2}, a -> {c, 0}, a -> {b, 0}};
        support = <|0 -> {0}, 2 -> {0, 1, 2}|>;
        paths = WolframInstitute`THVMLink`ATP`Private`shortRadius[
            a, rules, 1, 2, 2, support];
        {Length[paths], KeyExistsQ[paths, c], Last /@ paths[b]}
    ],
    {2, False, {{0}}},
    TestID -> "ATPShorten/finish-cheaper-citations-at-state-limit"
]

VerificationTest[
    Module[{a, b, c, d, rules, support, paths},
        {a, b, c, d} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "c", "d"};
        rules = {a -> {c, 3}, a -> {b, 0}, b -> {c, 0}, c -> {d, 0}, c -> {a, 0}};
        support = <|0 -> {0}, 3 -> {0, 1, 2, 3}|>;
        paths = WolframInstitute`THVMLink`ATP`Private`shortRadius[
            a, rules, 4, 2, 4, support];
        {Length[paths[a]], Sort[{Length[First[#]], Last[#]}& /@ paths[d]]}
    ],
    {1, {{2, {0, 1, 2, 3}}, {3, {0}}}},
    TestID -> "ATPShorten/propagate-cheaper-deeper-path-without-loops"
]

VerificationTest[
    Module[{left, right},
        left = <|"x" -> {{{{"x", 1}}, {0, 1}}, {{{"x", 2}}, {0, 2}}}|>;
        right = <|"x" -> {{{{"x", 3}}, {0, 2, 3}}}|>;
        {
            WolframInstitute`THVMLink`ATP`Private`shortJoin[left, right, 6],
            WolframInstitute`THVMLink`ATP`Private`shortJoin[left, right, 5]
        }
    ],
    {{{{"x", 2}}, {{"x", 3}}}, None},
    TestID -> "ATPShorten/charge-shared-ancestors-once"
]

VerificationTest[
    Module[{goals = {a == c, d == f}, axioms, p, q, merged},
        axioms = {a == b, b == c, d == e, e == f, a == c, d == f};
        p = TFindProof[{a == c, d == f}, {a == c, d == e, e == f}, TimeConstraint -> 2];
        q = TFindProof[{a == c, d == f}, {a == b, b == c, d == f}, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = ReplacePart[q, 3 -> axioms];
        merged = WolframInstitute`THVMLink`ATP`Private`shortCombine[p, q];
        MatchQ[merged, _ProofObject] && merged[[2]] === goals && merged[[3]] === axioms &&
            Length[merged[[4, "Proof"]]] === 6 &&
            MatchQ[WolframInstitute`THVMLink`ATP`Private`atpProofCheck[merged], _Success] &&
            MatchQ[WolframInstitute`THVMLink`ATP`Private`atpProofVerify[merged], _Success]
    ],
    True,
    TestID -> "ATPShorten/combine-complementary-conjuncts"
]

VerificationTest[
    Module[{axioms, p, q, choose, score, valid},
        axioms = {a == b, b == c, d == w, w == e, e == f, a == c, d == f};
        p = TFindProof[{a == c, d == f}, {a == c, d == w, w == e, e == f}, TimeConstraint -> 2];
        q = TFindProof[{a == c, d == f}, {a == b, b == c, d == f}, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = ReplacePart[q, 3 -> axioms];
        choose = WolframInstitute`THVMLink`ATP`Private`shortRouteChoice;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        {score[#], valid[#]}& /@ {choose[p, q], choose[q, p]}
    ],
    {{{2, 6}, True}, {{2, 6}, True}},
    TestID -> "ATPShorten/mix-ordinary-and-weighted-routes-per-goal"
]

VerificationTest[
    Module[{axioms, p, q, merged, keys},
        axioms = {a == b, b == c, b == d, d == e, b == e, d == c};
        p = TFindProof[{a == c, a == e}, {a == b, b == c, b == d, d == e},
            TimeConstraint -> 2];
        q = TFindProof[{a == c, a == e}, {a == b, b == d, d == c, b == e},
            TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = ReplacePart[q, 3 -> axioms];
        merged = WolframInstitute`THVMLink`ATP`Private`shortCombine[p, q];
        keys = Keys[merged[[4, "Proof"]]];
        {Count[keys, {"Axiom", _}], Count[keys, {"Hypothesis", _}],
            Count[keys, {"Conclusion", _}], Length[keys],
            WolframInstitute`THVMLink`ATP`Private`shortValid[merged]}
    ],
    {3, 2, 2, 9, True},
    TestID -> "ATPShorten/share-axiom-across-conjuncts"
]

VerificationTest[
    Module[{axioms, p, q, merged},
        axioms = {a == b, b == c, b == d, a == e, e == z, e == c, e == d,
            a == f, f == g, g == z};
        p = TFindProof[{a == c, a == d, a == z},
            {a == b, b == c, b == d, a == e, e == z}, TimeConstraint -> 2];
        q = TFindProof[{a == c, a == d, a == z},
            {a == e, e == c, e == d, a == f, f == g, g == z}, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = ReplacePart[q, 3 -> axioms];
        merged = WolframInstitute`THVMLink`ATP`Private`shortCombine[p, q];
        {Length[p[[4, "Proof"]]], Length[merged[[4, "Proof"]]],
            WolframInstitute`THVMLink`ATP`Private`shortValid[merged]}
    ],
    {14, 13, True},
    TestID -> "ATPShorten/two-simultaneous-conclusion-changes"
]

VerificationTest[
    Module[{goals, fixed, left, right, p, q, merged},
        fixed = {h == i, j == k, l == m};
        goals = Join[{a == c, a == d, a == z}, fixed];
        left = Join[{a == b, b == c, b == d, a == e, e == z}, fixed];
        right = Join[{a == e, e == c, e == d, a == f, f == g, g == z}, fixed];
        p = TFindProof[goals, left, TimeConstraint -> 2];
        q = TFindProof[goals, right, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> Union[left, right]];
        q = ReplacePart[q, 3 -> Union[left, right]];
        merged = WolframInstitute`THVMLink`ATP`Private`shortCombine[p, q];
        {Length[p[[4, "Proof"]]] - Length[merged[[4, "Proof"]]],
            WolframInstitute`THVMLink`ATP`Private`shortValid[merged]}
    ],
    {1, True},
    TestID -> "ATPShorten/retire-shared-axiom-across-six-conclusions"
]

VerificationTest[
    Module[{goals, left, right, cut, price, score, chosen, exact},
        goals = Table[{"Conclusion", i}, {i, 6}];
        left = <|{"CriticalPairLemma", 1} -> goals[[{1, 2, 3}]],
            {"SubstitutionLemma", 2} -> goals[[{3, 4}]], {"Axiom", 3} -> goals[[{5, 6}]]|>;
        right = <|{"SubstitutionLemma", 4} -> goals[[{1, 2, 3}]],
            {"Axiom", 5} -> goals[[{3, 4}]], {"CriticalPairLemma", 6} -> goals[[{4, 5, 6}]]|>;
        cut = WolframInstitute`THVMLink`ATP`Private`shortGoalCut;
        price[uses_, active_] := With[{keys = Keys[Select[uses, IntersectingQ[#, active]&]]},
            {2 Count[keys, {"CriticalPairLemma", _}] + Count[keys, {"SubstitutionLemma", _}],
                Length[keys]}];
        score[swap_] := price[left, Complement[goals, swap]] + price[right, swap];
        chosen = cut[left, right, goals];
        exact = First[Sort[score /@ Subsets[goals]]];
        {score[chosen], exact, score[Complement[goals, cut[right, left, goals]]]}
    ],
    {{2, 4}, {2, 4}, {2, 4}},
    TestID -> "ATPShorten/compare-joint-goal-cut-with-all-64-assignments"
]

VerificationTest[
    Module[{goals, rows, ax, cp, sub, users},
        goals = Table[{"Conclusion", i}, {i, 70}];
        ax = {"Axiom", 1};
        cp = {"CriticalPairLemma", 2};
        sub = {"SubstitutionLemma", 3};
        rows = <|ax -> <||>, cp -> <|"Proof" -> <|"Construct" -> ax|>|>,
            sub -> <|"Proof" -> <|"Construct" -> cp|>|>|>;
        Do[rows[goal] = <|"Proof" -> <|"Construct" -> sub|>|>, {goal, goals}];
        rows[{"Conclusion", 71}] = <|"Proof" -> <|"MatchingConstruct" -> cp|>|>;
        users = WolframInstitute`THVMLink`ATP`Private`shortGoalUses[rows, Reverse[goals]];
        users === <|sub -> Reverse[goals]|>
    ],
    True,
    TestID -> "ATPShorten/exclude-transitive-fixed-goal-costs-across-machine-words"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, text, result},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"],
            "cnf(ax,axiom,f(X,Y) = X).\ncnf(g,negated_conjecture,f(f(a,b),c) != a).\n",
            "Text"];
        text = WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[path["in.p"], "bare", 5];
        Export[path["input"], StringReplace[text, {
            "cnf(g0_0," -> StringJoin[
                "cnf(extra, plain, f(f(f(a,b),c),c) != a, inference(rw, [status(thm)], [goal_0, t0])).\n",
                "cnf(back, plain, f(f(a,b),c) != a, inference(rw, [status(thm)], [extra, t0])).\n",
                "cnf(g0_0,"],
            "[goal_0, " -> "[back, "
        }], "Text"];
        result = TShortenProof[File[path["input"]], File[path["output"]], "SearchDepth" -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"]}
    ],
    {4, 2},
    TestID -> "ATPShorten/reverse-erasing-rule-from-observed-terms"
]

VerificationTest[
    Module[{term, pair, samples, rules},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        pair = term /@ {"X", "f(X,Y,Z,Y)"};
        samples = term /@ {"f(a,b,c,b)", "f(d,e,g,e)", "f(x,y,z,x)"};
        rules = WolframInstitute`THVMLink`ATP`Private`shortExpansions[pair, 0, samples, 2];
        {
            Sort[First /@ ReplaceList[term["h"], rules]],
            WolframInstitute`THVMLink`ATP`Private`shortExpansions[pair, 0, {term["a"]}, 2]
        } === {Sort[term /@ {"f(h,b,c,b)", "f(h,e,g,e)"}], {}}
    ],
    True,
    TestID -> "ATPShorten/keep-erased-arguments-correlated"
]

VerificationTest[
    Module[{term, pair, samples, hints, rules, expanded},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        pair = term /@ {"X", "f(X,Y,Z)"};
        samples = term /@ {"f(a,g(b),c)"};
        hints = term /@ {"f(a,g(b),c)", "f(d,e,g)", "f(d,e,g)", "f(x,y,z)",
            "f(a,j,k)", "f(a,u,v)", "f(a,X,b)"};
        rules = WolframInstitute`THVMLink`ATP`Private`shortExpansions[pair, 0, samples, 3, hints];
        expanded = First /@ ReplaceList[term["h"], rules];
        {Length[expanded], First[expanded] === term["f(h,g(b),c)"],
            ContainsOnly[Rest[expanded], term /@ {"f(h,e,g)", "f(h,y,z)", "f(h,j,k)", "f(h,u,v)"}],
            DuplicateFreeQ[expanded]}
    ],
    {4, True, True, True},
    TestID -> "ATPShorten/fill-unused-expansion-slots-from-ground-hints"
]

VerificationTest[
    Module[{term, pair, samples, rules},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        pair = term /@ {"X", "f(X,Y,Y,Y,Z)"};
        samples = term /@ {"f(a,g(b),g(b),g(b),c)", "f(a,g(c),g(c),g(c),c)",
            "f(a,g(d),g(d),g(d),c)", "f(a,g(e),g(e),g(e),c)", "f(a,b,b,b,g(g(c)))"};
        rules = WolframInstitute`THVMLink`ATP`Private`shortExpansions[pair, 0, samples, 3];
        First /@ ReplaceList[term["h"], rules] === {term["f(h,b,b,b,g(g(c)))"]}
    ],
    True,
    TestID -> "ATPShorten/charge-repeated-erased-arguments-before-ranking-bindings"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, text, result},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"],
            "cnf(ax,axiom,f(X) = X).\ncnf(g,negated_conjecture,f(f(f(f(a)))) != a).\n",
            "Text"];
        text = WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[path["in.p"], "bare", 5];
        Export[path["input"], StringReplace[text, {
            "cnf(g0_0," -> StringJoin[
                "cnf(extra, plain, f(f(f(f(a)))) != f(a), inference(rw, [status(thm)], [goal_0, t0])).\n",
                "cnf(back, plain, f(f(f(f(a)))) != a, inference(rw, [status(thm)], [extra, t0])).\n",
                "cnf(g0_0,"],
            "[goal_0, " -> "[back, "
        }], "Text"];
        result = TShortenProof[File[path["input"]], File[path["output"]],
            "SearchDepth" -> 1, "TermLimit" -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"]}
    ],
    {6, 4},
    TestID -> "ATPShorten/reuse-known-edges-beyond-search-depth"
]

VerificationTest[
    Module[{trace, hint, edges, names, support},
        trace = <|"Goal" -> {a, d}, "Chain" -> {{{b, a}, "t0"}, {{b, b}, "t2"}}|>;
        hint = <|"Goal" -> {c, a}, "Chain" -> {{{c, b}, "t1"}, {{b, b}, "t0"}}|>;
        names = <|"t0" -> 0, "t1" -> 1, "t2" -> 2|>;
        support = <|0 -> {0}, 1 -> {0, 1}, 2 -> {0, 1, 2}|>;
        edges = Join @@ (WolframInstitute`THVMLink`ATP`Private`shortEdges[#, names]& /@
            {trace, hint});
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, c}, edges, support]
    ],
    {{b, 1}, {c, 0}},
    TestID -> "ATPShorten/reuse-hint-edges-and-cheaper-duplicate"
]

VerificationTest[
    Module[{edges, support},
        edges = {{{a, d}, 4}, {{a, b}, 0}, {{b, c}, 0}, {{c, d}, 0}};
        support = <|0 -> {0}, 4 -> Range[0, 4]|>;
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, d}, edges, support]
    ],
    {{b, 0}, {c, 0}, {d, 0}},
    TestID -> "ATPShorten/longer-path-cheaper-proof"
]

VerificationTest[
    Module[{edges, support},
        edges = {{{a, b}, 1}, {{a, b}, 3}, {{b, c}, 3}, {{c, d}, 3}};
        support = <|1 -> {0, 1}, 3 -> {0, 2, 3}|>;
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, d}, edges, support]
    ],
    {{b, 3}, {c, 3}, {d, 3}},
    TestID -> "ATPShorten/reuse-shared-lemma-on-parallel-edge"
]

VerificationTest[
    Module[{edges, support},
        edges = {{{a, b}, 1}, {{b, e}, 2}, {{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}};
        support = <|1 -> {0, 1, 4}, 2 -> {0, 2, 5}, 3 -> {0, 3, 6}|>;
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/longer-route-saves-shared-dependencies"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{b, e}, 2}, {{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}},
            {{a, e}, #}& /@ Range[7, 16]];
        support = Join[<|1 -> {0, 1, 4}, 2 -> {0, 2, 5}, 3 -> {0, 3, 6}|>,
            AssociationMap[Range[0, #]&, Range[7, 16]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/discard-over-budget-labels-before-subset-search"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{b, e}, 2}, {{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}},
            {{a, b}, #}& /@ Range[7, 16]];
        support = Join[<|1 -> {0, 1, 4}, 2 -> {0, 2, 5}, 3 -> {0, 3, 6}|>,
            AssociationMap[{0, #, # + 10}&, Range[7, 16]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/bound-unions-before-enumerating-all-subsets"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{b, e}, 2}, {{a, z}, 0}},
            {{z, z[#]}, #}& /@ Range[7, 18],
            {{{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}}];
        support = Join[<|0 -> {0}, 1 -> {0, 1, 4}, 2 -> {0, 2, 5}, 3 -> {0, 3, 6}|>,
            AssociationMap[{0, #}&, Range[7, 18]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/prune-distant-edges-before-union-budget"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{b, e}, 2}},
            {{a, b}, #}& /@ Range[7, 76],
            {{{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}}];
        support = Join[<|1 -> {0, 1, 4}, 2 -> {0, 2, 5}, 3 -> {0, 3, 6}|>,
            AssociationMap[{0, #, # + 100}&, Range[7, 76]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/preserve-reused-label-after-many-parallel-choices"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i]}], 2 i}, {Sort[{u[i], e}], 2 i + 1}}, {i, 4, 40}], 1],
            {{{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}}];
        support = Join[<|3 -> {0, 3, 6}|>, AssociationMap[{0, #, # + 100}&, Range[8, 81]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/weight-private-ancestors-without-spending-union-budget"
]

VerificationTest[
    Module[{edges, support = <|3 -> {0, 3, 6}|>},
        edges = Join[Flatten[Table[
            support[2 i] = {0, 2 i, 1000 + i, 2000 + i};
            support[2 i + 1] = {0, 2 i + 1, 1000 + i, 2000 + i};
            {{Sort[{a, u[i]}], 2 i}, {Sort[{u[i], e}], 2 i + 1}},
            {i, 4, 73}], 1], {{{a, c}, 3}, {{c, d}, 3}, {{d, e}, 3}}];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 3}, {d, 3}, {e, 3}},
    TestID -> "ATPShorten/try-minimum-private-cost-before-truncating-shared-sets"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i, j]}], 2 i}, {Sort[{u[i, j], e}], 2 i + 1}},
            {i, 1, 36}, {j, 2}], 2], {{{a, c}, 90}, {{c, d}, 90}, {{d, e}, 90}}];
        support = AssociationMap[{0, #, 100 + #}&, Append[Range[2, 73], 90]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 90}, {d, 90}, {e, 90}},
    TestID -> "ATPShorten/prioritize-reuse-before-truncating-equal-cost-sets"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i, j]}], 2 i}, {Sort[{u[i, j], e}], 2 i + 1}},
            {i, 1, 36}, {j, 4}], 2], {{{a, c}, 90}, {{c, d}, 90}, {{d, e}, 90}}];
        support = AssociationMap[{0, #, 100 + #}&, Append[Range[2, 73], 90]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 90}, {d, 90}, {e, 90}},
    TestID -> "ATPShorten/avoid-spending-union-budget-on-one-sided-citations"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i, j]}], 2 i}, {Sort[{u[i, j], e}], 2 i + 1}},
            {i, 1, 36}, {j, 4}], 2],
            {{{a, b}, 90}, {{b, c}, 90}, {{c, d}, 91}, {{d, e}, 91}}];
        support = Join[AssociationMap[{0, #, 100 + #, 200 + #}&, Range[2, 73]],
            <|90 -> {0, 90}, 91 -> {0, 91, 92}|>];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{b, 90}, {c, 90}, {d, 91}, {e, 91}},
    TestID -> "ATPShorten/combine-adjacent-lemma-sets-after-budget-overflow"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i, j]}], 2 i}, {Sort[{u[i, j], f}], 2 i + 1}},
            {i, 1, 36}, {j, 4}], 2],
            {{{a, b}, 90}, {{b, c}, 90}, {{c, d}, 0}, {{d, e}, 91}, {{e, f}, 91}}];
        support = Join[AssociationMap[{0, #, 100 + #, 200 + #, 300 + #}&, Range[2, 73]],
            <|0 -> {0}, 90 -> {0, 90}, 91 -> {0, 91, 92}|>];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, f}, edges, support]
    ],
    {{b, 90}, {c, 90}, {d, 0}, {e, 91}, {f, 91}},
    TestID -> "ATPShorten/combine-lemma-sets-separated-by-premise-rewrites"
]

VerificationTest[
    Module[{edges, support, uses, path},
        edges = Join[Flatten[Table[
            {{Sort[{a, u[i]}], 2 i}, {Sort[{u[i], v[i]}], 2 i},
                {Sort[{v[i], w[i]}], 2 i + 1}, {Sort[{w[i], g}], 2 i + 1}},
            {i, 1, 36}], 1],
            {{{a, z}, 94}, {{g, z}, 95}, {{a, b}, 90}, {{b, c}, 90}, {{c, d}, 91}, {{d, e}, 91},
                {{e, f}, 92}, {{f, g}, 92}}];
        support = Join[AssociationMap[{0, #, 100 + #, 200 + #}&, Range[2, 73]],
            AssociationMap[{0, #}&, Range[90, 92]],
            AssociationMap[{0, #, 100 + #, 200 + #, 300 + #}&, {94, 95}]];
        uses = WolframInstitute`THVMLink`ATP`Private`shortPathUses[edges, support, {a, g}];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, g}, edges, support];
        {Count[Lookup[uses, Keys[support]], 2], path}
    ],
    {75, {{b, 90}, {c, 90}, {d, 91}, {e, 91}, {f, 92}, {g, 92}}},
    TestID -> "ATPShorten/cover-an-isolated-chain-of-three-shared-lemmas"
]

VerificationTest[
    Module[{edges, support, terms, chosen, alternate, longer},
        terms = Join[{a}, Array[t, 17], {z}];
        edges = Join[{{{a, b}, 1}, {{b, z}, 2}}, Flatten[Table[
            {{Sort[{a, u[i]}], 2 i}, {Sort[{u[i], v[i]}], 2 i},
                {Sort[{v[i], w[i]}], 2 i + 1}, {Sort[{w[i], z}], 2 i + 1}},
            {i, 2, 37}], 1], MapIndexed[{Sort[#1], 90 + Ceiling[First[#2]/2]}&,
                Partition[terms, 2, 1]]];
        support = Join[AssociationMap[Prepend[100 # + Range[14], 0]&, Range[75]],
            AssociationMap[{0, #}&, Range[91, 99]]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        longer = Join[{a}, Array[r, 9], {z}];
        alternate = Join[edges, MapIndexed[{Sort[#1], If[First[#2] <= 5, 1, 2]}&,
            Partition[longer, 2, 1]]];
        {First /@ chosen === Rest[terms], Union[Last /@ chosen],
            WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, alternate, support] === chosen}
    ],
    {True, Range[91, 99], True},
    TestID -> "ATPShorten/spread-shared-costs-over-a-long-branch-after-union-overflow"
]

VerificationTest[
    Module[{terms, alternate, edges, support, path},
        terms = Join[{a}, Array[t, 17], {z}];
        alternate = Join[{a}, Array[r, 9], {z}];
        edges = Join[{{{a, b}, 1}, {{b, z}, 2}, {Sort[{b, r[5]}], 0}},
            MapIndexed[{Sort[#1], If[First[#2] <= 5, 1, 2]}&, Partition[alternate, 2, 1]],
            MapIndexed[{Sort[#1], 90 + Ceiling[First[#2]/2]}&, Partition[terms, 2, 1]]];
        support = Join[<|0 -> {0}|>, AssociationMap[Prepend[100 # + Range[14], 0]&, {1, 2}],
            AssociationMap[{0, #}&, Range[91, 99]]];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        First /@ path === Rest[terms]
    ],
    True,
    TestID -> "ATPShorten/enumerate-sparse-routes-when-lemma-unions-overflow"
]

VerificationTest[
    Module[{routes, diamonds, parallel},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        diamonds[n_] := Flatten[Table[{{Sort[{i, u[i, j]}], 1}, {Sort[{u[i, j], i + 1}], 2}},
            {i, n}, {j, 2}], 2];
        parallel[n_] := Join[Table[{{a, b}, i}, {i, n}], Table[{{b, c}, i}, {i, 16}]];
        {Length[routes[{1, 7}, diamonds[6]]], routes[{1, 8}, diamonds[7]],
            Length[routes[{a, c}, parallel[16]]], routes[{a, c}, parallel[17]]}
    ],
    {64, None, 256, None},
    TestID -> "ATPShorten/bound-sparse-enumeration-by-cycles-and-parallel-citations"
]

VerificationTest[
    Module[{routes, branches},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        branches[n_] := Join[{{{a, z}, 0}}, Catenate[Table[
            {{Sort[{a, u[i]}], 2 i}, {Sort[{u[i], z}], 2 i + 1}}, {i, n}]]];
        {Length[routes[{a, z}, branches[63]]], routes[{a, z}, branches[64]]}
    ],
    {64, None},
    TestID -> "ATPShorten/add-path-count-bounds-across-exclusive-branches"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Table[{{a, b}, i}, {i, 20}], Table[{{b, c}, i}, {i, 21, 40}],
            {{{c, d}, 41}}];
        support = AssociationMap[{0, #}&, Range[41]];
        support[41] = Range[0, 20];
        paths = routes[{a, d}, edges, support];
        {routes[{a, d}, edges], Length[paths], Union[paths[[All, 2, 2]]],
            Union[paths[[All, 1, 2]]]}
    ],
    {None, 20, Range[21, 40], {1}},
    TestID -> "ATPShorten/drop-parallel-citations-covered-by-mandatory-path-rows"
]

VerificationTest[
    Module[{choices, support, reduced, price},
        choices = {{1, 2, 3}, {4, 5}, {6}};
        support = <|1 -> {0, 7, 9}, 2 -> {0, 7, 8}, 3 -> {0, 11}, 4 -> {0, 8, 10},
            5 -> {0, 9, 10}, 6 -> {0, 9}|>;
        reduced = WolframInstitute`THVMLink`ATP`Private`shortPathChoices[choices, support];
        price[ids_] := Length[Union @@ (support /@ ids)];
        {Sort /@ reduced, Min[price /@ Tuples[choices]] === Min[price /@ Tuples[reduced]]}
    ],
    {{{1, 3}, {5}, {6}}, True},
    TestID -> "ATPShorten/retain-incomparable-rows-after-mandatory-support-discount"
]

VerificationTest[
    Module[{routes, edges, support, paths, choices},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, 10 i + j}, {i, 12}, {j, 3}], 1];
        support = AssociationMap[{0, Mod[#, 10]}&, Last /@ edges];
        paths = routes[{1, 13}, edges, support];
        choices = Sort[Union[Mod[Last /@ #, 10]]& /@ paths];
        {choices, AllTrue[Catenate[paths], Quotient[Last[#], 10] + 1 === First[#]&]}
    ],
    {{{1}, {2}, {3}}, True},
    TestID -> "ATPShorten/group-identical-dependency-choices-with-local-citation-ids"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, 2 i + j}, {i, 12}, {j, 0, 1}], 1];
        support = AssociationMap[If[EvenQ[#], {0, #, 100 + #}, {0, #}]&, Range[2, 25]];
        paths = routes[{1, 13}, edges, support];
        {Length[paths], Last /@ First[paths]}
    ],
    {1, Range[3, 25, 2]},
    TestID -> "ATPShorten/minimize-independent-citation-choices-without-full-product"
]

VerificationTest[
    Module[{routes, edges, support, paths, cost},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, 2 i + j}, {i, 12}, {j, 0, 1}], 1];
        support = AssociationMap[If[EvenQ[#], {0, #},
            {0, 100 + Ceiling[(# - 1)/4], 200 + Ceiling[(# - 1)/4]}]&, Range[2, 25]];
        cost[rows_] := Length[rows] + Count[rows, n_ /; 0 < n < 100]/100;
        paths = routes[{1, 13}, edges, support, cost];
        {Length[paths], Last /@ First[paths]}
    ],
    {1, Range[3, 25, 2]},
    TestID -> "ATPShorten/keep-shared-options-together-and-apply-critical-pair-tiebreak"
]

VerificationTest[
    Module[{routes, pairs, edges, support, paths, cost},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        pairs = Subsets[Range[5], {2}];
        edges = Catenate[MapIndexed[Function[{pair, i},
            {{First[i], First[i] + 1}, #}& /@ pair], pairs]];
        support = AssociationMap[{0, #}&, Range[5]];
        cost[rows_] := Length[rows] + Boole[MemberQ[rows, 3]]/10;
        paths = routes[{1, 11}, edges, support, cost];
        {Length[paths], Union[Last /@ First[paths]],
            cost[Union[Prepend[Last /@ First[paths], 0]]] ===
                Min[cost[Union[Prepend[#, 0]]]& /@ Tuples[pairs]]}
    ],
    {1, {1, 2, 4, 5}, True},
    TestID -> "ATPShorten/solve-a-connected-citation-cover-against-1024-assignments"
]

VerificationTest[
    Module[{routes, edges, support, paths, cost},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, j}, {i, 25}, {j, i, i + 1}], 1];
        support = AssociationMap[{0, #}&, Range[26]];
        cost[rows_] := Length[rows] + Count[rows, _?OddQ]/100;
        paths = routes[{1, 26}, edges, support, cost];
        {Length[paths], Union[Last /@ First[paths]],
            AllTrue[First[paths], MemberQ[edges, {{First[#] - 1, First[#]}, Last[#]}]&]}
    ],
    {1, Range[2, 26, 2], True},
    TestID -> "ATPShorten/cut-large-connected-citation-cover-with-weighted-ties"
]

VerificationTest[
    Module[{routes, edges, support, cost, result, ids},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, j}, {i, 25}, {j, i, i + 1}], 1];
        support = AssociationMap[{0, #, 100 + Mod[#, 2]}&, Range[26]];
        cost[rows_] := Length[rows] + Count[rows, _?OddQ]/100;
        result = routes[{1, 26}, edges, support, cost];
        ids = Last /@ First[result];
        {Union[ids], cost[Union @@ (support /@ ids)],
            AllTrue[First[result], MemberQ[edges, {{First[#] - 1, First[#]}, Last[#]}]&]}
    ],
    {Range[2, 26, 2], 15, True},
    TestID -> "ATPShorten/charge-shared-ancestors-once-in-large-binary-cuts"
]

VerificationTest[
    Module[{routes, edges, support, paths, cost},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Flatten[Table[{{i, i + 1}, j}, {i, 25}, {j, i, i + 1}], 1],
            {{{26, 27}, 27}, {{26, 27}, 28}, {{27, 28}, 28}, {{27, 28}, 29},
                {{28, 29}, 29}, {{28, 29}, 27}, {{29, 30}, 32}, {{29, 30}, 31}, {{29, 30}, 30}}];
        support = AssociationMap[{0, #}&, Range[32]];
        cost[rows_] := Length[rows] + Count[rows, _?OddQ]/100 +
            Length[Intersection[rows, {29, 32}]]/100;
        paths = routes[{1, 30}, edges, support, cost];
        {Length[paths], Union[Last /@ First[paths]],
            AllTrue[First[paths], MemberQ[edges, {{First[#] - 1, First[#]}, Last[#]}]&]}
    ],
    {1, Join[Range[2, 26, 2], {27, 28, 30}], True},
    TestID -> "ATPShorten/combine-cut-with-odd-cycle-and-three-way-citations"
]

VerificationTest[
    Module[{routes, edges, support, paths, cost, ids},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{i, i + 1}, j}, {i, 25}, {j, {i, Mod[i, 25] + 1}}], 1];
        support = AssociationMap[{0, #}&, Range[25]];
        cost[rows_] := Length[rows] + Count[rows, _?OddQ]/100 + Total[rows]/10000;
        paths = routes[{1, 26}, edges, support, cost];
        If[paths === None, Return[None]];
        ids = Last /@ First[paths];
        {Union[ids], AllTrue[First[paths], MemberQ[edges, {{First[#] - 1, First[#]}, Last[#]}]&]}
    ],
    {Prepend[Range[2, 24, 2], 1], True},
    TestID -> "ATPShorten/branch-on-a-connected-odd-cycle-of-citations"
]

VerificationTest[
    Module[{solve, support, choices, plan, score, result},
        solve = WolframInstitute`THVMLink`ATP`Private`shortMixedChoices;
        choices = {{1, 2}, {2, 3}, {3, 4, 5}, {5, 6}, {6, 7}, {7, 8}, {8, 1}};
        support = AssociationMap[{0, #}&, Range[8]];
        plan = WolframInstitute`THVMLink`ATP`Private`shortChoiceComponents[
            WolframInstitute`THVMLink`ATP`Private`shortPathGroupsByCost[choices, support], support];
        score[ids_] := Length[Union @@ (support /@ ids)];
        result = solve[plan, support, Length, 3];
        {solve[plan, support, Length, 2], result =!= None &&
            MemberQ[Tuples[choices], First[result]] && score[First[result]] === Min[score /@ Tuples[choices]]}
    ],
    {None, True},
    TestID -> "ATPShorten/require-all-three-citation-branches-before-selecting-a-cut"
]

VerificationTest[
    Module[{plan, support, solve, small, result},
        solve = WolframInstitute`THVMLink`ATP`Private`shortMixedChoices;
        support = AssociationMap[{0, #}&, Range[10]];
        plan = WolframInstitute`THVMLink`ATP`Private`shortChoiceComponents[
            WolframInstitute`THVMLink`ATP`Private`shortPathGroupsByCost[
                {{1, 2, 3}, {4, 5}, {6, 7, 8}, {5, 9}, {4, 10}}, support], support];
        small = solve[plan, support, Length, 5];
        result = First[solve[plan, support, Length, 6]];
        {small, Length[Union[result]], And @@ MapThread[MemberQ, {Values[plan[[2]]], result}]}
    ],
    {None, 4, True},
    TestID -> "ATPShorten/require-complete-component-budget-and-restore-position-order"
]

VerificationTest[
    Module[{cut, plan, support},
        cut = WolframInstitute`THVMLink`ATP`Private`shortPathCut;
        plan = {4, <|1 -> {1, 2}, 2 -> {3, 4}|>, {}, {0}};
        support = <|1 -> {0, 1, 5}, 2 -> {0, 2}, 3 -> {0, 3, 1}, 4 -> {0, 4, 5}|>;
        cut[plan, support, Length]
    ],
    None,
    TestID -> "ATPShorten/reject-conflicting-sides-for-shared-ancestors"
]

VerificationTest[
    Module[{cut, plan, support, cost, result, score, choices},
        cut = WolframInstitute`THVMLink`ATP`Private`shortPathCut;
        choices = {{1, 2}, {4, 3}, {5, 6}, {8, 7}, {9, 10}, {12, 11}};
        plan = {64, AssociationThread[Range[6], choices], {}, {0}};
        support = AssociationThread[Range[12], Prepend[#, 0]& /@ {
            {1, 3}, {2}, {3, 5}, {2, 4}, {5}, {4, 6, 8}, {5, 7}, {8},
            {7, 9}, {8, 10}, {1, 9, 11}, {10, 12}}];
        cost[rows_] := Length[rows] + Total[rows]/100;
        score[ids_] := cost[Union @@ (support /@ ids)];
        result = First[cut[plan, support, cost]];
        MemberQ[Tuples[choices], result] && score[result] === Min[score /@ Tuples[choices]]
    ],
    True,
    TestID -> "ATPShorten/compare-multi-parent-cut-with-all-64-assignments"
]

VerificationTest[
    Module[{cut, support, plan},
        cut = WolframInstitute`THVMLink`ATP`Private`shortPathCut;
        support = Append[AssociationMap[{0, #}&, Range[6]], 7 -> {0}];
        plan = {8, <|1 -> {1, 2}, 2 -> {2, 3}, 3 -> {1, 3}|>, {}, {0}};
        {cut[plan, support, Length], cut[ReplacePart[plan, 2 ->
            <|1 -> {1, 2}, 2 -> {3, 2}, 3 -> {4, 5}, 4 -> {6, 5}, 5 -> {7}|>],
            support, Length]}
    ],
    {None, {{2, 2, 5, 5, 7}}},
    TestID -> "ATPShorten/reject-odd-cycles-and-orient-disconnected-citation-pairs"
]

VerificationTest[
    Module[{models, support, plan, large},
        models = WolframInstitute`THVMLink`ATP`Private`shortPathModels;
        support = AssociationMap[{0, #}&, Range[25]];
        plan = {4, <|1 -> {1, 2}, 2 -> {3, 2}|>, {}, {0}};
        large = {25, <|1 -> Range[25]|>, {}, {0}};
        {models[plan, support, Length, 1], models[plan, support, Length, 3],
            models[large, support, Length, 64]}
    ],
    {None, {{2, 2}}, None},
    TestID -> "ATPShorten/fall-back-on-unfinished-or-oversized-citation-models"
]

VerificationTest[
    Module[{edges, support, uses},
        edges = {{{a, b}, 1}, {{a, b}, 2}, {{b, c}, 2}, {{c, z}, 3},
            {{a, d}, 1}, {{d, z}, 3}, {{a, z}, 2}};
        support = <|1 -> {0, 1, 4}, 2 -> {0, 2, 4}, 3 -> {0, 3}|>;
        uses = WolframInstitute`THVMLink`ATP`Private`shortPathUses[edges, support, {a, z}];
        Lookup[uses, Range[0, 4]]
    ],
    {3, 1, 2, 1, 2},
    TestID -> "ATPShorten/count-reuse-only-within-one-endpoint-branch"
]

VerificationTest[
    Module[{edges, support, uses},
        edges = {{{a, b}, 1}, {{a, c}, 1}, {{b, c}, 2}, {{b, z}, 3}, {{c, z}, 3}};
        support = <|1 -> {0, 1, 4}, 2 -> {0, 2}, 3 -> {0, 3, 4}|>;
        uses = WolframInstitute`THVMLink`ATP`Private`shortPathUses[edges, support, {a, z}];
        Lookup[uses, Range[0, 4]]
    ],
    {3, 1, 1, 1, 2},
    TestID -> "ATPShorten/count-one-departure-and-one-arrival-per-path"
]

VerificationTest[
    Module[{edges, support, uses, graph, maximum},
        edges = Flatten[Table[{{Sort[{a, u[i]}], 0}, {Sort[{u[i], m}], 1},
            {Sort[{u[i], z}], 0}}, {i, 6}], 1];
        support = <|0 -> {0}, 1 -> {0, 1}|>;
        uses = WolframInstitute`THVMLink`ATP`Private`shortPathUses[edges, support, {a, z}];
        graph = Graph[UndirectedEdge @@@ (First /@ edges)];
        maximum = Max[Count[Partition[#, 2, 1], {m, _} | {_, m}]& /@
            FindPath[graph, a, z, Infinity, All]];
        {uses[0], uses[1], maximum}
    ],
    {4, 2, 2},
    TestID -> "ATPShorten/bound-reuse-at-an-interior-hub-by-simple-path-degree"
]

VerificationTest[
    Module[{edges, support, uses, graph, maximum},
        edges = Join[{{{a, b}, 0}, {{d, e}, 0}, {{g, z}, 0}},
            {#, 1}& /@ Join[Subsets[{b, c, d}, {2}], Subsets[{e, f, g}, {2}]]];
        support = <|0 -> {0}, 1 -> {0, 1, 2}|>;
        uses = WolframInstitute`THVMLink`ATP`Private`shortPathUses[edges, support, {a, z}];
        graph = Graph[UndirectedEdge @@@ (First /@ edges)];
        maximum = Max[Length /@ FindPath[graph, a, z, Infinity, All]] - 4;
        {Lookup[uses, {1, 2}], maximum}
    ],
    {{4, 4}, 4},
    TestID -> "ATPShorten/exclude-cycles-within-each-dependency-component"
]

VerificationTest[
    Module[{sets, layers, eligible, direct},
        sets = Subsets[Range[12], {1, 5}];
        layers = {{{2, 4}, {3, 5}, {6}}, {{5}, {7, 9}}, {{13}, {1}, {6, 8}}};
        direct[set_] := AllTrue[layers, Function[layer, AnyTrue[layer, ContainsAll[set, #]&]]];
        eligible = WolframInstitute`THVMLink`ATP`Private`shortLayerSets;
        {eligible[sets, layers] === Select[sets, direct], eligible[sets, {}] === sets,
            eligible[sets, {{{13}}}], eligible[{}, layers]}
    ],
    {True, True, {}, {}},
    TestID -> "ATPShorten/compare-batched-layer-filter-with-direct-inclusion"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 91}, {{f, g}, 91}}, Flatten[Table[
            {{Sort[{b, u[i, j]}], 2 i}, {Sort[{u[i, j], f}], 2 i + 1}},
            {i, 1, 36}, {j, 2}], 2], {{{b, c}, 90}, {{c, d}, 90}, {{d, f}, 90}}];
        support = AssociationMap[{0, #, 100 + #}&, Join[Range[2, 73], {90, 91}]];
        support[0] = {0};
        {WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, g}, edges, support],
            WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{s, t},
                Join[edges, {{{a, s}, 0}, {{g, t}, 0}}], support]}
    ],
    {{{b, 91}, {c, 90}, {d, 90}, {f, 90}, {g, 91}},
        {{a, 0}, {b, 91}, {c, 90}, {d, 90}, {f, 90}, {g, 91}, {t, 0}}},
    TestID -> "ATPShorten/include-mandatory-layer-dependencies-before-budget"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{b, e}, 2}}, Flatten[Table[
            {Sort[{a, u[i, j]}], i}, {i, 1, 70}, {j, 4}], 1],
            {{{a, c}, 90}, {{c, d}, 90}, {{d, e}, 90}}];
        support = AssociationMap[{0, #, 100 + #, 200 + #}&, Append[Range[70], 90]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, e}, edges, support]
    ],
    {{c, 90}, {d, 90}, {e, 90}},
    TestID -> "ATPShorten/exclude-dead-end-uses-from-shared-lemma-ranking"
]

VerificationTest[
    Module[{edges, labels, paths, routes, steps, support, charge, score, chosen},
        edges = {{{a, b}, 8}, {{b, e}, 9}, {{a, c}, 2}, {{a, c}, 6},
            {{c, d}, 3}, {{c, d}, 6}, {{c, d}, 7}, {{d, e}, 4}, {{d, e}, 7},
            {{b, d}, 5}, {{b, c}, 1}, {{b, c}, 10}};
        labels = GroupBy[edges, First -> Last];
        paths = FindPath[Graph[UndirectedEdge @@@ Keys[labels]], a, e, Infinity, All];
        routes = Catenate[Tuples[labels /@ (Sort /@ Partition[#, 2, 1])]& /@ paths];
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {1, 0}},
            3 -> {"rw", {0, 0}}, 4 -> {"rw", {3, 0}}, 5 -> {"rw", {0, 0}},
            6 -> {"rw", {1, 3}}, 7 -> {"rw", {3, 5}}, 8 -> {"rw", {2, 0}},
            9 -> {"rw", {4, 0}}, 10 -> {"rw", {1, 0}}|>;
        support = Last[WolframInstitute`THVMLink`ATP`Private`shortSearchSupport[
            steps, <||>, 1, {}]];
        charge[s_] := WolframInstitute`THVMLink`ATP`Private`shortCharge[steps, s];
        score[r_] := With[{used = WolframInstitute`THVMLink`ATP`Private`shortAncestors[steps, r]},
            {Length[r] + Length[used], Count[steps /@ used, {"cp", _}]}];
        Length[routes] === 45 && AllTrue[{1, 3, 5, 6}, Function[id,
            steps[id] = {"cp", Last[steps[id]]};
            chosen = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[
                {a, e}, edges, support, charge];
            score[Last /@ chosen] === First[Sort[score /@ routes]]
        ]]
    ],
    True,
    TestID -> "ATPShorten/compare-shared-path-cost-against-all-citations"
]

VerificationTest[
    Module[{edges, support},
        edges = Join[{{{a, b}, 1}, {{a, b}, 2}, {{b, c}, 3}},
            {{a, b}, #}& /@ Range[10, 20]];
        support = Join[<|1 -> {0, 1, 4}, 2 -> {0, 2, 5, 6}, 3 -> {0, 3, 5, 6}|>,
            AssociationMap[{0, #, # + 100}&, Range[10, 20]]];
        WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, c}, edges, support]
    ],
    {{b, 2}, {c, 3}},
    TestID -> "ATPShorten/keep-distinct-citations-with-shared-ancestors"
]

VerificationTest[
    Module[{edges, support, left, right, links},
        edges = {{{b, c}, 0}};
        support = <|0 -> {0}|>;
        left = <|b -> {{{{u, 0}, {b, 0}}, {0}}}, x -> {{{{x, 0}}, {0}}}|>;
        right = <|c -> {{{{c, 0}}, {0}}}|>;
        links = WolframInstitute`THVMLink`ATP`Private`shortConnect[{a, d}, edges, left, right];
        {FreeQ[links, x],
            WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, d}, links, support]}
    ],
    {True, {{u, 0}, {b, 0}, {c, 0}, {d, 0}}},
    TestID -> "ATPShorten/join-search-through-existing-middle"
]

VerificationTest[
    Module[{p, q, axioms, goals, result},
        goals = {h[a, d] == h[c, e], g[c] == g[a]};
        axioms = {a == b, b == c, e == d, c == a};
        p = TFindProof[{h[a, d] == h[c, e], g[c] == g[a]},
            {a == b, b == c, e == d}, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, goals, axioms];
        result = TShortenProof[p, TimeConstraint -> 2];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            WolframInstitute`THVMLink`ATP`Private`shortScore[q],
            WolframInstitute`THVMLink`ATP`Private`shortScore[result], result[[3]] === axioms}
    ],
    {True, {3, 7}, {3, 7}, True},
    TestID -> "ATPShorten/shortest-ground-axiom-paths-in-context"
]

VerificationTest[
    Module[{graph, steps},
        graph = Graph[{a <-> b, b <-> c, h[a] <-> u, u <-> v, v <-> h[c]}];
        steps = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps;
        {steps[graph, h[a], h[c]], steps[graph, h[a], h[z]],
            steps[graph, u, h[c]], steps[graph, g[a, a], g[c, z]]}
    ],
    {{{h[b], {1}}, {h[c], {1}}}, $Failed, {{v, {}}, {h[c], {}}}, $Failed},
    TestID -> "ATPShorten/compare-ground-context-and-root-paths"
]

VerificationTest[
    Module[{p, q, axioms},
        axioms = {a == b, h[k[b]] == c, h[k[a]] == u, u == v, v == c};
        p = TFindProof[h[k[a]] == c, {h[k[a]] == u, u == v, v == c}, TimeConstraint -> 2];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, h[k[a]] == c, axioms];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            WolframInstitute`THVMLink`ATP`Private`shortScore[q]}
    ],
    {True, {2, 5}},
    TestID -> "ATPShorten/ground-context-rewrite-then-root"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[f[f[b, e], e] == b, {ForAll[x, f[x, e] == x]}, TimeConstraint -> 2];
        axioms = Append[p[[3]], ForAll[x, f[f[x, e], e] == x]];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {1, 3}
    ],
    True,
    TestID -> "ATPShorten/use-quantified-axiom-on-ground-terms"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[f[a] == k[a],
            {ForAll[x, f[x] == g[x]], ForAll[x, g[x] == h[x]], ForAll[x, h[x] == k[x]]},
            TimeConstraint -> 2];
        axioms = Join[p[[3]], {ForAll[x, g[x] == k[x]], ForAll[x, f[x] == h[x]]}];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {2, 5}
    ],
    True,
    TestID -> "ATPShorten/bridge-quantified-rules-via-proof-intermediates"
]

VerificationTest[
    Module[{p, q, axioms, goal, original, ground, score},
        goal = h[f[a]] == h[z[a]];
        original = {h[f[a]] == p1, p1 == p2, p2 == p3, p3 == p4, p4 == p5, p5 == p6,
            p6 == h[z[a]]};
        axioms = Join[original, {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == j[y]],
            ForAll[x, j[x] == k[x]], ForAll[y, k[y] == m[y]], ForAll[x, m[x] == z[x]]}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[p, 3 -> axioms];
        q = ground[p, goal, axioms];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {7, 5, True, True},
    TestID -> "ATPShorten/instantiate-unseen-quantified-path-in-proof-object"
]

VerificationTest[
    Module[{p, q, axioms, goal, original, ground, score},
        goal = a == e;
        original = {a == p1, p1 == p2, p2 == p3, p3 == p4, p4 == p5, p5 == p6,
            p6 == p7, p7 == p8, p8 == e};
        axioms = Join[original, {a == f[b], ForAll[x, f[x] == g[x]], ForAll[y, g[y] == j[y]],
            ForAll[x, j[x] == k[x]], ForAll[y, k[y] == m[y]], ForAll[x, m[x] == z[x]], z[b] == e}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[p, 3 -> axioms];
        q = ground[p, goal, axioms];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {9, 7, True, True},
    TestID -> "ATPShorten/match-unused-premises-to-build-an-object-route"
]

VerificationTest[
    Module[{p, q, axioms, goal, original, ground, score},
        goal = z[b] == f[a, b];
        original = {z[b] == p1, p1 == p2, p2 == p3, p3 == p4, p4 == p5, p5 == p6, p6 == f[a, b]};
        axioms = Join[original, {ForAll[{x, y}, f[x, y] == g[x, y]],
            ForAll[{x, y}, g[x, y] == j[x, y]], ForAll[{x, y}, j[x, y] == k[x, y]],
            ForAll[{x, y}, k[x, y] == m[y]], ForAll[x, m[x] == n[x]], ForAll[x, n[x] == z[x]]}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[p, 3 -> axioms];
        q = ground[p, goal, axioms];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {7, 6, True, True},
    TestID -> "ATPShorten/instantiate-an-erasing-path-from-the-other-object-endpoint"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[f[g[a]] == k[a], {f[g[a]] == u, u == v, v == k[a]},
            TimeConstraint -> 2];
        axioms = Join[p[[3]], {ForAll[x, g[x] == h[x]], ForAll[x, f[h[x]] == k[x]]}];
        p = ReplacePart[p, {3 -> axioms, {4, "Variables"} -> {x}}];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        WolframInstitute`THVMLink`ATP`Private`shortValid[p] &&
            FreeQ[p[[4, "Proof"]], h[a]] && MatchQ[q, _ProofObject] &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {2, 5}
    ],
    True,
    TestID -> "ATPShorten/introduce-unseen-ground-meeting-term"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[f[g[a]] == z, {f[g[a]] == u, u == v, v == k[a], k[a] == z},
            TimeConstraint -> 2];
        axioms = Join[p[[3]], {ForAll[x, g[x] == h[x]], ForAll[x, f[h[x]] == k[x]]}];
        p = ReplacePart[p, {3 -> axioms, {4, "Variables"} -> {x}}];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        WolframInstitute`THVMLink`ATP`Private`shortValid[p] &&
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {3, 7}
    ],
    True,
    TestID -> "ATPShorten/connect-new-meeting-term-to-interior-ground-vertex"
]

VerificationTest[
    Module[{p, q, rows, lemma, goal, axioms, automatic, free, key, initial},
        goal = h[a, a, a] == h[c, c, c];
        axioms = {a == b, b == c};
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        p = WolframInstitute`THVMLink`ATP`Private`shortGround[p, goal, axioms];
        rows = p[[4, "Proof"]];
        key = WolframInstitute`THVMLink`ATP`Private`shortReuseKey;
        initial = key[p];
        lemma = {"SubstitutionLemma", 10} -> <|"Statement" -> HoldForm[a == c],
            "Proof" -> <|"Input" -> {"Axiom", 1}, "Position" -> {},
                "Construct" -> {"Axiom", 2}, "Orientation" -> 1, "Rule" -> (b -> c),
                "OutputExpression" -> HoldForm[a == c], "ConstructSide" -> 1,
                "InputOrientation" -> 1, "Side" -> 2|>|>;
        p = ReplacePart[p, {4, "Proof"} -> Insert[rows, lemma, 4]];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, goal, axioms, True];
        free = WolframInstitute`THVMLink`ATP`Private`shortGroundLemmas[Association[p[[4, "Proof"]]], {}];
        automatic = TShortenProof[p, TimeConstraint -> 3];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[p],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                q[[3]] === axioms && First[WolframInstitute`THVMLink`ATP`Private`shortScore[q]] === 4,
            Keys[free], First[WolframInstitute`THVMLink`ATP`Private`shortScore[automatic]] <= 4,
            First[initial] === {} && Length[Last[initial]] === 6 &&
                First[key[p]] =!= {} && First[key[p]] === First[key[q]] &&
                Last[key[p]] =!= Last[key[q]]}
    ],
    {True, True, {{"SubstitutionLemma", 10}}, True, True},
    TestID -> "ATPShorten/reuse-proved-ground-lemma-and-count-its-derivation"
]

VerificationTest[
    Module[{one, two, key},
        one = <|{"Axiom", 1} -> <|"Statement" -> HoldForm[g[x] == k[x]]|>,
            {"SubstitutionLemma", 2} -> <|"Statement" -> HoldForm[f[x] == k[x]],
                "Proof" -> <|"Input" -> {"Axiom", 1}|>|>|>;
        two = one /. x -> y;
        two = ReplacePart[two, {Key[{"SubstitutionLemma", 2}], "Statement"} -> HoldForm[k[y] == f[y]]];
        key = WolframInstitute`THVMLink`ATP`Private`shortLemmaForms;
        Sort[First[Values[key[one, {x}]]]] === Sort[First[Values[key[two, {y}]]]]
    ],
    True,
    TestID -> "ATPShorten/reuse-alpha-forms-across-reversed-lemmas"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[a, a, a] == h[c, c, c];
        axioms = {b == a, c == b};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            First[score[TShortenProof[p, TimeConstraint -> 3]]] <= 4}
    ],
    {6, 4, True, True, True},
    TestID -> "ATPShorten/derive-a-shared-ground-lemma-from-reversed-axioms"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[a, a, a] == h[e, e, e];
        axioms = {b == a, b == c, d == c, e == d};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {12, 6, True, True},
    TestID -> "ATPShorten/reuse-four-step-ground-path-with-mixed-orientations"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[a, c] == h[b, d];
        axioms = {a == p1, p1 == p2, p2 == p3, p3 == p4, p4 == b,
            c == q1, q1 == q2, q2 == q3, q3 == q4, q4 == d,
            a == x, d == x, x == k, k == l, l == m, m == y, y == b, y == c};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {10, 9, True, True},
    TestID -> "ATPShorten/mine-an-interior-joint-route-in-a-proof-object"
]

VerificationTest[
    Module[{p, q, goals, axioms, ground, score},
        goals = {a == b, c == d};
        axioms = {a == x, d == x, x == k, k == l, l == y, y == b, y == c};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goals, axioms, TimeConstraint -> 2], goals, axioms];
        q = ground[p, goals, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {10, 8, True, True},
    TestID -> "ATPShorten/mine-an-interior-joint-route-across-conclusions"
]

VerificationTest[
    Module[{p, q, goals, axioms, ground, score},
        goals = {h[a] == h[b], h[c] == h[d], r == s};
        axioms = {h[a] == x, h[d] == x, x == k, k == l, l == y, y == h[b], y == h[c], r == s};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goals, axioms, TimeConstraint -> 2], goals, axioms];
        q = ground[p, goals, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {11, 9, True, True},
    TestID -> "ATPShorten/mine-compound-pair-with-unrelated-conclusion"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[f[a], g[b]] == h[r[a], s[b]];
        axioms = {ForAll[x, f[x] == u[x]], ForAll[x, s[x] == u[x]], ForAll[x, u[x] == v[x]],
            ForAll[x, v[x] == w[x]], ForAll[x, w[x] == z[x]], ForAll[x, z[x] == r[x]],
            ForAll[x, z[x] == g[x]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {10, 8, True, True},
    TestID -> "ATPShorten/share-internal-quantified-route-between-distinct-instances"
]

VerificationTest[
    Module[{endpoints, eq, vars},
        endpoints = WolframInstitute`THVMLink`ATP`Private`shortJointEndpoints;
        eq = MapIndexed[{First[#2], #}&, {{f[x], u[x]}, {s[x], u[x]}, {u[x], v[x]},
            {v[x], w[x]}, {w[x], z[x]}, {z[x], r[x]}, {z[x], g[x]}}];
        vars[t_] := If[FreeQ[t, x], {}, {x}];
        {Sort[Keys[endpoints[{{f[a], r[a]}, {g[b], s[b]}}, eq, vars]]],
            endpoints[{{f[a], r[b]}, {g[b], s[b]}}, eq, vars]}
    ],
    {{u[x], z[x]}, <||>},
    TestID -> "ATPShorten/require-consistent-pattern-bindings-within-each-joint-route"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, steps, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, a = b", "cnf(t1, axiom, b = c",
            "cnf(goal_0, negated_conjecture, h(a,a,a) != h(c,c,c)"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, h(",
            {"b,a,a", "c,a,a", "c,b,a", "c,c,a", "c,c,b", "c,c,c"}[[i]],
            ") != h(c,c,c), inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t",
            ToString[Mod[i - 1, 2]], "])).\n"], {i, 6}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_6])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]]];
        again = TShortenProof[File[path["out"]], File[path["replayed"]]];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], again["After"]}
    ],
    {6, 4, 4},
    TestID -> "ATPShorten/share-and-replay-ground-lemma-in-file-proof"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, steps, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, g(X) = f(X)", "cnf(t1, axiom, k(Y) = g(Y)",
            "cnf(goal_0, negated_conjecture, h(f(a),f(b)) != h(k(a),k(b))"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, h(",
            {"g(a),f(b)", "k(a),f(b)", "k(a),g(b)", "k(a),k(b)"}[[i]],
            ") != h(k(a),k(b)), inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t",
            ToString[Mod[i - 1, 2]], "])).\n"], {i, 4}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_4])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]]];
        again = TShortenProof[File[path["out"]], File[path["replayed"]]];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], again["After"]}
    ],
    {4, 3, 3},
    TestID -> "ATPShorten/share-quantified-path-across-distinct-instances"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, steps, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, g(X,Y) = f(Y,X)", "cnf(t1, axiom, k(U,V) = g(U,V)",
            "cnf(goal_0, negated_conjecture, h(f(a,b),f(c,d)) != h(k(b,a),k(d,c))"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, h(",
            {"g(b,a),f(c,d)", "k(b,a),f(c,d)", "k(b,a),g(d,c)", "k(b,a),k(d,c)"}[[i]],
            ") != h(k(b,a),k(d,c)), inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t",
            ToString[Mod[i - 1, 2]], "])).\n"], {i, 4}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_4])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]]];
        again = TShortenProof[File[path["out"]], File[path["replayed"]]];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], again["After"]}
    ],
    {4, 3, 3},
    TestID -> "ATPShorten/share-a-variable-permuting-equation"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[f[a, b], f[c, d]] == h[k[b, a], k[d, c]];
        axioms = {ForAll[{x, y}, g[x, y] == f[y, x]], ForAll[{u, v}, k[u, v] == g[u, v]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        MatchQ[q, _ProofObject] && First[score[p]] === 4 && First[score[q]] === 3 &&
            q[[3]] === axioms && WolframInstitute`THVMLink`ATP`Private`shortValid[q]
    ],
    True,
    TestID -> "ATPShorten/derive-a-shared-variable-permuting-proof-object-lemma"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[f[a, b, c, d], f[e, i, j, l]] == h[k[b, c, d, a], k[i, j, l, e]];
        axioms = {ForAll[{x, y, z, t}, f[x, y, z, t] == g[y, z, t, x]],
            ForAll[{x, y, z, t}, g[x, y, z, t] == k[x, y, z, t]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {4, 3, True, True},
    TestID -> "ATPShorten/use-an-observed-four-variable-rotation-in-object-mining"
]

VerificationTest[
    Module[{variants, eq, inputs, paths},
        variants = WolframInstitute`THVMLink`ATP`Private`shortVariants;
        inputs = Range[12];
        eq = AssociationMap[{inputs, RotateLeft[inputs, #]}&, Range[11]];
        paths = variants[eq, Identity, Range];
        {Union[Values[Counts[First /@ paths]]],
            AllTrue[paths, Last[Last[#]] === RotateLeft[First[Last[#]], First[#]]&]}
    ],
    {{6}, True},
    TestID -> "ATPShorten/bound-renamings-for-twelve-variable-equations"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[z[a, b], z[c, d]] == h[f[a], f[c]];
        axioms = {ForAll[x, f[x] == g[x]], ForAll[{u, v}, z[u, v] == g[u]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        MatchQ[q, _ProofObject] && First[score[p]] === 4 && First[score[q]] === 3 &&
            q[[3]] === axioms && WolframInstitute`THVMLink`ATP`Private`shortValid[q]
    ],
    True,
    TestID -> "ATPShorten/start-a-shared-path-at-the-erasing-equation"
]

VerificationTest[
    Module[{term, paths, moves, vars, path, bad},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        moves = WolframInstitute`THVMLink`ATP`Private`shortPathMoves;
        vars = WolframInstitute`THVMLink`ATP`Private`shortVars;
        path = term /@ {"f(X)", "g(X)", "z(X,Y)"};
        bad = term /@ {"f(X,Y)", "g(X)", "z(X,Z)"};
        paths = {moves[path, True&, vars], moves[Reverse[path], True&, vars]};
        {paths === ConstantArray[{{Last[path], Reverse[Take[path, 2]]}}, 2],
            moves[bad, True&, vars]}
    ],
    {True, {}},
    TestID -> "ATPShorten/no-fresh-variable-when-extending-a-lemma"
]

VerificationTest[
    Module[{term, paths, vars, a, b, c, d, e, equations, targets},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        paths = WolframInstitute`THVMLink`ATP`Private`shortSharedPaths;
        vars = WolframInstitute`THVMLink`ATP`Private`shortVars;
        {a, b, c, d, e} = term /@ {"f(X,Y)", "g(X)", "h(X,Y)", "k(X,Y)", "z(X,Y)"};
        equations = {{a, b}, {b, e}, {a, c}, {c, d}, {d, e}};
        targets = <|a -> 2, e -> 2|>;
        {paths[equations, targets, {}, vars] === {{a, c, d, e}},
            paths[Take[equations, 2], targets, {}, vars]}
    ],
    {True, {}},
    TestID -> "ATPShorten/longer-legal-route-around-erasure"
]

VerificationTest[
    Module[{paths, targets},
        targets = {{h[a, c, e], h[a, c, e]}};
        paths = WolframInstitute`THVMLink`ATP`Private`shortSharedPaths[
            {{a, b}, {b, c}, {c, d}, {d, e}},
            WolframInstitute`THVMLink`ATP`Private`shortRepeated[targets, {}]];
        Sort[paths] === Sort[{{a, b, c}, {a, b, c, d, e}, {c, d, e}}]
    ],
    True,
    TestID -> "ATPShorten/reuse-a-shortest-path-tree-for-multiple-targets"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[f[a], f[b]] == h[k[a], k[b]];
        axioms = {ForAll[x, g[x] == f[x]], ForAll[y, k[y] == g[y]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        MatchQ[q, _ProofObject] && First[score[p]] === 4 && First[score[q]] === 3 &&
            q[[3]] === axioms && WolframInstitute`THVMLink`ATP`Private`shortValid[q]
    ],
    True,
    TestID -> "ATPShorten/derive-a-shared-quantified-lemma-in-proof-object"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = u == v;
        axioms = {u == h[a, a], a == b, b == c, h[c, c] == v};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {6, 5, True},
    TestID -> "ATPShorten/reuse-hidden-nested-steps-in-proof-object"
]

VerificationTest[
    Module[{goal, original, axioms, p, q, rows, ground, mine, extra, score, valid, first},
        goal = h[a, a] == h[d, d];
        original = {a == u, u == v, v == w, w == z, z == d};
        axioms = Join[original, {a == b, b == c, c == d}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        mine = WolframInstitute`THVMLink`ATP`Private`shortMineGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        rows = Association[p[[4, "Proof"]]];
        rows = Join[rows, mine[rows, {List @@ goal}, {}]];
        extra = WolframInstitute`THVMLink`ATP`Private`shortUnusedRows[
            rows, {{a, b}, {b, c}, {c, d}}, {}];
        rows = Join[rows, extra, mine[extra, {{h[a, a], h[c, c]}}, {}]];
        p = ReplacePart[p, {3 -> axioms, {4, "Proof"} -> Normal[rows]}];
        q = ground[p, goal, axioms, True, Function[candidate, first = candidate]];
        {valid[p], First[score[first]], valid[first], First[score[q]], valid[q], q[[3]] === axioms}
    ],
    {True, 6, True, 5, True, True},
    TestID -> "ATPShorten/weight-object-paths-by-shared-lemma-cost"
]

VerificationTest[
    Module[{goal, original, axioms, p, q, ground, score, valid, published = {}, partial},
        goal = h[a, a] == h[d, d];
        original = {a == e, e == f, f == g, g == d};
        axioms = Join[original, {a == b, b == c, c == d}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[ground[p, goal, original, True], 3 -> axioms];
        q = ground[p, goal, axioms, True, Function[r, AppendTo[published, First[score[r]]]]];
        partial = Block[{WolframInstitute`THVMLink`ATP`Private`shortGroundSteps},
            WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[___] := $Failed;
            ground[p, goal, axioms, True]
        ];
        {valid[p], First[score[p]], valid[q], First[score[q]], q[[3]] === axioms, published,
            valid[partial], First[score[partial]]}
    ],
    {True, 5, True, 4, True, {4}, True, 4},
    TestID -> "ATPShorten/rederive-an-object-lemma-from-shorter-premise-path"
]

VerificationTest[
    Module[{ax = {"Axiom", 1}, cp = {"CriticalPairLemma", 2},
        one = {"SubstitutionLemma", 3}, two = {"SubstitutionLemma", 4},
        rows, lemmas, support, pairs},
        rows = <|ax -> <||>, cp -> <|"Proof" -> <|"Construct" -> ax,
            "MatchingConstruct" -> ax|>|>,
            one -> <|"Proof" -> <|"Input" -> cp, "Construct" -> ax|>|>,
            two -> <|"Proof" -> <|"Input" -> ax, "Construct" -> cp|>|>|>;
        lemmas = <|cp -> {f[x], g[x]}, one -> {f[x], h[x]}, two -> {g[x], k[x]}|>;
        pairs = WolframInstitute`THVMLink`ATP`Private`shortPatterns[Values[lemmas], {x}];
        support = WolframInstitute`THVMLink`ATP`Private`shortObjectSupport[
            rows, lemmas, {x}, Prepend[pairs, {a, b}], 1];
        {support[1], Length[support[2]], Length[Union[support[3], support[4]]]}
    ],
    {{0}, 3, 5},
    TestID -> "ATPShorten/charge-a-shared-object-critical-pair-twice-in-total"
]

VerificationTest[
    Module[{support, rules, chains, discounted, route, edges},
        support = <|1 -> {0}, 2 -> {0, 1, 2}, 3 -> {0, 1, 2, 3}|>;
        rules = Table[<|"AxiomKey" -> {"Axiom", i}|>, {i, 3}];
        chains = {{<|"RuleIdx" -> 1|>, <|"RuleIdx" -> 1|>}, {<|"RuleIdx" -> 3|>}};
        discounted = WolframInstitute`THVMLink`ATP`Private`shortJointSupport[
            support, rules, chains];
        route = WolframInstitute`THVMLink`ATP`Private`shortKnownPath;
        edges = {{{a, b}, 1}, {{b, c}, 1}, {{a, c}, 2}};
        {route[{a, c}, edges, discounted[[1]]], route[{a, c}, edges, discounted[[2]]],
            discounted[[2]] === support}
    ],
    {{{c, 2}}, {{b, 1}, {c, 1}}, True},
    TestID -> "ATPShorten/discount-only-ancestors-paid-by-other-goals"
]

VerificationTest[
    Module[{graph, edges, positions, active},
        edges = Join[{{a, b}, {b, c}, {d, e}, {f, g}, {x, y}},
            Table[{u[i], v[i]}, {i, 513}]];
        graph = Graph[UndirectedEdge @@@ edges];
        positions = AssociationMap[{}&, edges];
        active = WolframInstitute`THVMLink`ATP`Private`shortObjectPositions[
            graph, positions, {{a, c}, {d, e}, {f, x}, {y, y}}];
        Sort[Keys[active]]
    ],
    {{a, b}, {b, c}, {d, e}},
    TestID -> "ATPShorten/filter-object-components-before-weighted-budget"
]

VerificationTest[
    Module[{target = {h[a, d], h[c, f]}, chain, positions},
        chain = {
            <|"NewExpr" -> Inactive[Equal][h[b, d], h[c, f]], "Position" -> {1, 1}|>,
            <|"NewExpr" -> Inactive[Equal][h[c, d], h[c, f]], "Position" -> {1, 1}|>,
            <|"NewExpr" -> Inactive[Equal][h[c, d], h[c, e]], "Position" -> {2, 2}|>,
            <|"NewExpr" -> Inactive[Equal][h[c, d], h[c, d]], "Position" -> {2, 2}|>
        };
        positions = WolframInstitute`THVMLink`ATP`Private`shortChainPositions[
            <|{h[a, d], h[b, d]} -> {}|>, {target}, {chain}];
        Lookup[positions, Partition[{h[a, d], h[b, d], h[c, d], h[c, e], h[c, f]}, 2, 1]]
    ],
    {{}, {1}, {2}, {2}},
    TestID -> "ATPShorten/include-both-sides-of-nested-routes-in-weighted-search"
]

VerificationTest[
    Module[{graph, edges, positions, active},
        edges = Join[{{a, b}, {b, c}, {c, d}, {b, e}, {b, f}, {f, g}, {b, g}},
            Table[{e, u[i]}, {i, 513}]];
        graph = Graph[UndirectedEdge @@@ edges];
        positions = AssociationMap[{}&, edges];
        active = WolframInstitute`THVMLink`ATP`Private`shortObjectPositions[
            graph, positions, {{a, d}, {b, c}}];
        Sort[Keys[active]]
    ],
    {{a, b}, {b, c}, {c, d}},
    TestID -> "ATPShorten/strip-dead-branches-and-attached-cycles"
]

VerificationTest[
    Module[{positions, edges, calls = {}},
        positions = <|{a, b} -> {}, {f[a], f[b]} -> {1},
            {h[c, a], h[c, b]} -> {2}|>;
        edges = Block[{WolframInstitute`THVMLink`ATP`Private`identifyRule},
            WolframInstitute`THVMLink`ATP`Private`identifyRule[x_, pos_, y_, _] :=
                (AppendTo[calls, {x, pos, y}]; 1);
            WolframInstitute`THVMLink`ATP`Private`shortObjectEdges[
                positions, {<|"AxiomKey" -> {"Axiom", 1}|>}]
        ];
        {calls, Sort[DeleteDuplicates[edges]] === Sort[{#, 1}& /@ Keys[positions]]}
    ],
    {{{a, {}, b}, {b, {}, a}}, True},
    TestID -> "ATPShorten/cache-object-rule-lookups-across-contexts"
]

VerificationTest[
    Module[{rules, chain, build, edges},
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[
            {{f[x_], g[x_]}, {f[a], g[a]}, {h[x_], g[a]}},
            Table[{"Axiom", i}, {i, 3}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        edges = WolframInstitute`THVMLink`ATP`Private`shortObjectEdges[
            <|{f[a], g[a]} -> {}|>, rules, 0];
        chain = build[{{g[a], {}}, {h[b], {}}}, {f[a], h[b]}, rules, {2, 3}];
        {Sort[Last /@ edges], Lookup[chain, "RuleIdx"], Lookup[chain, "Position"],
            build[{{g[a], {}}}, {f[a], g[a]}, rules, {3}] === $Failed}
    ],
    {{1, 2}, {3, 5}, {{1}, {2}}, True},
    TestID -> "ATPShorten/reconstruct-the-selected-parallel-citation"
]

VerificationTest[
    Module[{goal, axioms, p, q, prune, ground, score},
        goal = h[f[a], f[b], f[c]] == h[g[a], g[b], g[c]];
        axioms = {f[a] == g[a], f[b] == g[b], ForAll[x, f[x] == g[x]]};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        prune = WolframInstitute`THVMLink`ATP`Private`shortPrune;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        q = prune[ground[p, goal, axioms]];
        {score[q], WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            Count[Keys[q[[4, "Proof"]]], {"Axiom", _}]}
    ],
    {{3, 5}, True, 1},
    TestID -> "ATPShorten/share-one-quantified-citation-across-ground-object-rewrites"
]

VerificationTest[
    Module[{goals, axioms, p, q, score},
        goals = {f[a] == g[a], g[b] == f[b]};
        axioms = {f[a] == g[a], f[b] == g[b]};
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ReplacePart[TFindProof[goals, axioms, TimeConstraint -> 2],
            3 -> Append[axioms, ForAll[x, f[x] == g[x]]]];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 2], "unexpected"]
        ];
        {score[p], score[q], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {{2, 6}, {2, 5}, True},
    TestID -> "ATPShorten/reduce-citations-across-opposite-goals-at-the-inference-floor"
]

VerificationTest[
    Module[{pairs, rules, goals, chains, chosen, citations},
        goals = Flatten[Table[{{f[i, i], g[i, i]}, {f[i, j], g[i, j]}},
            {i, 13}, {j, {1 + Mod[i, 13]}}], 2];
        pairs = Join[goals, Table[{f[i, x_], g[i, x_]}, {i, 13}],
            Table[{f[x_, i], g[x_, i]}, {i, 13}]];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        chains = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[
            {{Last[#], {}}}, #, rules]& /@ goals;
        chosen = WolframInstitute`THVMLink`ATP`Private`shortGroundCitations[goals, chains, rules];
        citations = Lookup[Catenate[chosen], "RuleIdx"];
        {Length[Union[citations]], MapThread[ReplaceAll[#1, #2]&, {
            First /@ goals, Lookup[rules[[citations]], "Rule"]}] === Last /@ goals}
    ],
    {13, True},
    TestID -> "ATPShorten/cut-even-cycle-of-ground-citation-choices"
]

VerificationTest[
    Module[{pairs, rules, goals, chains, chosen},
        goals = Flatten[Table[{{f[i, a, b, d], g[i, a, b, d]}, {f[i, a, e, c], g[i, a, e, c]},
            {f[i, d, b, c], g[i, d, b, c]}}, {i, 9}], 1];
        pairs = Join[goals, Flatten[Table[{{f[i, a, x_, y_], g[i, a, x_, y_]},
            {f[i, x_, b, y_], g[i, x_, b, y_]}, {f[i, x_, y_, c], g[i, x_, y_, c]}}, {i, 9}], 1]];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        chains = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[
            {{Last[#], {}}}, #, rules]& /@ goals;
        chosen = WolframInstitute`THVMLink`ATP`Private`shortGroundCitations[goals, chains, rules];
        Length[Union[Lookup[Catenate[#], "RuleIdx"]]]& /@ {chains, chosen}
    ],
    {27, 18},
    TestID -> "ATPShorten/minimize-independent-citation-groups-beyond-the-model-variable-limit"
]

VerificationTest[
    Module[{goals, pairs, rules, chains, chosen},
        goals = Table[If[EvenQ[i], {f[i], g[i]}, {g[i], f[i]}], {i, 30}];
        pairs = Append[goals, {f[x_], g[x_]}];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        chains = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[
            {{Last[#], {}}}, #, rules]& /@ goals;
        chosen = WolframInstitute`THVMLink`ATP`Private`shortGroundCitations[goals, chains, rules];
        Union[Last /@ Lookup[rules[[Lookup[Catenate[chosen], "RuleIdx"]]], "AxiomKey"]]
    ],
    {31},
    TestID -> "ATPShorten/eliminate-dominated-ground-citations-before-model-selection"
]

VerificationTest[
    Module[{goals, axioms, p, q, prune, ground, score},
        goals = {h[f[a]] == h[g[a]], j[g[b]] == j[f[b]]};
        axioms = Append[goals, ForAll[x, f[x] == g[x]]];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        prune = WolframInstitute`THVMLink`ATP`Private`shortPrune;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = TFindProof[goals, axioms, TimeConstraint -> 2];
        q = prune[ground[p, goals, axioms]];
        {score[q], WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            Count[Keys[q[[4, "Proof"]]], {"Axiom", _}]}
    ],
    {{2, 5}, True, 1},
    TestID -> "ATPShorten/replace-whole-equation-citations-with-one-inner-axiom"
]

VerificationTest[
    Module[{goals, p, q, score},
        goals = {h[a] == h[b], j[b] == j[a]};
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ReplacePart[TFindProof[goals, goals, TimeConstraint -> 2], 3 -> Append[goals, a == b]];
        q = TShortenProof[p, TimeConstraint -> 2];
        {score[p], score[q], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {{2, 6}, {2, 5}, True},
    TestID -> "ATPShorten/share-an-inner-ground-axiom-between-distinct-contexts-at-the-floor"
]

VerificationTest[
    Module[{rows, mined, built = False},
        rows = <|{"Axiom", 1} -> <|"Statement" -> HoldForm[a == b]|>,
            {"Axiom", 2} -> <|"Statement" -> HoldForm[b == c]|>|>;
        mined = Block[{WolframInstitute`THVMLink`ATP`Private`shortGroundGraph},
            WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[___] :=
                (built = True; {None, <||>});
            WolframInstitute`THVMLink`ATP`Private`shortMineGround[rows, {{h[a, a], c}}, {}]
        ];
        {mined, built}
    ],
    {<||>, False},
    TestID -> "ATPShorten/skip-mining-graph-with-one-repeated-term"
]

VerificationTest[
    Module[{rows, mined, goal, axioms, p, q},
        goal = h[a, a, a, a] == h[c, c, d, d];
        axioms = {b == a, b == c, d == c};
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        p = WolframInstitute`THVMLink`ATP`Private`shortGround[p, goal, axioms];
        rows = Association[p[[4, "Proof"]]];
        mined = WolframInstitute`THVMLink`ATP`Private`shortMineGround[rows, {List @@ goal}, {}];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, goal, axioms, True];
        {Length[mined], First[WolframInstitute`THVMLink`ATP`Private`shortScore[q]],
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {2, 6, True},
    TestID -> "ATPShorten/share-common-prefix-of-mined-lemmas"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[a, a, b, b] == h[e, e, d, d];
        axioms = {a == b, b == c, c == d, d == e};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {12, 7, True},
    TestID -> "ATPShorten/build-a-longer-lemma-around-a-mined-interior-equation"
]

VerificationTest[
    Module[{p, q, goal, axioms, bound},
        goal = h[a, a, b, b] == h[e, e, d, d];
        axioms = {a == b, b == c, c == d, d == e};
        bound = WolframInstitute`THVMLink`ATP`Private`shortObjectBound;
        p = TFindProof[goal, axioms, TimeConstraint -> 2];
        q = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            WolframInstitute`THVMLink`ATP`Private`atpProveBundle[___] := Throw["reproved", "unexpected"];
            Catch[TShortenProof[p, TimeConstraint -> 3], "unexpected"]
        ];
        {bound[goal, axioms], bound[h[a, a, b, b, e] == h[e, e, d, d, z], Append[axioms, e == z]],
            MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
                WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {7, 12}}
    ],
    {{7, 12}, {8, 14}, True},
    TestID -> "ATPShorten/certify-nested-lemma-reuse-with-independent-adjacent-edges"
]

VerificationTest[
    Module[{p, q, goal, axioms, ground, score},
        goal = h[f[a], f[a], f[a]] == h[g[d], g[d], g[d]];
        axioms = {b == a, g[c] == f[b], d == c};
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, axioms, TimeConstraint -> 2], goal, axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], First[score[q]], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {9, 5, True, True},
    TestID -> "ATPShorten/derive-shared-lemma-by-rewriting-both-sides"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, steps, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, b = a", "cnf(t1, axiom, g(c) = f(b)",
            "cnf(t2, axiom, d = c", "cnf(goal_0, negated_conjecture, h(f(a),f(a)) != h(g(d),g(d))"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, h(",
            {"f(b),f(a)", "g(c),f(a)", "g(d),f(a)", "g(d),f(b)", "g(d),g(c)",
                "g(d),g(d)"}[[i]],
            ") != h(g(d),g(d)), inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t",
            ToString[Mod[i - 1, 3]], "])).\n"], {i, 6}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_6])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]], TimeConstraint -> 0];
        again = TShortenProof[File[path["out"]], File[path["replayed"]], TimeConstraint -> 0];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], again["After"]}
    ],
    {6, 4, 4},
    TestID -> "ATPShorten/mine-nested-rewrites-in-file-proof"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, steps, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, b = a", "cnf(t1, axiom, g(c) = f(b)",
            "cnf(t2, axiom, d = c", "cnf(goal_0, negated_conjecture, h(f(a),f(a)) != h(g(d),g(d))"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, h(",
            {"f(b),f(a)", "g(c),f(a)", "g(d),f(a)", "g(d),f(b)", "g(d),g(c)",
                "g(d),g(d)"}[[i]],
            ") != h(g(d),g(d)), inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t",
            ToString[Mod[i - 1, 3]], "])).\n"], {i, 6}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_6])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]]];
        again = TShortenProof[File[path["out"]], File[path["replayed"]]];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], again["After"]}
    ],
    {6, 3, 3},
    TestID -> "ATPShorten/mine-nested-rewrites-in-file-proof-by-prover"
]

VerificationTest[
    Module[{equations, targets, paths},
        equations = Join[Table[{u[i], v[i]}, {i, 40}], {{a, b}, {b, c}}];
        targets = Join[Table[{h[u[i], u[i], u[i]], z}, {i, 40}], {{h[a, a], h[c, c]}}];
        paths = WolframInstitute`THVMLink`ATP`Private`shortSharedPaths[equations,
            WolframInstitute`THVMLink`ATP`Private`shortRepeated[targets, {}]];
        Length[paths] === 1 && MemberQ[{{a, b, c}, {c, b, a}}, First[paths]]
    ],
    True,
    TestID -> "ATPShorten/skip-isolated-repeated-terms-before-path-budget"
]

VerificationTest[
    Module[{p, q, goal, original, axioms, ground, score},
        goal = h[a, a, a] == h[c, c, c];
        original = {a == d, d == e, e == c};
        axioms = Join[original, {a == b, b == c}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[p, 3 -> axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], score[q], q[[3]] === axioms,
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {9, {4, 7}, True, True},
    TestID -> "ATPShorten/mine-a-shorter-path-from-unused-axioms"
]

VerificationTest[
    Module[{p, q, goal, original, axioms, ground, score},
        goal = h[f[a], f[b]] == h[k[a], k[b]];
        original = {f[a] == u, u == v, v == k[a], f[b] == w, w == z, z == k[b]};
        axioms = Join[original, {ForAll[x, f[x] == g[x]], ForAll[y, g[y] == k[y]]}];
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original];
        p = ReplacePart[p, 3 -> axioms];
        q = ground[p, goal, axioms, True];
        {First[score[p]], MatchQ[q, _ProofObject] && First[score[q]] === 3 &&
            q[[2]] === goal && q[[3]] === axioms &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {6, True},
    TestID -> "ATPShorten/use-quantified-premises-missing-from-ground-dataset"
]

VerificationTest[
    Module[{rows, pairs, extra},
        rows = <|{"Hypothesis", 1} -> <|"Statement" -> HoldForm[f[a] == k[a]]|>|>;
        pairs = {{f[a_], g[a_]}, {g[x_], k[x_]}};
        extra = WolframInstitute`THVMLink`ATP`Private`shortUnusedRows[rows, pairs, {x}];
        Lookup[Values[extra], "Statement"]
    ],
    {HoldForm[g[x] == k[x]]},
    TestID -> "ATPShorten/leave-fixed-goal-letters-out-of-variable-extension"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[{a == c, d == f}, {a == b, b == c, d == e, e == f},
            TimeConstraint -> 2];
        axioms = Append[p[[3]], d == f];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], {d == f}];
        MatchQ[q, _ProofObject] && q[[2]] === p[[2]] && q[[3]] === axioms &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {3, 8} &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q]
    ],
    True,
    TestID -> "ATPShorten/preserve-unreachable-first-conjunct"
]

VerificationTest[
    Module[{p, q, axioms, result},
        p = TFindProof[ForAll[y, f[f[y]] == y], {ForAll[x, f[x] == x]},
            TimeConstraint -> 2];
        axioms = Append[p[[3]], ForAll[x, f[f[x]] == x]];
        p = ReplacePart[p, {2 -> ForAll[y, f[f[y]] == y], 3 -> axioms,
            {4, "Variables"} -> Union[p[[4, "Variables"]], {y}]}];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        result = TShortenProof[p, TimeConstraint -> 2];
        WolframInstitute`THVMLink`ATP`Private`shortValid[p] && MatchQ[q, _ProofObject] &&
            WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {1, 3} &&
            result[[2]] === p[[2]] && result[[3]] === axioms &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[result] === {1, 3}
    ],
    True,
    TestID -> "ATPShorten/reuse-verified-universal-hypothesis"
]

VerificationTest[
    Module[{p, q, rows},
        p = TFindProof[g[a] == f[f[a, b], c],
            {g[a] == a, ForAll[{x, y}, f[x, y] == x]}, TimeConstraint -> 2];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], p[[3]]];
        If[ ! MatchQ[q, _ProofObject], Return[False]];
        rows = Values[Association[q[[4, "Proof"]]]];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            Sort[DeleteMissing[Lookup[Lookup[rows, "Proof"], "Side"]]]}
    ],
    {True, {1, 2, 2}},
    TestID -> "ATPShorten/close-erasing-ground-rules-from-both-sides"
]

VerificationTest[
    Module[{p, q, axioms},
        p = TFindProof[a == b, {a == u, u == v, v == b}, TimeConstraint -> 2];
        axioms = Join[p[[3]], {ForAll[x, h[x] == a], ForAll[x, h[x] == b], h[c] == d}];
        p = ReplacePart[p, 3 -> axioms];
        q = WolframInstitute`THVMLink`ATP`Private`shortGround[p, p[[2]], axioms];
        MatchQ[q, _ProofObject] && WolframInstitute`THVMLink`ATP`Private`shortValid[q] &&
            WolframInstitute`THVMLink`ATP`Private`shortScore[q] === {3, 7}
    ],
    True,
    TestID -> "ATPShorten/avoid-reverse-erasure-without-witness"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, result, again, output, expanded = False},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(two,axiom,g(X) = h(X)).\n",
            "cnf(goal,negated_conjecture,f(a) != h(a)).\n"], "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["proof"]]];
        again = Block[{WolframInstitute`THVMLink`ATP`Private`shortFilePaths},
            WolframInstitute`THVMLink`ATP`Private`shortFilePaths[___] := (expanded = True; {{}, <||>});
            TShortenProof[File[path["proof"]], File[path["checked"]]]
        ];
        output = If[FileExistsQ[path["checked"]], Import[path["checked"], "Text"], ""];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], again["After"], StringCount[output, ", axiom, "],
            ! StringContainsQ[output, "inference(orient,"], expanded}
    ],
    {2, 2, 2, True, False},
    TestID -> "ATPShorten/multiple-unit-axioms"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, prove, text, result, bad},
        path[name_] := FileNameJoin[{dir, name}];
        prove[name_, ax_] := (
            Export[path[name], "cnf(one,axiom,f(X) = g(X)).\n" <> ax <>
                "cnf(goal,negated_conjecture,f(a) != h(a)).\n", "Text"];
            WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[path[name], "bare", 5]
        );
        text = prove["in.p", "cnf(two,axiom,g(X) = h(X)).\n"];
        Export[path["src"], StringReplace[text, {"t0" -> "t80", "t1" -> "t81"}], "Text"];
        Export[path["hint"], text, "Text"];
        Export[path["other"], prove["other.p", "cnf(two,axiom,f(X) = h(X)).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]],
            "Hints" -> {File[path["hint"]]}];
        bad = TShortenProof[File[path["src"]], File[path["bad"]],
            "Hints" -> {File[path["other"]]}];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], MatchQ[bad, Failure["DifferentAxiom", _]]}
    ],
    {2, True},
    TestID -> "ATPShorten/remap-axiom-labels-reject-extra-premise"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, result, again},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(two,axiom,g(X) = h(X)).\n",
            "cnf(three,axiom,f(a) = h(a)).\n",
            "cnf(goal,negated_conjecture,f(a) != h(a)).\n"], "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], "StateLimit" -> 1];
        again = TShortenProof[File[path["out"]], File[path["replayed"]]];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], again["After"]}
    ],
    {1, 1},
    TestID -> "ATPShorten/use-axiom-missing-from-first-certificate"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, problem, premises, result},
        path[name_] := FileNameJoin[{dir, name}];
        problem = StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(two,axiom,g(X) = h(X)).\n",
            "  cnf(three,axiom, ( f(a) = h(a) ) ).\n",
            "cnf(goal,negated_conjecture,f(a) != h(a)).\n"];
        premises = WolframInstitute`THVMLink`ATP`Private`shortPremises[
            problem <> "cnf(many,axiom,(a=b | c=d)).\ncnf(neg,axiom,(a!=b)).\n",
            "in.p", <|"Axioms" -> <||>|>];
        Export[path["in.p"], problem, "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], "StateLimit" -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {Length[premises], result["After"]}
    ],
    {3, 1},
    TestID -> "ATPShorten/use-parenthesized-unit-premises-only"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, problem, premises, result},
        path[name_] := FileNameJoin[{dir, name}];
        problem = StringJoin[
            "cnf(one,axiom,f(X) = g(X)). cnf(two,axiom,g(X) = h(X)).\n",
            "/* inference(rw) % ignored\ncnf(hidden,axiom,a = z). */\n",
            "% This isn't inference(rw). cnf(fake,axiom,a = b). cnf(also_fake,axiom,a = c).\n",
            "cnf(three,axiom,f(a) = h(a)). cnf(goal,negated_conjecture,f(a) != h(a)).\n"];
        premises = WolframInstitute`THVMLink`ATP`Private`shortPremises[
            problem, "in.p", <|"Axioms" -> <||>|>];
        Export[path["in.p"], problem, "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], "StateLimit" -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {Length[premises], result["After"]}
    ],
    {3, 1},
    TestID -> "ATPShorten/read-adjacent-axioms-without-commented-records"
]

VerificationTest[
    Module[{term, check, axioms},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        check = WolframInstitute`THVMLink`ATP`Private`shortDirect;
        axioms = <|0 -> (term /@ {"f(X,X)", "g(X,Y)"})|>;
        check[term /@ #, axioms]& /@ {
            {"h(g(a,b),c)", "h(f(a,a),c)"},
            {"h(g(a,b),c)", "h(f(a,b),c)"},
            {"h(g(a,b),c)", "h(f(a,a),d)"},
            {"h(g(a,b),c)", "h(f(b,b),c)"}
        }
    ],
    {0, None, None, None},
    TestID -> "ATPShorten/direct-pair-match-in-context"
]

VerificationTest[
    Module[{term, goal, axioms, join},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|0 -> (term /@ {"f(X,Y)", "g(X)"}), 1 -> (term /@ {"f(X,Y)", "h(Y)"})|>;
        join = WolframInstitute`THVMLink`ATP`Private`shortBridge[goal, axioms, 4, 20];
        join === {{{term["f(a,b)"], term["h(b)"]}, 0}, {{term["f(a,b)"], term["f(a,b)"]}, 1}}
    ],
    True,
    TestID -> "ATPShorten/unify-independent-erased-arguments"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(a)", "c"}), 2 -> (term /@ {"g(X)", "c"}),
            3 -> (term /@ {"g(X)", "f(X,Y)"}), 4 -> (term /@ {"h(Y)", "f(X,Y)"})|>;
        {bridge[goal, axioms, 4, 2], Last /@ bridge[goal, axioms, 4, 3]}
    ],
    {None, {3, 4}},
    TestID -> "ATPShorten/charge-symbolic-states-once-per-term"
]

VerificationTest[
    Module[{term, goal, axioms, join, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["u" <> ToString[#]]}&, Range[40]];
        axioms[41] = term /@ {"f(X,Y)", "g(X)"};
        axioms[42] = term /@ {"f(X,Y)", "h(Y)"};
        join = bridge[goal, axioms, 4, 50];
        {Last /@ join, bridge[goal, axioms, 4, 10]}
    ],
    {{41, 42}, None},
    TestID -> "ATPShorten/index-symbolic-joins-past-unrelated-roots"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(l" <> ToString[#] <> ",X)"]}&,
            Range[33]];
        Do[axioms[i + 33] = {Last[goal], term["f(r" <> ToString[i] <> ",Y)"]}, {i, 33}];
        axioms[67] = {Last[goal], term["f(l33,b)"]};
        Table[
            (Last /@ bridge[#, rules, 4, 40])& /@ {goal, Reverse[goal]},
            {rules, {axioms, axioms /. WolframInstitute`THVMLink`ATP`Private`shortNode[
                "f", args__] :> WolframInstitute`THVMLink`ATP`Private`shortNode[
                    "f", term["k"], args]}}
        ]
    ],
    ConstantArray[{{33, 67}, {67, 33}}, 2],
    TestID -> "ATPShorten/index-symbolic-joins-under-a-common-head"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <||>;
        Do[
            axioms[i] = {First[goal], term["f(k,d,l" <> ToString[i] <> ",X)"]};
            axioms[i + 33] = {Last[goal], term["f(k,e,r" <> ToString[i] <> ",Y)"]};
            axioms[i + 66] = {Last[goal], term["f(m,d,s" <> ToString[i] <> ",Y)"]},
            {i, 33}
        ];
        axioms[100] = {Last[goal], term["f(k,d,l33,b)"]};
        (Last /@ bridge[#, axioms, 4, 80])& /@ {goal, Reverse[goal]}
    ],
    {{33, 100}, {100, 33}},
    TestID -> "ATPShorten/intersect-independent-symbolic-argument-filters"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, last},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <||>;
        Do[
            axioms[i] = {First[goal], term["f(k,f(X,l" <> ToString[i] <> "))"]};
            axioms[i + 33] = {Last[goal], term["f(k,f(Y,r" <> ToString[i] <> "))"]},
            {i, 33}
        ];
        Table[
            axioms[67] = {Last[goal], term[last]};
            (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]},
            {last, {"f(k,f(b,l33))", "f(k,Y)"}}
        ]
    ],
    {{{33, 67}, {67, 33}}, {{1, 67}, {67, 1}}},
    TestID -> "ATPShorten/discriminate-nested-symbols-and-keep-variable-ancestors"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, middle},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        Table[
            middle[name_, var_] := term["f(k,d," <> wrap[name] <> "," <> var <> ")"];
            axioms = AssociationMap[{First[goal], middle["l" <> ToString[#], "X"]}&, Range[33]];
            Do[axioms[i + 33] = {Last[goal], middle["r" <> ToString[i], "Y"]}, {i, 33}];
            axioms[67] = {Last[goal], middle["l33", "b"]};
            (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]},
            {wrap, {Identity, "q(p(" <> # <> "))"&}}
        ]
    ],
    ConstantArray[{{33, 67}, {67, 33}}, 2],
    TestID -> "ATPShorten/index-deep-arguments-after-the-second"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(a)", "k(c)"}), 2 -> (term /@ {"h(b)", "X"})|>;
        (Last /@ bridge[#, axioms, 1, 20])& /@ {goal, Reverse[goal]}
    ],
    {{1, 2}, {2, 1}},
    TestID -> "ATPShorten/retain-variable-root-in-both-directions"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ")"]}&,
            Range[33]];
        Do[axioms[i + 33] = {Last[goal], term["f(r" <> ToString[i] <> ",d,Y)"]}, {i, 33}];
        axioms[67] = {First[goal], term["k(a,X)"]};
        axioms[68] = {Last[goal], term["k(Y,b)"]};
        (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]}
    ],
    {{67, 68}, {68, 67}},
    TestID -> "ATPShorten/try-small-symbolic-groups-before-exhausting-join-budget"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ",Z)"]}&,
            Range[33]];
        Do[axioms[i + 33] = {Last[goal], term["f(r" <> ToString[i] <> ",d,Y,b)"]}, {i, 33}];
        axioms[67] = {Last[goal], term["f(a,a,l33,Y)"]};
        (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]}
    ],
    {{33, 67}, {67, 33}},
    TestID -> "ATPShorten/filter-shared-variable-conflicts-in-either-direction"
]

VerificationTest[
    Module[{node, var, filter, a, b, x, y, edits, other, pair},
        node = WolframInstitute`THVMLink`ATP`Private`proofCheckNode;
        var = WolframInstitute`THVMLink`ATP`Private`proofCheckVariable;
        filter = WolframInstitute`THVMLink`ATP`Private`shortSharedFilter;
        {a, b} = node[#, {}]& /@ {"a", "b"};
        {x, y} = var["left", #]& /@ {1, 2};
        pair[u_, v_] := node["f", {node["g", {u}], v}];
        edits = {{pair[a, b], 1}, {pair[a, a], 2}, {pair[x, b], 3}, {node["f", {x, b}], 4}};
        other = {{pair[x, x], 5}, {pair[y, y], 6}};
        {Last /@ filter[edits, other], filter[edits, Append[other, {pair[x, y], 7}]] === edits}
    ],
    {{2, 3, 4}, True},
    TestID -> "ATPShorten/retain-variable-ancestors-and-optional-equalities"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, pairs, lines, result, text},
        path[name_] := FileNameJoin[{dir, name}];
        pairs = {"g(a) = u", "u = v", "v = h(b)", "f(X,Y) = g(X)", "f(X,Y) = h(Y)"};
        lines = MapIndexed["cnf(t" <> ToString[First[#2]] <> ", axiom, " <> #1&, pairs];
        AppendTo[lines, "cnf(goal_0, negated_conjecture, g(a) != h(b)"];
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        text = StringJoin[(# <> ", file('in.p')).\n")& /@ lines,
            "cnf(g0_0, plain, u != h(b), inference(rw, [status(thm)], [goal_0, t1])).\n",
            "cnf(g0_1, plain, v != h(b), inference(rw, [status(thm)], [g0_0, t2])).\n",
            "cnf(g0_2, plain, h(b) != h(b), inference(rw, [status(thm)], [g0_1, t3])).\n",
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_2])).\n"];
        Export[path["src"], text, "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]], "SearchDepth" -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"]}
    ],
    {3, 2},
    TestID -> "ATPShorten/replay-unseen-unified-intermediate"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|0 -> (term /@ {"f(X,Y,Y)", "g(X)"}),
            1 -> (term /@ {"f(X,Y,k(Y))", "h(Y)"})|>;
        {bridge[goal, axioms, 4, 20], bridge[goal, axioms, 4, 1]}
    ],
    {None, None},
    TestID -> "ATPShorten/reject-conflicting-symbolic-bridge"
]

shortenTraceFixture[terms_, extra_, depth_:1, rules_:Automatic, opts___Rule] := Module[{
    dir = CreateDirectory[], path, pairs, lines, steps, result, goal = Last[terms], n = Length[terms] - 1
},
    path[name_] := FileNameJoin[{dir, name}];
    WithCleanup[
        pairs = Join[If[rules === Automatic,
            StringRiffle[#, " = "]& /@ Partition[terms, 2, 1], rules], extra];
        lines = MapIndexed["cnf(t" <> ToString[First[#2]] <> ", axiom, " <> #1&, pairs];
        AppendTo[lines, "cnf(goal_0, negated_conjecture, " <> First[terms] <> " != " <> goal];
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, ",
            terms[[i + 1]], " != ", goal, ", inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t", ToString[i], "])).\n"],
            {i, n}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_", ToString[n], "])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]], "SearchDepth" -> depth, opts];
        {result["Before"], result["After"]},
        DeleteDirectory[dir, DeleteContents -> True]
    ]
]

VerificationTest[
    shortenTraceFixture[{"a", "b", "c", "d", "e", "f"}, {"b = e"}],
    {5, 3},
    TestID -> "ATPShorten/shortcut-between-interior-proof-terms"
]

VerificationTest[
    shortenTraceFixture[{"g(a)", "u", "v", "h(b)"}, Join[
        Table["g(a) = f(k,d,q(p(l" <> ToString[i] <> ")),X)", {i, 33}],
        Table["h(b) = f(k,d,q(p(r" <> ToString[i] <> ")),Y)", {i, 33}],
        {"h(b) = f(k,d,q(p(l33)),b)"}
    ], 1, Automatic, TimeConstraint -> 0, MaxIterations -> 1],
    {3, 2},
    TestID -> "ATPShorten/replay-deep-symbolic-join-without-native-reproof"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g", "h", "i"},
            {"b = u(k)", "u(X) = v(X)", "v(X) = w(X)", "w(k) = h"},
            1, Automatic, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{8, 8}, {8, 6}},
    TestID -> "ATPShorten/reprove-interior-window-using-unused-axioms"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"f(k,a)", "f(k,b)", "f(k,c)", "f(k,d)", "f(k,e)", "f(k,j)",
            "f(k,g)", "f(k,h)", "f(k,i)"},
            {"k = z", "b = u(p)", "u(X) = v(X)", "v(X) = w(X)", "w(p) = h"}, 1,
            {"a = b", "b = c", "c = d", "d = e", "e = j", "j = g", "g = h", "h = i"},
            "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{8, 8}, {8, 6}},
    TestID -> "ATPShorten/ignore-unchanged-sibling-matches-in-native-window-selection"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g", "h", "i"},
            {"a = q", "i = r", "b = u(k)", "u(X) = v(X)", "v(X) = w(X)", "w(k) = h"},
            1, Automatic, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{8, 8}, {8, 6}},
    TestID -> "ATPShorten/prefer-connected-unused-rule-heads-in-native-window-selection"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g", "h", "i"},
            {"b = u(c)", "u(X) = v(X)", "v(X) = w(X)", "w(d) = h"},
            1, Automatic, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{8, 8}, {8, 7}},
    TestID -> "ATPShorten/reprove-a-window-using-a-cited-equation-between-nested-arguments"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g", "h", "i", "j"},
            {"b = u(c)", "u(X) = v(X)", "v(X) = w(X)", "w(e) = i"},
            1, Automatic, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{9, 9}, {9, 8}},
    TestID -> "ATPShorten/reprove-a-window-through-a-cited-chain-between-arguments"
]

VerificationTest[
    Module[{window, term, rules, unused},
        window = WolframInstitute`THVMLink`ATP`Private`shortWindowPremises;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        rules = Map[term /@ #&, <|1 -> {"a", "b"}, 2 -> {"c", "b"}, 3 -> {"c", "d"},
            4 -> {"d", "e"}, 5 -> {"b", "z"}, 6 -> {"z", "r"}|>];
        unused = <|7 -> (term /@ {"f(a,d)", "g(e)"})|>;
        Sort[Keys[window[unused, rules]]]
    ],
    {1, 2, 3, 4, 7},
    TestID -> "ATPShorten/exclude-side-branches-from-native-window-arguments"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "p(k)", "q(k)", "r(k)", "f", "g", "h", "i", "j"},
            {"b = u(p(k))", "u(X) = v(X)", "v(X) = w(X)", "w(r(k)) = i"}, 1,
            {"a = b", "b = p(k)", "p(X) = q(X)", "q(Y) = r(Y)", "r(k) = f",
                "f = g", "g = h", "h = i", "i = j"},
            "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{9, 9}, {9, 8}},
    TestID -> "ATPShorten/reprove-a-window-through-quantified-cited-argument-rules"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g", "h"},
            {"a = u(c)", "u(X) = v(X)", "v(X) = w(X)", "w(e) = h"},
            1, Automatic, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{7, 7}, {7, 6}},
    TestID -> "ATPShorten/retry-the-whole-goal-with-a-cited-argument-chain"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "f(d)", "f(e)", "j", "g", "h"},
            {"a = u(c)", "u(X) = v(X)", "v(X) = w(X)", "w(f(e)) = h"}, 1,
            {"a = b", "b = c", "c = f(d)", "d = e", "f(e) = j", "j = g", "g = h"},
            "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{7, 7}, {7, 6}},
    TestID -> "ATPShorten/select-an-interior-rewrite-for-native-argument-reproof"
]

VerificationTest[
    Module[{window, term, rules, unused},
        window = WolframInstitute`THVMLink`ATP`Private`shortWindowPremises;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        rules = Map[term /@ #&, <|1 -> {"c", "f(d)"}, 2 -> {"d", "e"}, 3 -> {"j", "e"},
            4 -> {"d", "r"}, 5 -> {"z", "r"}|>];
        unused = <|6 -> (term /@ {"u(c)", "v(f(j))"})|>;
        Sort[Keys[window[unused, rules]]]
    ],
    {1, 2, 3, 6},
    TestID -> "ATPShorten/select-a-two-sided-interior-meeting-without-the-middle-term"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortFileHints},
        WolframInstitute`THVMLink`ATP`Private`shortFileHints[___] := {};
        shortenTraceFixture[{"a", "b", "c", "f(d)", "k", "d", "e", "j", "g", "h"},
            {"a = u(c)", "u(X) = v(X)", "v(X) = w(X)", "w(f(j)) = h"}, 1,
            {"a = b", "b = c", "c = f(d)", "f(d) = k", "k = d", "d = e", "e = j",
                "j = g", "g = h"}, "StateLimit" -> 1, TimeConstraint -> #]& /@ {0, 3}
    ],
    {{9, 9}, {9, 7}},
    TestID -> "ATPShorten/replay-a-native-argument-chain-through-an-absent-middle-term"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, terms, pairs, lines, steps, result, text, disabled,
        problem, checked},
        path[name_] := FileNameJoin[{dir, name}];
        terms = {"a", "b", "c", "d", "e", "f", "g"};
        pairs = Join[{"a = u(a)", "u(X) = v(X)", "v(X) = w(X)", "w(a) = g"},
            StringRiffle[#, " = "]& /@
            Partition[terms, 2, 1]];
        lines = MapIndexed["cnf(t" <> ToString[First[#2]] <> ", axiom, " <> #1&, pairs];
        AppendTo[lines, "cnf(goal_0, negated_conjecture, a != g"];
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        steps = Table[StringJoin["cnf(g0_", ToString[i], ", plain, ", terms[[i + 1]],
            " != g, inference(rw, [status(thm)], [",
            If[i === 1, "goal_0", "g0_" <> ToString[i - 1]], ", t", ToString[i + 4], "])).\n"],
            {i, 6}];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ lines, steps,
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_6])).\n"], "Text"];
        disabled = TShortenProof[File[path["src"]], File[path["off"]], "StateLimit" -> 1,
            TimeConstraint -> 0];
        result = TShortenProof[File[path["src"]], File[path["out"]], "StateLimit" -> 1,
            TimeConstraint -> 3];
        text = Import[path["out"], "Text"];
        problem = TShortenProof[File[path["in.p"]], File[path["native"]], "StateLimit" -> 1,
            TimeConstraint -> 3];
        checked = Import[path["native"], "Text"];
        With[{files = Sort[FileNameTake /@ FileNames["*", dir]]},
            DeleteDirectory[dir, DeleteContents -> True];
            {disabled["After"], result["After"], StringCount[text, "file('in.p')"],
                problem["After"], StringContainsQ[checked, "file('./in.p'"], files}
        ]
    ],
    {6, 4, 11, 4, True, {"in.p", "native", "off", "out", "src"}},
    TestID -> "ATPShorten/reprove-checked-trace-without-importing-temporary-citations"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, result, text},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,a=x).\ncnf(two,axiom,x=y).\ncnf(three,axiom,y=g).\n",
            "cnf(four,axiom,a=b).\ncnf(five,axiom,b=c).\ncnf(six,axiom,c=d).\n",
            "cnf(seven,axiom,d=e).\ncnf(eight,axiom,e=f).\ncnf(nine,axiom,f=g).\n",
            "cnf(goal,negated_conjecture,a!=g).\n"], "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], "StateLimit" -> 1,
            TimeConstraint -> 0];
        text = Import[path["out"], "Text"];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], StringContainsQ[text, "x = y" | "y = x"]}
    ],
    {3, True},
    TestID -> "ATPShorten/use-ground-input-edges-without-generating-states"
]

VerificationTest[
    Module[{term, path, axioms, goal},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        path = WolframInstitute`THVMLink`ATP`Private`shortRootPath;
        goal = term /@ {"a", "z"};
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"z", "b"},
            2 -> {"a", "c"}, 3 -> {"c", "z"}, 4 -> {"a", "a"}|>];
        {Last /@ path[goal, axioms, {0, 1}], Last /@ path[Reverse[goal], axioms, {2, 3}],
            path[goal, Append[axioms, 5 -> (term /@ {"a", "X"})], {}],
            path[goal, Append[axioms, 5 -> (term /@ {"a", "f(b)"})], {}]}
    ],
    {{2, 3}, {1, 0}, None, None},
    TestID -> "ATPShorten/constant-shortest-path-prefers-existing-citations"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortRadius,
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortRadius[___] := Throw["expanded", "unexpected"];
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g"},
            {"a = x", "x = y", "y = g"}], "unexpected"]
    ],
    {6, 3},
    TestID -> "ATPShorten/finish-constant-certificate-at-exact-distance"
]

VerificationTest[
    Module[{term, root},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        root[term /@ {"f(a)", "f(e)"}, Map[term /@ #&, AssociationThread[Range[Length[#]], #]]]& /@
            {{{"f(a)", "g(a)"}, {"g(a)", "f(e)"}}, {{"a", "e"}, {"f(e)", "k"}},
                {{"f(a)", "g(b)"}, {"b", "c"}}, {{"f(X)", "f(e)"}}}
    ],
    {True, False, False, False},
    TestID -> "ATPShorten/exclude-nested-or-symbolic-rewrites-from-root-bound"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a)", "f(b)", "f(c)", "f(d)", "f(e)"},
            {"f(a) = f(x)", "f(x) = f(e)"}], "unexpected"]
    ],
    {4, 2},
    TestID -> "ATPShorten/finish-ground-root-certificate-at-exact-distance"
]

VerificationTest[
    Module[{term, path, goal, axioms, route},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        path = WolframInstitute`THVMLink`ATP`Private`shortRootPath;
        goal = term /@ {"f(k,g(a))", "f(k,g(e))"};
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"b", "e"}, 2 -> {"k", "z"}|>];
        route = path[goal, axioms, {}];
        {First /@ route, Last /@ route,
            path[goal, Append[axioms, 3 -> (term /@ {"f(z,g(a))", "f(z,g(e))"})], {}],
            path[term /@ {"f(a,b,a)", "f(e,e,b)"},
                Append[axioms, 3 -> (term /@ {"a", "e"})], {}]}
    ],
    With[{term = WolframInstitute`THVMLink`ATP`Private`shortTerm},
        {{term /@ {"f(k,g(b))", "f(k,g(e))"}, term /@ {"f(k,g(e))", "f(k,g(e))"}},
            {0, 1}, None, None}],
    TestID -> "ATPShorten/lift-exact-path-through-fixed-function-context"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"g(a)", "g(b)", "g(c)", "g(d)", "g(e)", "g(f)"},
            {"a = x", "x = y", "y = f"}, 1, {"a = b", "b = c", "c = d", "d = e", "e = f"},
            "StateLimit" -> 1], "unexpected"]
    ],
    {5, 3},
    TestID -> "ATPShorten/replay-exact-path-through-fixed-function-context"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a,g(x))", "f(b,g(x))", "f(c,g(x))", "f(d,g(x))",
            "f(d,g(y))", "f(d,g(z))", "f(d,g(w))"}, {"a = d", "x = t", "t = w"},
            1, {"a = b", "b = c", "c = d", "x = y", "y = z", "z = w"},
            "StateLimit" -> 1], "unexpected"]
    ],
    {6, 3},
    TestID -> "ATPShorten/combine-independent-exact-argument-paths"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(f(a))", "g(f(a))", "j(f(a))", "k(f(a))",
            "k(g(a))", "k(j(a))", "k(k(a))"}, {}, 1,
            {"g(Y) = f(Y)", "g(X) = j(X)", "j(A) = k(A)",
                "f(X) = g(X)", "j(Z) = g(Z)", "k(B) = j(B)"}, "StateLimit" -> 1], "unexpected"]
    ],
    {6, 4},
    TestID -> "ATPShorten/derive-one-head-path-for-repeated-nested-rewrites"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(f(a,b),c)", "g(f(a,b),c)", "j(f(a,b),c)", "k(f(a,b),c)",
            "k(g(a,b),c)", "k(j(a,b),c)", "k(k(a,b),c)", "k(k(a,b),d)"}, {}, 1,
            {"g(Y,X) = f(Y,X)", "g(X,Y) = j(X,Y)", "j(A,B) = k(A,B)", "f(U,V) = g(U,V)",
                "j(Z,X) = g(Z,X)", "k(B,A) = j(B,A)", "c = d"}, "StateLimit" -> 1], "unexpected"]
    ],
    {7, 5},
    TestID -> "ATPShorten/reuse-binary-head-path-alongside-a-constant-rewrite"
]

VerificationTest[
    Module[{root, term, goal},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"f(a,b)", "g(a,b)"};
        root[goal, <|0 -> (term /@ #)|>]& /@ {{"f(X,Y)", "g(X,Y)"}, {"f(X,Y)", "g(Y,X)"},
            {"f(X,X)", "g(X,X)"}, {"f(X,Y)", "g(X)"}, {"f(X,a)", "g(X,a)"}}
    ],
    {True, False, False, False, False},
    TestID -> "ATPShorten/require-distinct-unchanged-arguments-for-head-path"
]

VerificationTest[
    Module[{root, term, goal, axioms},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"f(a,b)", "h(b,a)"};
        axioms = Map[term /@ #&, <|0 -> {"f(X,Y)", "g(Y,X)"}, 1 -> {"h(U,V)", "g(U,V)"}|>];
        {root[goal, axioms], root[goal, Append[axioms, 2 -> (term /@ {"f(X,Y)", "h(Y,X)"})]],
            root[goal, Append[axioms, 2 -> (term /@ {"f(X,Y)", "h(X,Y)"})]]}
    ],
    {True, True, False},
    TestID -> "ATPShorten/check-argument-transport-around-symbol-cycles"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(f(a,b),c)", "g(c,f(a,b))", "j(c,f(a,b))", "k(c,f(a,b))",
            "k(c,g(b,a))", "k(c,j(b,a))", "k(c,k(b,a))"}, {}, 1,
            {"g(Y,X) = f(X,Y)", "g(X,Y) = j(X,Y)", "j(A,B) = k(A,B)", "f(U,V) = g(V,U)",
                "j(Z,X) = g(Z,X)", "k(B,A) = j(B,A)"}, "StateLimit" -> 1], "unexpected"]
    ],
    {6, 4},
    TestID -> "ATPShorten/replay-shared-path-through-permuted-nested-arguments"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(f(a,b,c),d,e)", "g(d,e,f(a,b,c))", "k(d,e,f(a,b,c))",
            "k(d,e,g(b,c,a))", "k(d,e,k(b,c,a))"}, {}, 1,
            {"f(X,Y,Z) = g(Y,Z,X)", "k(A,B,C) = g(A,B,C)",
                "g(V,W,U) = f(U,V,W)", "g(X,Y,Z) = k(X,Y,Z)"},
            "StateLimit" -> 1], "unexpected"]
    ],
    {4, 3},
    TestID -> "ATPShorten/restore-a-non-self-inverse-argument-permutation"
]

VerificationTest[
    Module[{root, term, goal, axioms},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"a", "e"};
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"b", "e"},
            2 -> {"p(q(X))", "r(X)"}|>];
        {root[goal, axioms], root[goal, Append[axioms, 3 -> (term /@ {"b", "p(q(k))"})]],
            root[goal, Append[axioms, 3 -> (term /@ {"X", "r(X)"})]]}
    ],
    {True, False, False},
    TestID -> "ATPShorten/ignore-only-disconnected-rule-symbols-for-exact-distance"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortRadius},
        WolframInstitute`THVMLink`ATP`Private`shortRadius[___] := Throw["expanded", "unexpected"];
        Catch[shortenTraceFixture[{"a", "b", "c", "d", "e", "f"},
            {"p(q(X)) = r(X)", "a = x", "x = y", "y = f"}], "unexpected"]
    ],
    {5, 3},
    TestID -> "ATPShorten/replay-exact-path-with-disconnected-quantified-premises"
]

VerificationTest[
    Module[{root, term, goal, axioms},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"a", "e"};
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"b", "e"},
            2 -> {"p(a,X)", "q(a)"}, 3 -> {"q(a)", "r(a)"}|>];
        {root[goal, axioms], root[goal, Append[axioms, 4 -> (term /@ {"b", "r(a)"})]],
            root[goal, Append[axioms, 4 -> (term /@ {"b", "g(q(a))"})]]}
    ],
    {True, False, False},
    TestID -> "ATPShorten/track-reachable-rule-heads-and-new-nested-symbols"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a,d,x)", "f(b,d,x)", "f(c,d,x)", "f(d,d,x)",
            "f(d,c,x)", "f(d,b,x)", "f(d,a,x)", "f(d,a,y)", "f(d,a,z)"},
            {}, 1, {"b = a", "b = c", "d = c", "c = d", "c = b", "a = b", "x = y", "y = z"},
            "StateLimit" -> 1], "unexpected"]
    ],
    {8, 6},
    TestID -> "ATPShorten/reuse-exact-ground-path-in-opposite-directions"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a,h)", "f(b,h)", "f(c,h)", "f(d,h)", "f(e,h)",
            "f(g,h)", "f(g,e)", "f(g,d)", "f(g,c)", "f(g,b)", "f(g,i)"}, {}, 1,
            {"a = b", "c = b", "c = d", "d = e", "e = g", "h = e", "e = d", "d = c",
                "b = c", "b = i"}, "StateLimit" -> 1], "unexpected"]
    ],
    {10, 8},
    TestID -> "ATPShorten/reuse-intersection-of-two-unique-ground-routes"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        {Catch[shortenTraceFixture[{"f(a,e,c)", "f(b,e,c)", "f(c,e,c)", "f(c,d,c)",
            "f(c,c,c)", "f(c,b,c)", "f(c,a,c)", "f(c,a,d)", "f(c,a,e)"}, {}, 1,
            {"a = b", "b = c", "e = d", "d = c", "c = b", "b = a", "c = d", "d = e"},
            "StateLimit" -> 1], "unexpected"],
            WolframInstitute`THVMLink`ATP`Private`shortObjectBound[f[a, e, c] == f[c, a, e],
                {a == b, b == c, c == d, d == e}]}
    ],
    {{8, 6}, {6, 11}},
    TestID -> "ATPShorten/reuse-two-distinct-segments-along-one-reversed-path"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"h(a,a,b,b)", "h(b,a,b,b)", "h(c,a,b,b)", "h(d,a,b,b)",
            "h(e,a,b,b)", "h(e,b,b,b)", "h(e,c,b,b)", "h(e,d,b,b)", "h(e,e,b,b)",
            "h(e,e,c,b)", "h(e,e,d,b)", "h(e,e,d,c)", "h(e,e,d,d)"}, {}, 1,
            {"a = b", "b = c", "c = d", "d = e", "a = b", "b = c", "c = d", "d = e",
                "b = c", "c = d", "b = c", "c = d"}, TimeConstraint -> 2], "unexpected"]
    ],
    {12, 7},
    TestID -> "ATPShorten/replay-a-shared-interior-equation-in-a-longer-file-lemma"
]

VerificationTest[
    Module[{term, certified, trace},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        certified = WolframInstitute`THVMLink`ATP`Private`shortFileBoundQ;
        trace = <|"Goal" -> (term /@ {"h(a,a,b,b)", "h(e,e,d,d)"}),
            "Axioms" -> AssociationThread[Range[4], Partition[term /@ {"a","b","c","d","e"}, 2, 1]],
            "Score" -> {7, 0, 15}, "Rows" -> {{"l", {}, "rw", {}}}|>;
        {certified[trace], certified[Append[trace, "Score" -> {8, 0, 16}]],
            certified[Append[trace, "Rows" -> {{"l", {}, "orient", {}}}]]}
    ],
    {True, False, False},
    TestID -> "ATPShorten/require-the-tree-cost-and-no-extra-orientations-before-skipping-reproof"
]

VerificationTest[
    Module[{root, term, axioms},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootOnlyQ;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"b", "c"}, 2 -> {"c", "d"},
            3 -> {"d", "e"}, 4 -> {"x", "b"}, 5 -> {"d", "y"}|>];
        root[term /@ #, axioms]& /@
            {{"f(a,y,b)", "f(e,x,d)"}, {"f(a,y,a)", "f(e,x,d)"}}
    ],
    {True, False},
    TestID -> "ATPShorten/exclude-partially-shared-tails-from-common-path-bound"
]

VerificationTest[
    Module[{root, term, axioms, goal},
        root = WolframInstitute`THVMLink`ATP`Private`shortPathGroups;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = {term /@ {"a", "c"}, term /@ {"c", "e"}};
        axioms = Map[term /@ #&, <|0 -> {"a", "b"}, 1 -> {"b", "c"}, 2 -> {"c", "d"},
            3 -> {"d", "e"}, 4 -> {"a", "x"}, 5 -> {"x", "c"}|>];
        Length /@ {root[goal, axioms], root[goal, Append[axioms, 6 -> (term /@ {"x", "d"})]]}
    ],
    {2, 1},
    TestID -> "ATPShorten/separate-edge-disjoint-arguments-at-articulation"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a,c)", "f(p,c)", "f(q,c)", "f(r,c)", "f(s,c)", "f(b,c)",
            "f(b,t)", "f(b,u)", "f(b,v)", "f(b,w)", "f(b,d)"},
            {"a = x", "d = x", "x = k", "k = l", "l = m", "m = y", "y = b", "y = c"},
            1, {"a = p", "p = q", "q = r", "r = s", "s = b",
                "c = t", "t = u", "u = v", "v = w", "w = d"}, "StateLimit" -> 1], "unexpected"]
    ],
    {10, 9},
    TestID -> "ATPShorten/prefer-longer-individual-paths-for-shorter-joint-proof"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`shortReproofHints},
        WolframInstitute`THVMLink`ATP`Private`shortReproofHints[___] := Throw["reproved", "unexpected"];
        Catch[shortenTraceFixture[{"f(a,c,n)", "f(p,c,n)", "f(q,c,n)", "f(r,c,n)", "f(s,c,n)",
            "f(b,c,n)", "f(b,t,n)", "f(b,u,n)", "f(b,v,n)", "f(b,w,n)", "f(b,d,n)", "f(b,d,o)"},
            {"a = x", "d = x", "x = k", "k = l", "l = m", "m = y", "y = b", "y = c", "c = n"},
            1, {"a = p", "p = q", "q = r", "r = s", "s = b",
                "c = t", "t = u", "u = v", "v = w", "w = d", "n = o"},
            "StateLimit" -> 1], "unexpected"]
    ],
    {11, 10},
    TestID -> "ATPShorten/solve-pair-with-independent-third-argument-in-same-component"
]

VerificationTest[
    Module[{root, node, vertices, edges, graph, axioms, paths, pairs, lower, score},
        root = WolframInstitute`THVMLink`ATP`Private`shortRootPath;
        node = WolframInstitute`THVMLink`ATP`Private`shortNode;
        vertices = node /@ CharacterRange["a", "f"];
        edges = vertices[[#]]& /@ {{1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {1, 6}, {2, 6}};
        graph = Graph[UndirectedEdge @@@ edges];
        axioms = AssociationThread[Range[Length[edges]], edges];
        paths[p_] := paths[p] = (Sort /@ Partition[#, 2, 1])& /@
            FindPath[graph, First[p], Last[p], Infinity, All];
        lower[p_] := Min[Length[Union @@ #] + Boole[IntersectingQ @@ #]& /@ Tuples[paths /@ p]];
        score[p_] := Module[{derived = 0, chain, add},
            add[path_, refs_] := (derived += Length[refs] - 1; 100 + derived);
            chain = root[node["g", Sequence @@ #]& /@ Transpose[p], axioms, {}, add];
            Length[chain] + derived
        ];
        pairs = Subsets[Subsets[vertices, {2}], {2}];
        Count[pairs, p_ /; score[p] === lower[p]]
    ],
    105,
    TestID -> "ATPShorten/check-joint-route-cost-against-all-path-pairs"
]

VerificationTest[
    Module[{independent, edges, axioms, graph, paths, pairs},
        independent[p_, ax_] := Length[WolframInstitute`THVMLink`ATP`Private`shortPathGroups[p, ax]] === 2;
        edges = {{1, 2}, {2, 3}, {1, 3}, {3, 4}, {4, 5}, {5, 6}, {4, 6}};
        axioms = AssociationThread[Range[Length[edges]], edges];
        graph = Graph[UndirectedEdge @@@ edges];
        paths[p_] := paths[p] = Union[Sort /@ Catenate[Partition[#, 2, 1]& /@
            FindPath[graph, First[p], Last[p], Infinity, All]]];
        pairs = Subsets[Subsets[Range[6], {2}], {2}];
        Count[pairs, p_ /; independent[p, axioms] === (DisjointQ @@ (paths /@ p))]
    ],
    105,
    TestID -> "ATPShorten/check-argument-independence-against-all-simple-paths"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, result},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,a=u(a)).\ncnf(two,axiom,u(X)=v(X)).\ncnf(three,axiom,v(a)=g).\n",
            "cnf(four,axiom,a=b).\ncnf(five,axiom,b=c).\ncnf(six,axiom,c=d).\n",
            "cnf(seven,axiom,d=e).\ncnf(eight,axiom,e=f).\ncnf(nine,axiom,f=g).\n",
            "cnf(goal,negated_conjecture,a!=g).\n"], "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], "StateLimit" -> 1,
            TimeConstraint -> 0];
        DeleteDirectory[dir, DeleteContents -> True];
        result["After"]
    ],
    3,
    TestID -> "ATPShorten/connect-known-premise-endpoints-by-quantified-rewrite"
]

VerificationTest[
    shortenTraceFixture[{"h(a)", "p", "q", "r", "s", "t", "u", "v", "h(e)"},
        {"a = b", "b = c", "c = d", "d = e"}, 1, Automatic, TimeConstraint -> 0],
    {8, 4},
    TestID -> "ATPShorten/lift-a-known-path-inside-a-rewritable-context"
]

VerificationTest[
    shortenTraceFixture[{"p", "h(a)", "q", "r", "s", "t", "u", "v", "h(e)", "z"},
        {"a = b", "b = c", "c = d", "d = e"}, 1, Automatic, TimeConstraint -> 0],
    {9, 6},
    TestID -> "ATPShorten/lift-an-interior-subpath-absent-from-goal-context"
]

VerificationTest[
    shortenTraceFixture[{"p", "q", "r", "s", "t", "u", "v", "w", "z"},
        {"p = h(a)", "a = b", "b = c", "c = d", "d = e", "h(e) = z"},
        1, Automatic, TimeConstraint -> 0],
    {8, 6},
    TestID -> "ATPShorten/lift-between-premise-terms-absent-from-the-checked-chain"
]

VerificationTest[
    Module[{original, axioms, goal, p, q, ground, score},
        original = {p1 == q1, q1 == r, r == s, s == t, t == u, u == v, v == w, w == z};
        axioms = Join[original, {p1 == h[a], a == b, b == c, c == d, d == e, h[e] == z}];
        goal = p1 == z;
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ReplacePart[ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original],
            3 -> axioms];
        q = ground[p, goal, axioms];
        {First[score[p]], First[score[q]], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {8, 6, True},
    TestID -> "ATPShorten/lift-an-object-path-between-unused-premise-endpoints"
]

VerificationTest[
    Module[{original, axioms, goal, p, q, ground, score},
        original = {p1 == q1, q1 == r, r == s, s == t, t == u, u == v, v == w, w == z};
        axioms = Join[original, {p1 == h[k[f[a]], b], ForAll[x, f[x] == g[x]],
            ForAll[x, j[x] == g[x]], ForAll[x, j[x] == m[x]], ForAll[x, n[x] == m[x]],
            h[k[n[a]], b] == z}];
        goal = p1 == z;
        ground = WolframInstitute`THVMLink`ATP`Private`shortGround;
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        p = ReplacePart[ground[TFindProof[goal, original, TimeConstraint -> 2], goal, original],
            3 -> axioms];
        q = ground[p, goal, axioms];
        {First[score[p]], First[score[q]], WolframInstitute`THVMLink`ATP`Private`shortValid[q]}
    ],
    {8, 6, True},
    TestID -> "ATPShorten/lift-bidirectional-quantified-object-steps-through-two-functions"
]

VerificationTest[
    shortenTraceFixture[{"p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z"},
        {"p = i", "i = h(a)", "a = b", "b = c", "c = d", "d = e", "h(e) = j", "j = z"},
        1, Automatic, TimeConstraint -> 0],
    {10, 8},
    TestID -> "ATPShorten/lift-between-known-premise-terms-beyond-both-search-radii"
]

VerificationTest[
    shortenTraceFixture[{"p", "q", "r", "s", "t", "u", "v", "w", "z"},
        Join[Table["p = k" <> ToString[i] <> "(a)", {i, 20}],
            {"p = h(a)", "a = b", "b = c", "c = d", "d = e", "h(e) = z"}],
        1, Automatic, TimeConstraint -> 0],
    {8, 6},
    TestID -> "ATPShorten/skip-unpaired-functions-before-lift-endpoint-limit"
]

VerificationTest[
    shortenTraceFixture[{"p", "q", "r", "s", "t", "u", "v", "w", "z"},
        Join[Flatten[Table[{"p = h(k" <> ToString[i] <> ")",
            "k" <> ToString[i] <> " = n" <> ToString[i]}, {i, 20}]],
            {"p = h(a)", "a = b", "b = c", "c = d", "d = e", "h(e) = z"}],
        1, Automatic, TimeConstraint -> 0],
    {8, 6},
    TestID -> "ATPShorten/filter-disconnected-arguments-before-lift-endpoint-limit"
]

VerificationTest[
    shortenTraceFixture[{"p", "p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "p9",
        "p10", "p11", "p12", "z"}, {"p = h(a)", "a = b", "b = c", "c = d", "d = e",
        "h(e) = g(j)", "j = k", "k = l", "l = m", "m = n", "g(n) = z"},
        1, Automatic, TimeConstraint -> 0],
    {13, 11},
    TestID -> "ATPShorten/link-two-lifted-paths-through-an-isolated-middle-premise"
]

VerificationTest[
    shortenTraceFixture[{"p", "p1", "p2", "p3", "p4", "p5", "p6", "p7", "p8", "p9",
        "p10", "p11", "p12", "p13", "p14", "z"}, {"p = h(a)", "a = b", "b = c", "c = d",
        "h(d) = f(r)", "r = s", "s = t", "t = u", "f(u) = g(j)", "j = k", "k = l",
        "l = m", "g(m) = z"}, 1, Automatic, TimeConstraint -> 0],
    {15, 13},
    TestID -> "ATPShorten/lift-a-third-path-between-two-isolated-premises"
]

VerificationTest[
    shortenTraceFixture[{"h(f(a))", "p", "q", "r", "s", "t", "u", "v", "h(z(a))"},
        {"f(X) = g(X)", "g(Y) = j(Y)", "j(Z) = k(Z)", "k(A) = m(A)", "m(B) = z(B)"},
        1, Automatic, TimeConstraint -> 0],
    {8, 5},
    TestID -> "ATPShorten/instantiate-a-whole-quantified-path-beyond-search-depth"
]

VerificationTest[
    shortenTraceFixture[{"a", "f(b)", "p", "q", "r", "s", "t", "u", "v", "z(b)", "e"},
        {"f(X) = g(X)", "g(Y) = j(Y)", "j(Z) = k(Z)", "k(A) = m(A)", "m(B) = z(B)"},
        1, Automatic, TimeConstraint -> 0],
    {10, 7},
    TestID -> "ATPShorten/instantiate-a-whole-path-from-interior-bindings"
]

VerificationTest[
    shortenTraceFixture[{"a", "p", "q", "r", "s", "t", "u", "v", "w", "e"},
        {"a = f(b)", "f(X) = g(X)", "g(Y) = j(Y)", "j(Z) = k(Z)", "k(A) = m(A)",
            "m(B) = z(B)", "z(b) = e"}, 1, Automatic, TimeConstraint -> 0],
    {9, 7},
    TestID -> "ATPShorten/instantiate-a-path-from-unused-ground-premises"
]

VerificationTest[
    Module[{term, instances, eq, goal, samples, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        instances = WolframInstitute`THVMLink`ATP`Private`shortFileInstances;
        eq = <|0 -> (term /@ {"f(X)", "g(X)"})|>;
        goal = term /@ {"f(a)", "g(b)"};
        samples = term /@ {"f(c)", "f(d)", "f(e)", "f(z)"};
        edges = instances[goal, eq, 2, 20, samples];
        {Length[edges], FreeQ[edges, term["f(e)"]], MemberQ[Catenate[First /@ edges], term["f(b)"]]}
    ],
    {4, True, True},
    TestID -> "ATPShorten/prioritize-goal-bindings-before-interior-samples"
]

VerificationTest[
    With[{terms = {"h(f(a,b))", "p", "q", "r", "s", "t", "u", "v", "h(z(b))"},
        extra = {"f(X,Y) = g(X,Y)", "g(X,Y) = j(X,Y)", "j(X,Y) = k(X,Y)",
            "k(X,Y) = m(Y)", "m(X) = n(X)", "n(X) = z(X)"}},
        shortenTraceFixture[#, extra, 1, Automatic, TimeConstraint -> 0]& /@ {terms, Reverse[terms]}
    ],
    {{8, 6}, {8, 6}},
    TestID -> "ATPShorten/instantiate-hidden-argument-erasure-in-either-direction"
]

VerificationTest[
    Module[{term, instances, eq, goal, edges, path},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        instances = WolframInstitute`THVMLink`ATP`Private`shortFileInstances;
        eq = Map[term /@ #&, <|0 -> {"f(X,Y)", "g(Y,X)"}, 1 -> {"h(U,V)", "g(U,V)"},
            2 -> {"h(B,A)", "k(B,A)"}|>];
        goal = term /@ {"f(a,b)", "k(b,a)"};
        edges = instances[goal, eq, 2, 20];
        path = FindShortestPath[Graph[UndirectedEdge @@@ (First /@ edges)], First[goal], Last[goal]];
        {path === (term /@ {"f(a,b)", "g(b,a)", "h(b,a)", "k(b,a)"}),
            instances[goal, eq, 2, 1], instances[goal, eq, 0, 20],
            Length[Complement[Catenate[First /@ instances[goal, eq, 2, 3]], goal]] <= 2}
    ],
    {True, {}, {}, True},
    TestID -> "ATPShorten/bound-path-instances-and-preserve-variable-order"
]

VerificationTest[
    Module[{lift, term, goal, edges},
        lift = WolframInstitute`THVMLink`ATP`Private`shortLiftEdges;
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        goal = term /@ {"h(k(a))", "h(k(d))"};
        edges = MapIndexed[{Sort[term /@ #1], First[#2]}&,
            {{"a", "b"}, {"b", "c"}, {"c", "d"}, {"c", "b"}}];
        {Last /@ lift[goal, edges, 2, 3], lift[goal, edges, 1, 3], lift[goal, edges, 2, 2]}
    ],
    {{1, 2, 4, 3}, {}, {}},
    TestID -> "ATPShorten/bound-lifted-paths-and-keep-parallel-citations"
]

VerificationTest[
    shortenTraceFixture[{"a", "g(a)", "u", "v", "h(b)", "b"},
        {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}],
    {5, 4},
    TestID -> "ATPShorten/unify-across-an-interior-gap"
]

VerificationTest[
    With[{wrap = "p(g(a),g(b),g(c),g(d),h(a),h(b),h(c),h(d)," <> # <> ")"&},
        shortenTraceFixture[{"a", wrap["g(k(x))"], "u", wrap["h(k(y))"], "b"}, {"g(X) = h(Y)"}]
    ],
    {4, 3},
    TestID -> "ATPShorten/interior-pair-beyond-sampled-bindings"
]

VerificationTest[
    With[{wrap = Nest["p(" <> # <> ")"&, #, 8]&},
        shortenTraceFixture[{"a", wrap["g(b)"], "u", wrap["h(b)"], "z"},
            {"g(X) = h(X)"}]
    ],
    {4, 3},
    TestID -> "ATPShorten/direct-interior-match-on-already-known-oversize-terms"
]

VerificationTest[
    shortenTraceFixture[{"a", "b", "c", "d", "e", "f", "g"},
        {"a = r", "r = s", "s = e"}, 2],
    {6, 5},
    TestID -> "ATPShorten/connect-interior-rewrite-to-search-frontier"
]

VerificationTest[
    shortenTraceFixture[Table["u" <> ToString[i], {i, 0, 13}],
        {"u5 = m", "m = u8"}],
    {13, 12},
    TestID -> "ATPShorten/find-ground-meeting-beyond-longest-segments"
]

VerificationTest[
    shortenTraceFixture[ReplacePart[Table["u" <> ToString[i], {i, 0, 13}],
        {6 -> "g(a)", 9 -> "h(b)"}], {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}],
    {13, 12},
    TestID -> "ATPShorten/skip-incompatible-segments-before-symbolic-budget"
]

VerificationTest[
    Module[{terms, rules},
        terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 13}],
            {6 -> "g(a)", 9 -> "h(b)"}];
        rules = StringRiffle[#, " = "]& /@ Partition[terms, 2, 1];
        shortenTraceFixture[("p(" <> # <> ")")& /@ terms,
            {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}, 1, rules]
    ],
    {13, 12},
    TestID -> "ATPShorten/screen-interior-joins-under-a-shared-context"
]

VerificationTest[
    Module[{terms, rules},
        terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 20}],
            {9 -> "g(a)", 12 -> "h(b)"}];
        rules = StringRiffle[#, " = "]& /@ Partition[terms, 2, 1];
        shortenTraceFixture[("p(k," <> # <> ")")& /@ terms,
            {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}, 1, rules]
    ],
    {20, 19},
    TestID -> "ATPShorten/screen-symbolic-interior-joins-by-second-argument"
]

VerificationTest[
    Module[{terms, rules},
        terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 20}],
            {9 -> "g(a)", 12 -> "h(b)"}];
        rules = StringRiffle[#, " = "]& /@ Partition[terms, 2, 1];
        shortenTraceFixture[("p(k,p(k," <> # <> "))")& /@ terms,
            {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}, 1, rules]
    ],
    {20, 19},
    TestID -> "ATPShorten/screen-symbolic-interior-joins-under-nested-context"
]

VerificationTest[
    shortenTraceFixture[ReplacePart[Table["u" <> ToString[i], {i, 0, 30}],
        {14 -> "g(a)", 17 -> "h(b)"}], {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}],
    {30, 29},
    TestID -> "ATPShorten/cover-local-gaps-beyond-the-segment-scan-limit"
]

VerificationTest[
    Module[{scan, segments},
        scan = WolframInstitute`THVMLink`ATP`Private`shortSegments;
        segments = scan[1000, 3];
        {scan[4, 3], Length[segments], DuplicateFreeQ[segments],
            MinMax[Subtract @@@ (Reverse /@ segments)], Last[segments]}
    ],
    {{{1, 4}, {2, 5}}, 256, True, {3, 999}, {998, 1001}},
    TestID -> "ATPShorten/bound-and-spread-long-chain-segments"
]

VerificationTest[
    Module[{a, b, m, n, rules, edges},
        {a, b, m, n} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "m", "n"};
        rules = {a -> {m, 1}, a -> {m, 2}, a -> {n, 3}, b -> {m, 4}, b -> {n, 5}};
        edges[k_] := Sort[Last /@ WolframInstitute`THVMLink`ATP`Private`shortInterior[
            {a, b}, rules, 1, {}, <||>, <||>, k]];
        {edges[0], edges[1], edges[2]}
    ],
    {{}, {1, 2, 4}, {1, 2, 3, 4, 5}},
    TestID -> "ATPShorten/retain-parallel-citations-within-meeting-term-budget"
]

VerificationTest[
    shortenTraceFixture[{"p", "h(a,a)", "h(b,a)", "h(c,a)", "h(c,b)", "h(c,c)", "q"},
        {}, 3, {"p = h(a,a)", "a = b", "b = c", "a = b", "b = c", "h(c,c) = q"},
        TimeConstraint -> 0],
    {6, 5},
    TestID -> "ATPShorten/mine-repeated-work-absent-from-goal"
]

VerificationTest[
    shortenTraceFixture[{"p", "h(a,a)", "h(b,a)", "h(c,a)", "h(c,b)", "h(c,c)", "q"},
        {}, 3, {"p = h(a,a)", "a = b", "b = c", "a = b", "b = c", "h(c,c) = q"}],
    {6, 4},
    TestID -> "ATPShorten/mine-repeated-work-absent-from-goal-by-prover"
]

VerificationTest[
    shortenTraceFixture[{"p", "h(f(a),f(b))", "h(g(a),f(b))", "h(k(a),f(b))",
        "h(k(a),g(b))", "h(k(a),k(b))", "q"}, {}, 3,
        {"p = h(f(a),f(b))", "f(X) = g(X)", "g(X) = k(X)",
            "g(Y) = f(Y)", "k(Y) = g(Y)", "h(k(a),k(b)) = q"},
        TimeConstraint -> 0],
    {6, 5},
    TestID -> "ATPShorten/mine-hidden-quantified-path-in-reverse"
]

VerificationTest[
    shortenTraceFixture[{"p", "h(f(a),f(b))", "h(g(a),f(b))", "h(k(a),f(b))",
        "h(k(a),g(b))", "h(k(a),k(b))", "q"}, {}, 3,
        {"p = h(f(a),f(b))", "f(X) = g(X)", "g(X) = k(X)",
            "g(Y) = f(Y)", "k(Y) = g(Y)", "h(k(a),k(b)) = q"}],
    {6, 4},
    TestID -> "ATPShorten/mine-hidden-quantified-path-in-reverse-by-prover"
]

VerificationTest[
    shortenTraceFixture[{"h(f(a),g(b))", "h(u(a),g(b))", "h(v(a),g(b))", "h(w(a),g(b))",
        "h(z(a),g(b))", "h(r(a),g(b))", "h(r(a),z(b))", "h(r(a),w(b))", "h(r(a),v(b))",
        "h(r(a),u(b))", "h(r(a),s(b))"}, {}, 3,
        {"f(X) = u(X)", "u(X) = v(X)", "v(X) = w(X)", "w(X) = z(X)", "z(X) = r(X)",
            "g(X) = z(X)", "z(X) = w(X)", "w(X) = v(X)", "v(X) = u(X)", "u(X) = s(X)"},
        TimeConstraint -> 0],
    {10, 8},
    TestID -> "ATPShorten/check-quantified-joint-route-in-file-certificate"
]

VerificationTest[
    shortenTraceFixture[{"h(f(a),g(b))", "h(p1(a),g(b))", "h(p2(a),g(b))", "h(p3(a),g(b))",
        "h(p4(a),g(b))", "h(r(a),g(b))", "h(r(a),q1(b))", "h(r(a),q2(b))", "h(r(a),q3(b))",
        "h(r(a),q4(b))", "h(r(a),s(b))"},
        {"f(X) = u(X)", "u(X) = v(X)", "v(X) = w(X)", "w(X) = z(X)", "z(X) = r(X)",
            "g(X) = z(X)", "u(X) = s(X)"}, 3,
        {"f(X) = p1(X)", "p1(X) = p2(X)", "p2(X) = p3(X)", "p3(X) = p4(X)", "p4(X) = r(X)",
            "g(X) = q1(X)", "q1(X) = q2(X)", "q2(X) = q3(X)", "q3(X) = q4(X)", "q4(X) = s(X)"},
        TimeConstraint -> 0],
    {10, 8},
    TestID -> "ATPShorten/discover-shared-quantified-route-outside-original-file-chain"
]

VerificationTest[
    With[{terms = {"a", "u", "v", "w", "h(b)"},
        extra = {"a = g(a)", "f(X,Y) = g(X)", "f(X,Y) = h(Y)"}},
        shortenTraceFixture[#, extra, 2]& /@ {terms, Reverse[terms]}
    ],
    {{4, 3}, {4, 3}},
    TestID -> "ATPShorten/replay-a-ground-step-before-symbolic-join"
]

VerificationTest[
    shortenTraceFixture[{"a", "u", "v", "w", "z", "b"},
        {"a = g(a)", "b = h(b)", "f(X,Y) = g(X)", "f(X,Y) = h(Y)"}, 2],
    {5, 4},
    TestID -> "ATPShorten/replay-ground-steps-on-both-sides-of-symbolic-join"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"a", "h(b)"};
        axioms = <|1 -> (term /@ {"a", "g(a)"}), 2 -> (term /@ {"f(X,Y)", "g(X)"}),
            3 -> (term /@ {"f(X,Y)", "h(Y)"})|>;
        {bridge[goal, axioms, 4, 20], bridge[goal, axioms, 4, 2, 3],
            Last /@ bridge[goal, axioms, 4, 20, 3]}
    ],
    {None, None, {1, 2, 3}},
    TestID -> "ATPShorten/bound-first-step-in-extended-join"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, detours},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"a", "h(b)"};
        axioms = <|1 -> (term /@ {"a", "g(c)"}), 2 -> (term /@ {"f(X,Y)", "g(X)"}),
            3 -> (term /@ {"f(X,Y)", "h(Y)"})|>;
        detours = AssociationMap[{First[goal], term["u" <> ToString[#]]}&, Range[4, 15]];
        {bridge[goal, axioms, 4, 2, 3], Last /@ bridge[goal, axioms, 4, 3, 3],
            Last /@ bridge[goal, Join[detours, axioms], 4, 15, 3],
            Last /@ bridge[Reverse[goal], Join[detours, axioms], 4, 15, 3]}
    ],
    {None, {1, 2, 3}, {1, 2, 3}, {1, 3, 2}},
    TestID -> "ATPShorten/skip-backtracking-and-empty-symbolic-neighborhoods"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"a", "h(b)"};
        axioms = <|1 -> (term /@ {"a", "u"}), 2 -> (term /@ {"a", "g(c)"}),
            3 -> (term /@ {"u", "d"}), 4 -> (term /@ {"g(c)", "d"}),
            5 -> (term /@ {"g(c)", "f(c,Y)"}), 6 -> (term /@ {"h(Y)", "f(X,Y)"})|>;
        {bridge[goal, axioms, 4, 4, 3], Last /@ bridge[goal, axioms, 4, 5, 3],
            Last /@ bridge[Reverse[goal], axioms, 4, 5, 3]}
    ],
    {None, {2, 5, 6}, {2, 6, 5}},
    TestID -> "ATPShorten/count-shared-second-step-once-per-endpoint"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"a", "b"};
        axioms = AssociationMap[{First[goal], term["u" <> ToString[#]]}&, Range[6]];
        Do[axioms[i + 6] = {term["u" <> ToString[i]], term["v" <> ToString[i]]}, {i, 6}];
        axioms = Join[axioms, <|13 -> (term /@ {"a", "g(c)"}), 14 -> (term /@ {"b", "h(d)"}),
            15 -> (term /@ {"g(X)", "f(X,Y)"}), 16 -> (term /@ {"h(Y)", "f(X,Y)"})|>];
        {bridge[goal, axioms, 4, 15, 3], Last /@ bridge[goal, axioms, 4, 15, 4],
            Last /@ bridge[Reverse[goal], axioms, 4, 15, 4]}
    ],
    {None, {13, 14, 15, 16}, {14, 13, 16, 15}},
    TestID -> "ATPShorten/join-late-compatible-four-step-neighborhoods"
]

VerificationTest[
    With[{terms = {"s", "a", "u", "v", "w", "h(b)", "t"},
        extra = {"a = g(c)", "g(X) = f(X,Y)", "h(Y) = f(X,Y)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{6, 5}, {6, 5}},
    TestID -> "ATPShorten/replay-three-step-symbolic-interior-bridge"
]

VerificationTest[
    With[{terms = {"s", "a", "u", "v", "w", "z", "b", "t"},
        extra = {"a = g(c)", "b = h(d)", "g(X) = f(X,Y)", "h(Y) = f(X,Y)"}},
        shortenTraceFixture[terms, extra, #, Automatic, TimeConstraint -> 0]& /@ {1, 2}
    ],
    {{7, 7}, {7, 6}},
    TestID -> "ATPShorten/respect-depth-for-two-sided-symbolic-interior-join"
]

VerificationTest[
    With[{terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 15}],
        {6 -> "a", 10 -> "h(b)"}]},
        shortenTraceFixture[terms, {"a = g(c)", "g(X) = f(X,Y)", "h(Y) = f(X,Y)"},
            2, Automatic, TimeConstraint -> 0]
    ],
    {15, 14},
    TestID -> "ATPShorten/prioritize-symbolic-gaps-over-path-backtracking"
]

VerificationTest[
    With[{terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 15}], {6 -> "a", 11 -> "b"}]},
        shortenTraceFixture[terms, {"a = g(c)", "b = h(d)", "g(X) = f(X,Y)", "h(Y) = f(X,Y)"},
            2, Automatic, TimeConstraint -> 0]
    ],
    {15, 14},
    TestID -> "ATPShorten/prioritize-two-off-path-first-steps"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, join},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}),
            2 -> (term /@ {"f(X,k(Y))", "q(m(X),Y)"}), 3 -> (term /@ {"q(X,Y)", "h(Y)"})|>;
        join = bridge[goal, axioms, 2, 8, 3];
        {bridge[goal, axioms, 1, 8, 3], bridge[goal, axioms, 2, 8, 2],
            Last /@ join, First /@ First /@ join === term /@ {"f(a,k(b))", "q(m(a),b)", "q(m(a),b)"},
            Last /@ bridge[Reverse[goal], axioms, 2, 8, 3]}
    ],
    {None, None, {1, 2, 3}, True, {3, 2, 1}},
    TestID -> "ATPShorten/unify-both-erased-arguments-through-a-middle-rule"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "v", "w", "h(b)"},
        extra = {"g(X) = f(X,Y)", "f(X,k(Y)) = q(m(X),Y)", "q(X,Y) = h(Y)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{4, 3}, {4, 3}},
    TestID -> "ATPShorten/replay-two-symbolic-edits-through-a-middle-rule"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, bad},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"p(s,g(a))", "p(s,h(b))"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}),
            2 -> (term /@ {"f(X,k(Y))", "q(m(X),Y)"}), 3 -> (term /@ {"q(X,Y)", "h(Y)"})|>;
        bad = Join[axioms, <|2 -> (term /@ {"f(X,Y)", "q(Y,X)"})|>];
        {Last /@ bridge[goal, axioms, 3, 8, 3], bridge[goal, bad, 3, 8, 3],
            bridge[term /@ {"p(s,g(a))", "p(t,h(b))"}, axioms, 3, 8, 3]}
    ],
    {{1, 2, 3}, None, None},
    TestID -> "ATPShorten/check-middle-rule-substitution-and-context"
]

VerificationTest[
    With[{terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 15}],
        {6 -> "p(s,g(a))", 10 -> "p(s,h(b))"}]},
        shortenTraceFixture[terms, {"g(X) = f(X,Y)", "f(X,k(Y)) = q(m(X),Y)", "q(X,Y) = h(Y)"},
            2, Automatic, TimeConstraint -> 0]
    ],
    {15, 14},
    TestID -> "ATPShorten/replay-symbolic-middle-rule-in-an-interior-context"
]

VerificationTest[
    With[{terms = {"s", "u", "v", "w", "z", "h(b)"},
        extra = {"s = g(a)", "g(X) = f(X,Y)", "f(X,k(Y)) = q(m(X),Y)", "q(X,Y) = h(Y)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{5, 4}, {5, 4}},
    TestID -> "ATPShorten/replay-first-step-before-symbolic-middle-rule"
]

VerificationTest[
    With[{terms = {"s", "u", "v", "w", "z", "r", "t"},
        extra = {"s = g(a)", "g(X) = f(X,Y)", "f(X,k(Y)) = q(m(X),Y)",
            "q(X,Y) = h(Y)", "t = h(b)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{6, 5}, {6, 5}},
    TestID -> "ATPShorten/replay-two-first-steps-around-symbolic-middle-rule"
]

VerificationTest[
    Module[{terms, rules},
        terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 20}],
            {9 -> "g(a)", 12 -> "h(b)"}];
        rules = StringRiffle[#, " = "]& /@ Partition[terms, 2, 1];
        shortenTraceFixture[("p(k,d,p(k,d,p(k,d," <> # <> ")))")& /@ terms,
            {"f(X,Y) = g(X)", "f(X,Y) = h(Y)"}, 1, rules, TimeConstraint -> 0]
    ],
    {20, 19},
    TestID -> "ATPShorten/reject-deep-argument-conflicts-before-interior-budget"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, join},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(X)", "p(f(X),Y)"}),
            2 -> (term /@ {"f(X)", "q(X)"}), 3 -> (term /@ {"p(q(Y),X)", "h(X)"})|>;
        join = bridge[goal, axioms, 3, 10, 3];
        {Last /@ join, First /@ First /@ join === term /@ {"p(f(a),b)", "p(q(a),b)", "p(q(a),b)"},
            Last /@ bridge[Reverse[goal], axioms, 3, 10, 3]}
    ],
    {{1, 2, 3}, True, {3, 2, 1}},
    TestID -> "ATPShorten/bind-symbolic-siblings-of-a-middle-rewrite"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "v", "w", "h(b)"}},
        Table[shortenTraceFixture[terms,
            {"g(X) = p(f(X),Y,k)", "f(X) = q(X)", "p(q(Y),X," <> sibling <> ") = h(X)"},
            2, Automatic, TimeConstraint -> 0], {sibling, {"k", "d"}}]
    ],
    {{4, 3}, {4, 4}},
    TestID -> "ATPShorten/replay-symbolic-sibling-bindings-and-reject-changed-context"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "v", "w", "h(b)"},
        extra = {"g(X) = p(Y,Y,X)", "r(X) = q(X)", "p(q(X),r(X),Z) = h(X)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{4, 3}, {4, 3}},
    TestID -> "ATPShorten/rewrite-only-one-copy-of-an-erased-argument"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "s", "h(b)"},
        extra = {"g(X) = f(X,Y)", "f(X,k(Y)) = v(X,Y)", "v(Y,X) = q(m(Y),X)", "q(X,Y) = h(Y)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{5, 4}, {5, 4}},
    TestID -> "ATPShorten/replay-two-independent-symbolic-middle-rules"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, join},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}), 2 -> (term /@ {"f(X,k(Y))", "v(X,Y)"}),
            3 -> (term /@ {"v(Y,X)", "q(m(Y),X)"}), 4 -> (term /@ {"q(X,Y)", "h(Y)"})|>;
        join = bridge[goal, axioms, 2, 8, 4];
        {bridge[goal, axioms, 2, 8, 3], bridge[goal, axioms, 1, 8, 4],
            Last /@ join, First /@ First /@ join === term /@ {"f(a,k(b))", "v(a,b)", "q(m(a),b)", "q(m(a),b)"}}
    ],
    {None, None, {1, 2, 3, 4}, True},
    TestID -> "ATPShorten/enforce-length-and-size-on-two-middle-rules"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "s", "h(b)"}},
        Table[shortenTraceFixture[terms, {"g(X) = p(f(X,Y),X)", "f(X,k(Y)) = v(X,Y)",
            "v(Y,X) = q(m(Y),X)", "p(q(X,Y)," <> sibling <> ") = h(Y)"},
            2, Automatic, TimeConstraint -> 0], {sibling, {"a", "b"}}]
    ],
    {{5, 4}, {5, 5}},
    TestID -> "ATPShorten/replay-two-middle-rewrites-at-one-nested-position"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, detours, two},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        detours = Association@Table[i -> (term /@ {"g(X)", "u" <> ToString[i] <> "(X,Y)"}), {i, 24}];
        axioms = Join[detours, <|25 -> (term /@ {"g(X)", "f(X,Y)"}),
            26 -> (term /@ {"f(X,k(Y))", "q(m(X),Y)"}), 27 -> (term /@ {"q(X,Y)", "h(Y)"})|>];
        two = Join[axioms, <|26 -> (term /@ {"f(X,k(Y))", "v(X,Y)"}),
            28 -> (term /@ {"v(X,Y)", "q(m(X),Y)"})|>];
        {Last /@ bridge[goal, axioms, 2, 32, 3], Last /@ bridge[Reverse[goal], axioms, 2, 32, 3],
            Last /@ bridge[goal, two, 2, 32, 4], bridge[goal, two, 2, 24, 4]}
    ],
    {{25, 26, 27}, {27, 26, 25}, {25, 26, 28, 27}, None},
    TestID -> "ATPShorten/filter-unreachable-heads-before-symbolic-edit-cap"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, build, path, chain, test},
        goal = {p[a, g[b]], p[a, h[b]]};
        pairs = {{g[x_], f[x_]}, {f[x_], k[x_]}, {k[x_], m[x_]}, {m[x_], h[x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph;
        test[extra_] := Module[{pos},
            {graph, pos} = build[pairs, {goal}, rules, {}, extra];
            path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
            If[path === $Failed, Return[None]];
            chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
            {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"]}
        ];
        {test[False], test[True]}
    ],
    {None, {{1, 3, 5, 7}, ConstantArray[{1, 2}, 4]}},
    TestID -> "ATPShorten/join-two-object-edits-on-each-side-inside-an-argument"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, path, chain},
        goal = {g[a, b], h[a, c]};
        pairs = {{g[x_, y_], f[x_]}, {f[x_], k[x_]}, {m[x_], k[x_]}, {h[x_, y_], m[x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs, {goal}, rules, {}, True];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"], Last[chain]["NewExpr"]}
    ],
    {{1, 3, 6, 7}, {{1}, {1}, {1}, {2}}, Inactive[Equal][m[a], m[a]]},
    TestID -> "ATPShorten/reconstruct-an-object-join-erasing-both-outer-arguments"
]

VerificationTest[
    Table[Module[{terms, goal, axioms, pairs, rules, chain, data, original, result, score, valid, route},
        terms = Join[{g[a]}, Take[{u, v, w, z, j, s}, n], {h[a]}];
        goal = {First[terms], Last[terms]};
        route = Join[Take[{g[x], f[x], k[x], m[x], q[x], r[x]}, n], {h[x]}];
        axioms = Join[Equal @@@ Partition[terms, 2, 1],
            ForAll[x, #]& /@ (Equal @@@ Partition[route, 2, 1])];
        pairs = Partition[WolframInstitute`THVMLink`ATP`Private`kbcAxiomSides[axioms], 2];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[{#, {}}& /@ Rest[terms], goal, rules];
        data = WolframInstitute`THVMLink`ATP`Private`assembleDataset[pairs, goal, chain, rules];
        original = ProofObject["EquationalLogic", Equal @@ goal, axioms,
            <|"Variables" -> {x}, "Constants" -> {}, "Proof" -> data|>];
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        result = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            TShortenProof[original, TimeConstraint -> 3]
        ];
        {valid[original], First[score[original]], valid[result], First[score[result]],
            result[[2]] === original[[2]] && result[[3]] === original[[3]]}
    ], {n, {4, 6}}],
    {{True, 5, True, 4, True}, {True, 7, True, 6, True}},
    TestID -> "ATPShorten/replay-a-shorter-object-through-three-or-five-absent-terms"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, path, test},
        goal = {g[a], h[a]};
        pairs = {{g[x_], f[x_]}, {u[x_], f[x_]}, {f[x_], k[x_]}, {k[x_], m[x_]}, {m[x_], h[x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        test[s_] := (
            {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
                {goal}, rules, {{s, z}}, True];
            path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
            First /@ path
        );
        test /@ {u[a], p[f[a]], p[f[a], m[a]]}
    ],
    ConstantArray[{f[a], k[a], m[a], h[a]}, 3],
    TestID -> "ATPShorten/expand-a-meeting-with-an-unrelated-object-sample"
]

VerificationTest[
    With[{terms = {"s", "u", "w", "z", "r", "p", "h(b)"},
        extra = {"s = g(a)", "g(X) = f(X,Y)", "f(X,k(Y)) = v(X,Y)",
            "v(Y,X) = q(m(Y),X)", "q(X,Y) = h(Y)", "h(b) = t"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms], Join[Most[terms], {"j", "t"}]}
    ],
    {{6, 5}, {6, 5}, {7, 6}},
    TestID -> "ATPShorten/replay-two-middle-rules-after-one-or-two-first-steps"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "r", "h(b)"},
        extra = {"g(X) = p(f(X),k(Y))", "f(X) = q(X)",
            "k(X) = m(X)", "p(q(Y),m(X)) = h(X)"}},
        shortenTraceFixture[#, extra, 2, Automatic, TimeConstraint -> 0]& /@
            {terms, Reverse[terms]}
    ],
    {{5, 4}, {5, 4}},
    TestID -> "ATPShorten/join-symbolic-edits-by-rewriting-two-different-arguments"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "r", "h(b)"}},
        Table[shortenTraceFixture[terms,
            {"g(X) = p(j(f(X)),j(k(Y)),Y)", "f(X) = q(X)", "k(X) = m(X)",
                "p(j(q(Z)),j(m(X))," <> sibling <> ") = h(X)"},
            2, Automatic, TimeConstraint -> 0], {sibling, {"X", "Z"}}]
    ],
    {{5, 4}, {5, 5}},
    TestID -> "ATPShorten/enforce-shared-bindings-across-disjoint-rewrites"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ",Z)"]}&,
            Range[33]];
        Do[axioms[i + 33] = {Last[goal], term["f(k(r" <> ToString[i] <> ",W),k(d,V),Y,b)"]},
            {i, 33}];
        axioms[67] = {Last[goal], term["f(k(a,W),k(V,b),l33,Y)"]};
        (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]}
    ],
    {{33, 67}, {67, 33}},
    TestID -> "ATPShorten/reject-nested-symbolic-conflicts-at-repeated-positions"
]

VerificationTest[
    Module[{node, var, filter, a, b, x, y, edits, other},
        node = WolframInstitute`THVMLink`ATP`Private`proofCheckNode;
        var = WolframInstitute`THVMLink`ATP`Private`proofCheckVariable;
        filter = WolframInstitute`THVMLink`ATP`Private`shortSharedFilter;
        {a, b} = node[#, {}]& /@ {"a", "b"};
        {x, y} = var["left", #]& /@ {1, 2};
        edits = {{node["f", {x, a, x, b}], 1}, {node["f", {x, a, y, b}], 2},
            {node["f", {x, node["k", {x}], y, b}], 3}};
        other = {{node["f", {x, x, y, y}], 4}};
        Last /@ filter[edits, other]
    ],
    {2},
    TestID -> "ATPShorten/share-one-binding-across-all-mandatory-equalities"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ",Z)"]}&,
            Range[33]];
        Do[axioms[i + 33] = {Last[goal], term["f(r" <> ToString[i] <> ",d,Y,b)"]}, {i, 33}];
        axioms[67] = {Last[goal], term["f(a,a,l33,Y)"]};
        axioms[68] = {First[goal], term["f(X,Y)"]};
        (Last /@ bridge[#, axioms, 4, 40])& /@ {goal, Reverse[goal]}
    ],
    {{33, 67}, {67, 33}},
    TestID -> "ATPShorten/derive-mandatory-equalities-per-arity"
]

VerificationTest[
    Module[{node, var, filter, a, b, x, edits, other},
        node = WolframInstitute`THVMLink`ATP`Private`proofCheckNode;
        var = WolframInstitute`THVMLink`ATP`Private`proofCheckVariable;
        filter = WolframInstitute`THVMLink`ATP`Private`shortGroupedFilter;
        {a, b} = node[#, {}]& /@ {"a", "b"};
        x = var["left", 1];
        edits = {{node["f", {a, b}], 1}, {node["k", {a}], 2}, {x, 3}};
        other = {{node["f", {x, x}], 4}, {node["k", {x}], 5}};
        {Last /@ filter[edits, other], filter[edits, Append[other, {x, 6}]] === edits}
    ],
    {{2, 3}, True},
    TestID -> "ATPShorten/keep-wildcard-roots-when-grouping-mandatory-equalities"
]

VerificationTest[
    Module[{term, join, terms, axioms, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        terms = term /@ ReplacePart[Table["u" <> ToString[i], {i, 0, 60}],
            {15 -> "p(g(a))", 39 -> "p(h(b))"}];
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}), 2 -> (term /@ {"h(Y)", "f(X,Y)"})|>;
        edges = join[First[terms], {#, 0}& /@ Rest[terms], axioms, 3, 10];
        Sort[Last /@ edges]
    ],
    {1, 2},
    TestID -> "ATPShorten/locate-symbolic-endpoints-outside-long-and-short-window-samples"
]

VerificationTest[
    Module[{scan, segments, sites = Range[10, 910, 60]},
        scan = WolframInstitute`THVMLink`ATP`Private`shortSegments;
        segments = scan[1000, 3, sites];
        {Length[segments], DuplicateFreeQ[segments], ContainsAll[segments,
            {{1, 1000}, {2, 1001}, {1, 4}, {998, 1001}, {10, 70}, {850, 910}}]}
    ],
    {256, True, True},
    TestID -> "ATPShorten/spread-symbolic-sites-and-retain-both-ends-of-long-chains"
]

VerificationTest[
    Module[{term, join, terms, axioms, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        terms = term /@ ReplacePart[Table["u" <> ToString[i], {i, 0, 60}],
            {15 -> "p(g(a))", 39 -> "p(h(b))"}];
        axioms = <|1 -> (term /@ {"g(X)", "h(Y)"})|>;
        edges = join[First[terms], {#, 0}& /@ Rest[terms], axioms, 1, 1];
        edges === {{Sort[terms[[{15, 39}]]], 1}}
    ],
    True,
    TestID -> "ATPShorten/locate-direct-symbolic-edges-without-generating-states"
]

VerificationTest[
    Module[{a, b, d, z, rules, support, left, right, edges, path, term},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        {a, b, d, z} = term /@ {"a", "f(k)", "g(j)", "z"};
        rules = Join[{a -> {b, 1}, z -> {d, 2}},
            WolframInstitute`THVMLink`ATP`Private`shortRules[
                <|3 -> (term /@ {"f(X)", "m"}), 4 -> (term /@ {"g(X)", "m"})|>]];
        support = AssociationMap[{0}&, Range[4]];
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 4, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Keys[left] === {a, b}, Keys[right] === {z, d}, Last /@ path}
    ],
    {True, True, {1, 3, 4, 2}},
    TestID -> "ATPShorten/meet-through-two-erasing-edits-at-state-limit"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "r", "h(b)"}},
        Table[shortenTraceFixture[path,
            {"g(X) = f(X,Y)", "f(X,k(Y)) = p(j(X),Y,X)", "j(Z) = m(Z)",
                "p(m(Z),Y," <> sibling <> ") = h(Y)"},
            2, Automatic, TimeConstraint -> 0],
            {path, {terms, Reverse[terms]}}, {sibling, {"Z", "Y"}}]
    ],
    {{{5, 4}, {5, 5}}, {{5, 4}, {5, 5}}},
    TestID -> "ATPShorten/join-root-and-nested-symbolic-edits-in-both-orders"
]

VerificationTest[
    With[{terms = {"g(a)", "u", "w", "z", "r", "h(b)"}},
        Table[shortenTraceFixture[path,
            {"g(X) = t(f(X,Y),X)", "f(X,k(Y)) = p(j(X),Y)", "j(Z) = m(Z)",
                "t(p(m(Z),Y)," <> sibling <> ") = h(Y)"},
            2, Automatic, TimeConstraint -> 0],
            {path, {terms, Reverse[terms]}}, {sibling, {"Z", "Y"}}]
    ],
    {{{5, 4}, {5, 5}}, {{5, 4}, {5, 5}}},
    TestID -> "ATPShorten/join-ancestor-and-descendant-under-shared-context"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, two},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}),
            2 -> (term /@ {"f(a,k(Y))", "q(Y)"}), 3 -> (term /@ {"q(Y)", "h(Y)"})|>;
        two = Join[axioms, <|2 -> (term /@ {"f(a,k(Y))", "v(Y)"}),
            4 -> (term /@ {"v(Y)", "q(Y)"})|>];
        Table[{Last /@ bridge[p, axioms, 2, 2, 3], bridge[p, two, 2, 2, 3],
            Last /@ bridge[p, two, 2, 2, 4]}, {p, {goal, Reverse[goal]}}]
    ],
    {{{1, 2, 3}, None, {1, 2, 4, 3}}, {{3, 2, 1}, None, {3, 4, 2, 1}}},
    TestID -> "ATPShorten/join-symbolic-and-ground-edits-with-full-state-tables"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X,Y)"}),
            2 -> (term /@ {"f(a,k(Y))", "q(Y)"}), 3 -> (term /@ {"q(Y)", "h(Y)"}),
            4 -> (term /@ {"h(X)", "u(X,Y)"}), 5 -> (term /@ {"g(X)", "v(X,Y)"})|>;
        Table[Last /@ bridge[p, axioms, 2, 3, 3], {p, {goal, Reverse[goal]}}]
    ],
    {{1, 2, 3}, {3, 2, 1}},
    TestID -> "ATPShorten/retain-ground-join-when-symbolic-decoys-are-present"
]

VerificationTest[
    With[{extra = {"g(X) = f(X,Y)", "f(a,k(Y)) = v(Y)", "v(X) = q(X)",
        "q(X) = r(X)", "r(X) = h(X)", "start(X) = g(X)"}},
        Table[shortenTraceFixture[p, extra, 2, Automatic, TimeConstraint -> 0],
            {p, {{"g(a)", "i", "j", "l", "n", "o", "h(b)"},
                {"h(b)", "i", "j", "l", "n", "o", "d", "start(a)"}}}]
    ],
    {{6, 5}, {7, 6}},
    TestID -> "ATPShorten/reuse-concrete-second-steps-against-symbolic-edits"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, path, chain},
        goal = {p[a, g[b]], p[a, h[b]]};
        pairs = Partition[{g[x_], f[x_], k[x_], m[x_], n[x_], r[x_], h[x_]}, 2, 1];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs, {goal}, rules, {}, True];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
        If[path === $Failed, Return[None]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"]}
    ],
    {{1, 3, 5, 7, 9, 11}, ConstantArray[{1, 2}, 6]},
    TestID -> "ATPShorten/meet-three-object-edits-per-side-with-unused-root-budget"
]

VerificationTest[
    Module[{pairs, goals, rules, graph, pos},
        goals = {{g[a], h[a]}, {g[b], h[b]}, {g[a], r[a]}};
        pairs = Partition[{g[x_], f[x_], k[x_], m[x_], n[x_], r[x_], h[x_]}, 2, 1];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
            goals, rules, {{p[f[b]], z}}, True];
        {GraphDistance[graph, Sequence @@ #]& /@ goals,
            GraphDistance[graph, g[a], h[b]], KeyExistsQ[pos, Sort[{n[b], r[b]}]]}
    ],
    {{6, 6, 5}, Infinity, True},
    TestID -> "ATPShorten/keep-object-frontiers-separate-across-overlapping-goals"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, path, chain},
        goal = {p[a], h};
        pairs = {{a, b}, {b, c}, {c, d}, {p[d], h}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs, {goal}, rules, {}, True];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
        If[path === $Failed, Return[None]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"]}
    ],
    {{1, 3, 5, 7}, {{1, 1}, {1, 1}, {1, 1}, {1}}},
    TestID -> "ATPShorten/join-ground-only-edits-before-a-root-rewrite"
]

VerificationTest[
    With[{terms = ReplacePart[Table["u" <> ToString[i], {i, 0, 13}],
        {5 -> "g(a)", 10 -> "h(a)"}],
        extra = {"g(X) = f(k(X))", "k(X) = m(k(X))", "f(m(X)) = r(m(X))", "r(m(k(X))) = h(X)"}},
        shortenTraceFixture[terms, extra, #, Automatic, TimeConstraint -> 0]& /@ {1, 2}
    ],
    {{13, 13}, {13, 12}},
    TestID -> "ATPShorten/meet-two-concrete-edits-per-side-inside-a-trace"
]

VerificationTest[
    Module[{term, join, terms, axioms, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        terms = term /@ ReplacePart[Table["u" <> ToString[i], {i, 0, 60}],
            {15 -> "p(g(a))", 39 -> "p(h(a))"}];
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"h(X)", "f(X)"})|>;
        edges = join[First[terms], {#, 0}& /@ Rest[terms], axioms, 3, 10];
        Sort[Last /@ edges]
    ],
    {1, 2},
    TestID -> "ATPShorten/sample-variable-preserving-edits-in-long-interior-segments"
]

VerificationTest[
    Module[{term, join, terms, axioms, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        terms = term /@ {"s", "p(g(a))", "u", "v", "w", "p(h(a))", "t"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"f(X)", "k(X)"}),
            3 -> (term /@ {"k(X)", "h(X)"})|>;
        edges[n_] := join[First[terms], {#, 0}& /@ Rest[terms], axioms, 3, n, 2];
        {edges[1], Sort[Last /@ edges[2]]}
    ],
    {{}, {1, 2, 3}},
    TestID -> "ATPShorten/connect-full-interior-frontiers-by-a-ground-rewrite"
]

VerificationTest[
    Module[{goal, path, pairs, rules, chain, build},
        goal = {p[a, f[b, c]], p[f[a, d], b]};
        path = {{p[f[a, d], f[b, c]], {1}}, {Last[goal], {2}}};
        pairs = {{f[x_, y_], x_}, {g[x_], x_}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        chain = build[path, goal, rules, {1, 1}];
        If[chain === $Failed, Return[None]];
        {Lookup[chain, "Position"], Last[chain]["NewExpr"], build[path, goal, rules, {1, 2}],
            build[{{f[a, d], {}}, {d, {}}}, {a, d},
                WolframInstitute`THVMLink`ATP`Private`buildRuleList[
                    {{f[x_, y_], x_}, {f[x_, y_], y_}}, {{"Axiom", 1}, {"Axiom", 2}}]]}
    ],
    {{{1, 2}, {2, 1}}, Inactive[Equal][p[a, b], p[a, b]], $Failed, $Failed},
    TestID -> "ATPShorten/commute-disjoint-erasing-edits-and-respect-citation-order"
]

VerificationTest[
    Module[{pairs, rules, test},
        pairs = {{f[x_, y_], x_}, {g[x_], h[x_]}, {a, j[a]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        test[terms_, positions_, id_] := Module[{chain, goal, path},
            goal = {p[First[terms], f[c, d]], p[Last[terms], c]};
            path = {{p[terms[[2]], f[c, d]], First[positions]},
                {p[Last[terms], f[c, d]], Last[positions]}, {Last[goal], {2}}};
            chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules, {1, id, 1}];
            {Lookup[chain, "Position"], Last[chain]["NewExpr"]}
        ];
        {test[{g[a], g[f[a, b]], h[f[a, b]]}, {{1, 1}, {1}}, 2],
            test[{a, f[a, b], f[j[a], b]}, {{1}, {1, 1}}, 3]}
    ],
    {{{{1, 2}, {2, 1}, {2, 1, 1}}, Inactive[Equal][p[g[a], c], p[g[a], c]]},
        {{{1, 2}, {2, 1, 1}, {2, 1}}, Inactive[Equal][p[a, c], p[a, c]]}},
    TestID -> "ATPShorten/defer-both-ancestors-and-descendants-of-backward-edits"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, directed, steps, build, path, chain},
        goal = {p[a], p[b]};
        pairs = {{f[x_], a}, {f[x_], b}, {a, u}, {u, v}, {v, b}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        pos = AssociationMap[{}&, Sort /@ {{a, f[c]}, {f[c], b}, {a, u}, {u, v}, {v, b}}];
        graph = Graph[goal, UndirectedEdge @@@ Keys[pos]];
        directed = WolframInstitute`THVMLink`ATP`Private`shortDirectedGraph[graph, pos, rules];
        steps = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps;
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = steps[directed, First[goal], Last[goal], pos, True];
        If[ ! ListQ[path], Return[None]];
        chain = build[path, goal, rules];
        {build[steps[graph, First[goal], Last[goal], pos], goal, rules],
            Lookup[chain, "RuleIdx"], Lookup[chain, "Position"]}
    ],
    {$Failed, {5, 7, 9}, ConstantArray[{1, 1}, 3]},
    TestID -> "ATPShorten/lift-directed-object-detours-through-an-argument"
]

VerificationTest[
    Module[{pairs, goal, rules, path, build, chain, reverse},
        goal = {p[a], q};
        pairs = {{f[x_, y_], x_}, {p[a], p[f[a, b]]}, {p[f[x_, y_]], q}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = {{p[f[a, b]], {1}}, {q, {}}};
        chain = build[path, goal, rules, {2, 3}];
        reverse = build[{{p[f[a, b]], {}}, {p[a], {1}}}, Reverse[goal], rules, {3, 2}];
        If[MemberQ[{chain, reverse}, $Failed], Return[None]];
        {Lookup[chain, "Position"], Lookup[reverse, "Position"], build[path, goal, rules, {1, 3}],
            Lookup[build[{{p[f[a, b]], {}}, {p[a], {1}}}, Reverse[goal], rules], "Position"]}
    ],
    {{{1}, {1}}, {{2}, {2}}, $Failed, {{2}, {2}}},
    TestID -> "ATPShorten/retry-enclosing-citation-sites-without-changing-rule-ids"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, directed, path, chain},
        goal = {p[a], q};
        pairs = {{f[x_, y_], x_}, {p[a], p[f[a, b]]}, {p[f[x_, y_]], q},
            {j[x_], p[a]}, {j[x_], q}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        pos = <|Sort[{p[a], p[f[a, b]]}] -> {1}, Sort[{p[f[a, b]], q}] -> {},
            Sort[{p[a], j[c]}] -> {}, Sort[{j[c], q}] -> {}|>;
        graph = Graph[UndirectedEdge @@@ Keys[pos]];
        directed = WolframInstitute`THVMLink`ATP`Private`shortDirectedGraph[graph, pos, rules];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[
            directed, First[goal], Last[goal], pos, True];
        If[path === $Failed, Return[None]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"]}
    ],
    {{3, 5}, {{1}, {1}}},
    TestID -> "ATPShorten/retain-directed-edges-supported-at-an-enclosing-position"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, edges, path, chain},
        goal = {p[a], p[b]};
        pairs = {{p[a], p[b]}, {a, b}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        graph = <|Sort[goal] -> {1}|>;
        edges = WolframInstitute`THVMLink`ATP`Private`shortObjectEdges[graph, rules, 1];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[goal, edges,
            <|1 -> {}, 2 -> {2, 3}|>];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[
            {{Last[goal], {1}}}, goal, rules, Last /@ path];
        {Sort[Last /@ edges], Last /@ path, Lookup[chain, "Position"]}
    ],
    {{1, 2}, {1}, {{1}}},
    TestID -> "ATPShorten/price-an-enclosing-axiom-against-a-nested-lemma"
]

VerificationTest[
    Module[{a, b, d, z, m, rules, support, left, right, edges, path},
        {a, b, d, z, m} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "d", "z", "m"};
        rules = {a -> {b, 1}, z -> {d, 2}, b -> {m, 3}, d -> {m, 4}, d -> {m, 5}};
        support = <|1 -> {0}, 2 -> {0}, 3 -> {0, 3, 5}, 4 -> {0, 4}, 5 -> {0, 3, 5}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left], Length[right], Last /@ path}
    ],
    {2, 2, {1, 3, 5, 2}},
    TestID -> "ATPShorten/keep-shared-citations-at-omitted-frontier-terms"
]

VerificationTest[
    Module[{a, b, d, z, m, rules, support, left, right, edges, path},
        {a, b, d, z, m} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "d", "z", "m"};
        rules = Join[{a -> {b, 1}, z -> {d, 2}, b -> {m, 3}, d -> {m, 4}, d -> {m, 5}},
            Table[d -> {WolframInstitute`THVMLink`ATP`Private`shortTerm["u" <> ToString[i]], 1},
                {i, 126}], {d -> {m, 6}}];
        support = <|1 -> {0}, 2 -> {0}, 3 -> {0}, 4 -> {0, 4}, 5 -> {0, 5}, 6 -> {0}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Sort[Last /@ edges], Last /@ path}
    ],
    {{1, 2, 3, 6}, {1, 3, 6, 2}},
    TestID -> "ATPShorten/reclaim-omitted-citation-slots-for-a-cheaper-late-match"
]

VerificationTest[
    Module[{plan, support, choices, solve, answer},
        choices = Flatten[Table[{k + i, k + Mod[i, 25] + 1}, {i, 25}, {k, {0, 25}}], 1];
        support = AssociationMap[{0, #}&, Range[50]];
        plan = WolframInstitute`THVMLink`ATP`Private`shortChoiceComponents[
            WolframInstitute`THVMLink`ATP`Private`shortPathGroupsByCost[choices, support], support];
        solve = WolframInstitute`THVMLink`ATP`Private`shortMixedChoices;
        answer = solve[plan, support, Length, 4];
        {solve[plan, support, Length, 3], ListQ[answer] && Length[Union[First[answer]]] === 26 &&
            And @@ MapThread[MemberQ, {choices, First[answer]}]}
    ],
    {None, True},
    TestID -> "ATPShorten/split-independent-odd-cycles-within-one-cut-budget"
]

VerificationTest[
    Module[{plan, support, choices, solve, answer},
        choices = Join[Table[{i, Mod[i, 25] + 1}, {i, 25}],
            Table[{25 + i, 26 + Mod[i, 26]}, {i, 26}]];
        support = AssociationMap[{0, #}&, Range[51]];
        plan = WolframInstitute`THVMLink`ATP`Private`shortChoiceComponents[
            WolframInstitute`THVMLink`ATP`Private`shortPathGroupsByCost[choices, support], support];
        solve = WolframInstitute`THVMLink`ATP`Private`shortMixedChoices;
        answer = solve[plan, support, Length, 3];
        {solve[plan, support, Length, 2], ListQ[answer] && Length[Union[First[answer]]] === 26 &&
            And @@ MapThread[MemberQ, {choices, First[answer]}]}
    ],
    {None, True},
    TestID -> "ATPShorten/spend-one-leaf-on-a-bipartite-citation-component"
]

VerificationTest[
    Module[{routes, edges, support, paths, path, replay},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{Sort[{i, u[i, j]}], If[j === 1, i, 20]},
            {Sort[{u[i, j], i + 1}], 0}}, {i, 12}, {j, 2}], 2];
        edges = Join[{{Sort[{a, 1}], 0}}, edges, {{Sort[{13, z}], 0}}];
        support = AssociationMap[{0, #}&, Range[12]];
        support[0] = {0};
        support[20] = {0, 20, 21};
        paths = routes[{a, z}, edges, support];
        If[ ! ListQ[paths], Return[None]];
        path = First[paths];
        replay = MapThread[{Sort[{#1, First[#2]}], Last[#2]}&, {Most[Prepend[First /@ path, a]], path}];
        {Length[path], Union[Last /@ path], Last[First /@ path], ContainsAll[edges, replay]}
    ],
    {26, {0, 20}, z, True},
    TestID -> "ATPShorten/price-serial-path-blocks-with-shared-citations"
]

VerificationTest[
    Module[{blocks, edges, support, labels, graph, score, price, paths, exhaustive, best, chosen},
        blocks = WolframInstitute`THVMLink`ATP`Private`shortBlockRoutes;
        edges = Flatten[Table[{{Sort[{i, u[i, j]}], 2 i + j},
            {Sort[{u[i, j], i + 1}], 0}}, {i, 5}, {j, 2}], 2];
        edges = Join[edges, {{Sort[{1, u[1, 2]}], 13}, {Sort[{u[3, 1], 4}], 14}}];
        support = AssociationMap[{0, Mod[#, 4] + 1, # + 6}&, Range[3, 14]];
        support[0] = {0};
        support[13] = {0, 3};
        support[4] = {0, 5, 6};
        labels = GroupBy[edges, First -> Last];
        graph = Graph[UndirectedEdge @@@ Keys[labels]];
        price[rows_] := Length[rows] + Total[rows]/1000;
        score[ids_] := price[Union @@ (support /@ ids)];
        paths = FindPath[graph, 1, 6, Infinity, All];
        exhaustive = Catenate[Tuples[labels /@ (Sort /@ Partition[#, 2, 1])]& /@ paths];
        best = Min[score /@ exhaustive];
        chosen = Last /@ First[blocks[{6, 1}, graph, labels, support, price]];
        {MemberQ[exhaustive, Reverse[chosen]], score[chosen] === best, MemberQ[chosen, 13]}
    ],
    {True, True, True},
    TestID -> "ATPShorten/compare-serial-block-selection-with-exhaustive-parallel-citations"
]

VerificationTest[
    Module[{routes, edges, support, paths, path, cost, test},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{{i, i + 1}, i}, {Sort[{i, u[i]}], 20},
            {Sort[{u[i], i + 1}], 0}}, {i, 9}], 1];
        support = AssociationMap[{0, 2 #, 2 # + 1}&, Range[9]];
        support[0] = {0};
        cost[set_] := Length[set] + Count[set, _?OddQ]/100;
        test[n_] := (
            support[20] = Prepend[30 + Range[n], 0];
            paths = routes[{1, 10}, edges, support, cost];
            If[ ! ListQ[paths], None,
                path = First[paths];
                {Length[path], Union[Last /@ path]}]
        );
        {test[3], test[12]}
    ],
    {{18, {0, 20}}, {9, Range[9]}},
    TestID -> "ATPShorten/charge-extra-rewrites-in-unequal-serial-blocks"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges[n_] := Flatten[Table[{{Sort[{i, u[i, j]}], j}, {Sort[{u[i, j], i + 1}], 0}},
            {i, 2}, {j, n}], 2];
        support = AssociationMap[{0, #}&, Range[33]];
        support[0] = {0};
        support[17] = {0};
        paths = routes[{1, 3}, edges[32], support];
        {If[ListQ[paths], Last /@ First[paths], None], routes[{1, 3}, edges[33], support],
            ListQ[routes[{1, 3}, edges[7], support]]}
    ],
    {{17, 0, 17, 0}, None, True},
    TestID -> "ATPShorten/add-exclusive-branch-bounds-inside-serial-blocks"
]

VerificationTest[
    Module[{routes, edges, support, paths, path},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Flatten[Table[{{Sort[{i, u[i, j]}], 0}, {Sort[{u[i, j], i + 1}], 0}},
            {i, 7}, {j, 2}], 2], Flatten[Table[{{i, i + 1}, j}, {i, 8, 24}, {j, {i, 30}}], 1]];
        support = AssociationMap[{0, #}&, Range[8, 24]];
        support[0] = {0};
        support[30] = {0, 30, 31};
        paths = routes[{1, 25}, edges, support];
        If[ ! ListQ[paths], Return[None]];
        path = First[paths];
        {Length[path], Take[path, -17] === Table[{i, 30}, {i, 9, 25}]}
    ],
    {31, True},
    TestID -> "ATPShorten/factor-serial-bridge-citations-without-expanding-tuples"
]

VerificationTest[
    Module[{routes, edges, support, paths, path, chain},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        chain = Partition[Range[1, 13], 2, 1];
        edges = Join[Flatten[Table[{chain[[i]], j}, {i, 12}, {j, {i, 12 + i}}], 1],
            {{{1, 13}, 30}}, Flatten[Table[{{Sort[{i, u[i, j]}], 0},
                {Sort[{u[i, j], i + 1}], 0}}, {i, 13, 19}, {j, 2}], 2]];
        support = Join[<|0 -> {0}, 30 -> Range[0, 20]|>, AssociationMap[{0, 1}&, Range[12]],
            AssociationMap[{0, 2, 3}&, Range[13, 24]]];
        paths = routes[{1, 20}, edges, support];
        If[ ! ListQ[paths], Return[None]];
        path = First[paths];
        {Length[path], Take[Last /@ path, 12]}
    ],
    {26, Range[12]},
    TestID -> "ATPShorten/group-identical-parent-choices-within-a-serial-route"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Table[{{1, 2}, i}, {i, 256}], Flatten[Table[{{Sort[{i, u[i, j]}], 0},
            {Sort[{u[i, j], i + 1}], 0}}, {i, 2, 8}, {j, 2}], 2]];
        support = AssociationMap[{0, 1}&, Range[256]];
        support[0] = {0};
        paths = routes[{1, 9}, edges, support];
        If[ListQ[paths], {Length[First[paths]], First[First[paths]]}, None]
    ],
    {15, {2, 1}},
    TestID -> "ATPShorten/discount-duplicate-citations-before-debiting-a-serial-budget"
]

VerificationTest[
    Module[{routes, edges, support, paths, chain},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        chain = Flatten[Table[{{Sort[{i, u[i, j]}], j}, {Sort[{u[i, j], i + 1}], 0}},
            {i, 40}, {j, 2}], 2];
        edges = Join[chain, {{{41, 42}, 3}, {{41, 42}, 4}}];
        support = <|0 -> {0}, 1 -> {0, 1}, 2 -> {0, 2}, 3 -> {0, 2, 3}, 4 -> {0, 2, 4}|>;
        paths = routes[{1, 42}, edges, support];
        If[ ! ListQ[paths], Return[None]];
        {Most[First[paths]] === Flatten[Table[{{u[i, 2], 2}, {i + 1, 0}}, {i, 40}], 1],
            routes[{1, 41}, chain, support]}
    ],
    {True, None},
    TestID -> "ATPShorten/reuse-mandatory-bridge-parents-on-shortest-block-paths"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Flatten[Table[{{Sort[{i, u[i, j]}], If[i === 40, 2, j]},
            {Sort[{u[i, j], i + 1}], 0}}, {i, 40}, {j, 2}], 2];
        support = <|0 -> {0}, 1 -> {0, 1}, 2 -> {0, 2}|>;
        paths = routes[{1, 41}, edges, support, Length, {0, 2}];
        If[ListQ[paths], Last /@ First[paths], None]
    ],
    Flatten[ConstantArray[{2, 0}, 40]],
    TestID -> "ATPShorten/reuse-unavoidable-distance-layer-citations-across-blocks"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Flatten[Table[{{i, i + 1}, j}, {i, 9}, {j, {i, 10 + i}}], 1],
            {{{10, 11}, 20}, {{1, 11}, 21}, {{11, 12}, 22}},
            Flatten[Table[{{Sort[{i, u[i, j]}], 0}, {Sort[{u[i, j], i + 1}], 0}},
                {i, 12, 18}, {j, 2}], 2]];
        support = AssociationMap[{0, #}&, Range[20]];
        support[0] = {0};
        support[21] = Range[0, 30];
        support[22] = Range[0, 9];
        paths = routes[{1, 19}, edges, support];
        If[ListQ[paths], Take[Last /@ First[paths], 11], None]
    ],
    Join[Range[9], {20, 22}],
    TestID -> "ATPShorten/discount-bridge-parents-before-local-citation-expansion"
]

VerificationTest[
    Module[{routes, edges, support, paths},
        routes = WolframInstitute`THVMLink`ATP`Private`shortSparseRoutes;
        edges = Join[Table[{{1, 2}, i}, {i, 8}], Flatten[Table[
            {{Sort[{i, u[i, j]}], 0}, {Sort[{u[i, j], i + 1}], 0}}, {i, 2, 7}, {j, 2}], 2]];
        support = AssociationMap[Prepend[Range[4 # - 3, 4 #], 0]&, Range[8]];
        support[0] = {0};
        support[7] = {0, 27};
        paths = routes[{1, 8}, edges, support];
        If[ListQ[paths], {Length[paths], Last /@ First[paths]}, None]
    ],
    {1, Prepend[ConstantArray[0, 12], 7]},
    TestID -> "ATPShorten/share-bridge-selection-when-parallel-assignments-overflow"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(a)"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"f(X)", "q(X)"}),
            3 -> (term /@ {"q(X)", "h(X)"}), 4 -> (term /@ {"h(X)", "u(X,Y)"}),
            5 -> (term /@ {"g(X)", "v(X,Y)"})|>;
        Table[{bridge[p, axioms, 3, 3, 2], Last /@ bridge[p, axioms, 3, 3, 3]},
            {p, {goal, Reverse[goal]}}]
    ],
    {{None, {1, 2, 3}}, {None, {3, 2, 1}}},
    TestID -> "ATPShorten/connect-concrete-edits-inside-full-mixed-frontiers"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"p(g(a))", "p(h(a))"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"f(X)", "q(X)"}),
            3 -> (term /@ {"q(X)", "h(X)"}), 4 -> (term /@ {"h(X)", "u(X)"})|>;
        Table[Table[Last /@ bridge[p, axioms, 3, n, 3], {n, {2, 3}}],
            {p, {goal, Reverse[goal]}}]
    ],
    {{{1, 2, 3}, {1, 2, 3}}, {{3, 2, 1}, {3, 2, 1}}},
    TestID -> "ATPShorten/connect-concrete-goal-edits-with-one-or-both-tables-full"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, nest},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        nest[x_] := Nest["p(" <> # <> ")"&, x, 8];
        goal = term /@ (nest /@ {"g(a)", "h(a)"});
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"f(X)", "q(X)"}),
            3 -> (term /@ {"q(X)", "h(X)"})|>;
        {Last /@ bridge[goal, axioms, 10, 2, 3],
            bridge[ReplacePart[goal, 2 -> term[nest["h(b)"]]], axioms, 10, 2, 3]}
    ],
    {{1, 2, 3}, None},
    TestID -> "ATPShorten/match-concrete-middle-below-indexed-positions"
]

VerificationTest[
    Module[{nest, terms, extra},
        nest[x_] := Nest["p(" <> # <> ")"&, x, 8];
        terms = {nest["g(a)"], "u", "v", "w", "z", nest["h(a)"]};
        extra = {"g(X) = f(X)", "f(X) = q(X)", "q(X) = h(X)"};
        shortenTraceFixture[#, extra, 2, Automatic, "StateLimit" -> 3, "TermLimit" -> 10,
            MaxIterations -> 1, TimeConstraint -> 0]& /@ {terms, Reverse[terms]}
    ],
    {{5, 3}, {5, 3}},
    TestID -> "ATPShorten/replay-deep-concrete-joins-in-both-trace-directions"
]

VerificationTest[
    Module[{term, join, terms, axioms, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        terms = term /@ {"s", "p(g(a))", "u", "v", "w", "x", "y", "p(h(a))", "t"};
        axioms = AssociationThread[Range[5],
            Partition[term /@ {"g(X)", "f(X)", "k(X)", "m(X)", "q(X)", "h(X)"}, 2, 1]];
        edges[n_] := join[First[terms], {#, 0}& /@ Rest[terms], axioms, 3, n, 2];
        {edges[2], Sort[Last /@ edges[3]], Sort[Last /@ edges[20]]}
    ],
    {{}, {1, 2, 3, 4, 5}, {1, 2, 3, 4, 5}},
    TestID -> "ATPShorten/connect-full-concrete-second-frontiers-with-one-middle-axiom"
]

VerificationTest[
    With[{terms = {"p(g(a))", "u", "v", "w", "y", "z", "p(h(a))"},
        extra = {"g(X) = f(X)", "f(X) = k(X)", "k(X) = m(X)", "m(X) = q(X)", "q(X) = h(X)"}},
        Table[shortenTraceFixture[p, extra, 2, Automatic, "StateLimit" -> n, MaxIterations -> 1,
            TimeConstraint -> 0], {p, {terms, Reverse[terms]}}, {n, {5, 20}}]
    ],
    ConstantArray[{6, 5}, {2, 2}],
    TestID -> "ATPShorten/replay-five-step-concrete-goal-join-with-spare-states"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"p(a,r(g(a)))", "p(a,r(h(a)))"};
        axioms = AssociationMap[term /@ {"g(X)", "u" <> ToString[#] <> "(X)"}&, Range[20]];
        Do[axioms[30 + i] = term /@ {"h(X)", "v" <> ToString[i] <> "(X)"}, {i, 20}];
        axioms[21] = term /@ {"g(X)", "f(X)"};
        axioms[22] = term /@ {"f(X)", "q(X)"};
        axioms[23] = term /@ {"q(X)", "h(X)"};
        Table[Last /@ bridge[p, axioms, 5, 22, 3], {p, {goal, Reverse[goal]}}]
    ],
    {{21, 22, 23}, {23, 22, 21}},
    TestID -> "ATPShorten/filter-concrete-decoys-under-shared-context-before-truncation"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"p(g(a))", "p(h(a))"};
        axioms = <|1 -> term /@ {"g(X)", "f(X)"}, 2 -> term /@ {"p(f(X))", "p(q(X))"},
            3 -> term /@ {"q(X)", "h(X)"}|>;
        Do[axioms[i] = term /@ {"g(X)", "u" <> ToString[i] <> "(X)"}, {i, 4, 20}];
        Last /@ bridge[goal, axioms, 4, 19, 3]
    ],
    {1, 2, 3},
    TestID -> "ATPShorten/preserve-root-rewrites-when-concrete-arguments-disagree"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, nest},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        nest[x_] := term[Nest["p(" <> # <> ")"&, x, 7]];
        axioms = AssociationMap[{First[goal], nest["f(l" <> ToString[#] <> ",X)"]}&, Range[33]];
        Do[axioms[i + 33] = {Last[goal], nest["f(r" <> ToString[i] <> ",Y)"]}, {i, 33}];
        axioms[67] = {Last[goal], nest["f(l33,b)"]};
        Table[Last /@ bridge[p, axioms, 11, 40], {p, {goal, Reverse[goal]}}]
    ],
    {{33, 67}, {67, 33}},
    TestID -> "ATPShorten/use-spare-index-positions-below-six-common-heads"
]

VerificationTest[
    Module[{term, goal, axioms, bridge, nest},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        nest[x_] := term[Nest["p(" <> # <> ")"&, x, 6]];
        axioms = AssociationMap[{First[goal], nest["f(X,X,l" <> ToString[#] <> ")"]}&, Range[33]];
        Do[axioms[i + 33] = {Last[goal], nest["f(r" <> ToString[i] <> ",d,Y)"]}, {i, 33}];
        axioms[67] = {Last[goal], nest["f(a,a,l33)"]};
        Table[Last /@ bridge[p, axioms, 11, 40], {p, {goal, Reverse[goal]}}]
    ],
    {{33, 67}, {67, 33}},
    TestID -> "ATPShorten/reject-deep-repeated-variable-conflicts-before-pair-budget"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ",Y)"]}&, Range[33]];
        axioms[34] = {First[goal], term["f(X,Y,k,X)"]};
        Do[axioms[i + 34] = {Last[goal], term["f(r" <> ToString[i] <> ",d,Z,b)"]}, {i, 33}];
        axioms[68] = {Last[goal], term["f(a,a,l33,c)"]};
        Table[Last /@ bridge[p, axioms, 6, 40], {p, {goal, Reverse[goal]}}]
    ],
    {{33, 68}, {68, 33}},
    TestID -> "ATPShorten/check-alternative-repeated-variable-patterns-within-a-head"
]

VerificationTest[
    Module[{node, var, filter, a, b, x, y, z, edits, other, triple},
        node = WolframInstitute`THVMLink`ATP`Private`proofCheckNode;
        var = WolframInstitute`THVMLink`ATP`Private`proofCheckVariable;
        filter = WolframInstitute`THVMLink`ATP`Private`shortSharedFilter;
        {a, b} = node[#, {}]& /@ {"a", "b"};
        {x, y, z} = var["left", #]& /@ Range[3];
        triple[u_, v_, w_] := node["f", {u, v, w}];
        edits = Append[Table[{triple[a, b, b], i}, {i, 33}], {triple[a, b, a], 34}];
        other = Append[Table[{triple[x, x, y], i}, {i, 33}], {triple[x, y, x], 34}];
        {Last /@ filter[edits, other], filter[edits, Append[other, {triple[x, y, z], 35}]] === edits}
    ],
    {{34}, True},
    TestID -> "ATPShorten/retain-second-equality-pattern-and-unrestricted-partner"
]

VerificationTest[
    Module[{node, var, filter, a, b, x, y, z, edits, other, tuple},
        node = WolframInstitute`THVMLink`ATP`Private`proofCheckNode;
        var = WolframInstitute`THVMLink`ATP`Private`proofCheckVariable;
        filter = WolframInstitute`THVMLink`ATP`Private`shortSharedFilter;
        {a, b} = node[#, {}]& /@ {"a", "b"};
        {x, y, z} = var["left", #]& /@ Range[3];
        tuple[u_, v_, w_] := node["f", {a, a, u, v, w}];
        edits = Append[Table[{tuple[a, b, b], i}, {i, 33}], {tuple[a, b, a], 34}];
        other = Append[Table[{node["f", {x, x, y, y, z}], i}, {i, 33}],
            {node["f", {x, x, y, z, y}], 34}];
        Last /@ filter[edits, other]
    ],
    {34},
    TestID -> "ATPShorten/check-alternative-equalities-after-shared-constraints"
]

VerificationTest[
    With[{extra = Join[
        Table["g(a) = f(X,X,l" <> ToString[i] <> ",Y)", {i, 33}],
        {"g(a) = f(X,Y,k,X)"},
        Table["h(b) = f(r" <> ToString[i] <> ",d,Z,b)", {i, 33}],
        {"h(b) = f(a,a,l33,c)"}]},
        shortenTraceFixture[{"g(a)", "u", "v", "h(b)"}, extra, 1, Automatic,
            MaxIterations -> 1, TimeConstraint -> 0]
    ],
    {3, 2},
    TestID -> "ATPShorten/replay-alternative-equality-match-through-file-interface"
]

VerificationTest[
    Module[{term, goal, axioms, bridge},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        bridge = WolframInstitute`THVMLink`ATP`Private`shortBridge;
        goal = term /@ {"g(a)", "h(b)"};
        axioms = AssociationMap[{First[goal], term["f(X,X,l" <> ToString[#] <> ",Y)"]}&, Range[33]];
        axioms[34] = {First[goal], term["f(X,Y,k,v)"]};
        Do[axioms[i + 34] = {Last[goal], term["f(r" <> ToString[i] <> ",d,Z,b)"]}, {i, 33}];
        axioms[68] = {Last[goal], term["f(a,a,l33,c)"]};
        Table[Last /@ bridge[p, axioms, 6, 40], {p, {goal, Reverse[goal]}}]
    ],
    {{33, 68}, {68, 33}},
    TestID -> "ATPShorten/recheck-equalities-after-an-unrestricted-partner-is-excluded"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos, path, chain},
        goal = {g[a], h[a]};
        pairs = Partition[{g[x_], f[x_], k[x_], m[x_], n[x_], r[x_], h[x_]}, 2, 1];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
            {goal}, rules, {{f[a], r[a]}}, True];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
        If[path === $Failed, Return[None]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        Lookup[chain, "RuleIdx"]
    ],
    {1, 3, 5, 7, 9, 11},
    TestID -> "ATPShorten/expand-through-first-steps-already-present-in-object-samples"
]

VerificationTest[
    Module[{pairs, goal, rules, graph, pos},
        goal = {g[a], h[a]};
        pairs = Join[Partition[{g[x_], f[x_], k[x_], m[x_], n[x_], r[x_], h[x_]}, 2, 1],
            Table[{g[a], u[i]}, {i, 63}], Table[{h[a], v[i]}, {i, 63}]];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
            {goal}, rules, {{f[a], r[a]}}, True];
        GraphDistance[graph, Sequence @@ goal]
    ],
    6,
    TestID -> "ATPShorten/charge-only-new-object-roots-against-next-expansion"
]

VerificationTest[
    Module[{terms, goal, axioms, pairs, rules, chain, data, original, result, score, valid},
        terms = {g[a], f[a], u, v, w, z, r[a], h[a]};
        goal = {First[terms], Last[terms]};
        axioms = Join[Equal @@@ Partition[terms, 2, 1],
            ForAll[x, #]& /@ (Equal @@@ Partition[{f[x], k[x], m[x], q[x], r[x]}, 2, 1])];
        pairs = Partition[WolframInstitute`THVMLink`ATP`Private`kbcAxiomSides[axioms], 2];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", i}, {i, Length[pairs]}]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[{#, {}}& /@ Rest[terms], goal, rules];
        data = WolframInstitute`THVMLink`ATP`Private`assembleDataset[pairs, goal, chain, rules];
        original = ProofObject["EquationalLogic", Equal @@ goal, axioms,
            <|"Variables" -> {x}, "Constants" -> {}, "Proof" -> data|>];
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        result = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            TShortenProof[original, TimeConstraint -> 3]];
        {valid[original], First[score[original]], valid[result], First[score[result]],
            result[[2]] === original[[2]] && result[[3]] === original[[3]]}
    ],
    {True, 7, True, 6, True},
    TestID -> "ATPShorten/replay-object-shortcut-using-two-known-first-steps"
]

VerificationTest[
    Module[{terms, pairs, goal, rules, graph, pos, path, chain},
        terms = {g[a], f[a], k[a], u, v, w, z, n[a], r[a], h[a]};
        goal = {First[terms], Last[terms]};
        pairs = Join[Partition[terms, 2, 1],
            Partition[{k[x_], i[x_], j[x_], l[x_], n[x_]}, 2, 1]];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
            {goal}, rules, {}, True];
        path = WolframInstitute`THVMLink`ATP`Private`shortGroundSteps[graph, First[goal], Last[goal], pos];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules];
        Lookup[chain, "RuleIdx"]
    ],
    {1, 3, 19, 21, 23, 25, 15, 17},
    TestID -> "ATPShorten/spend-spare-object-expansions-inside-an-existing-proof"
]

VerificationTest[
    Module[{terms, pairs, goal, rules, graph, pos},
        terms = {g[a], f[a], k[a], u, v, w, z, n[a], r[a], h[a]};
        goal = {First[terms], Last[terms]};
        pairs = Join[Partition[terms, 2, 1],
            Partition[{k[x_], i[x_], j[x_], l[x_], n[x_]}, 2, 1], {{k[x_], j1[x_]}}];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        Table[
            {graph, pos} = WolframInstitute`THVMLink`ATP`Private`shortGroundGraph[pairs,
                {p}, rules, {}, True, <||>, 2];
            {GraphDistance[graph, Sequence @@ p], VertexQ[graph, j1[a]]},
            {p, {goal, Reverse[goal]}}
        ]
    ],
    {{8, False}, {8, False}},
    TestID -> "ATPShorten/share-two-spare-object-states-across-interior-vertices"
]

VerificationTest[
    Module[{pairs, goal, rules, build, path, reverse, left, right},
        goal = {p[a, d], q[c, f[a, b]]};
        pairs = {{f[x_, y_], x_}, {p[x_, y_], q[c, x_]}, {p[x_, y_], q[c, y_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = {{p[f[a, b], d], {1}}, {Last[goal], {}}};
        reverse = {{p[f[a, b], d], {}}, {First[goal], {1}}};
        left = build[path, goal, rules, {1, 2}];
        right = build[reverse, Reverse[goal], rules, {2, 1}];
        If[MemberQ[{left, right}, $Failed], Return[None]];
        {Lookup[left, "RuleIdx"], Lookup[left, "Position"], Lookup[right, "RuleIdx"],
            Lookup[right, "Position"], Last[left]["NewExpr"], build[path, goal, rules, {1, 3}]}
    ],
    {{3, 1}, {{1}, {2, 2}}, {1, 3}, {{1, 2}, {2}}, Inactive[Equal][q[c, a], q[c, a]], $Failed},
    TestID -> "ATPShorten/replay-a-nested-edit-after-its-argument-moves"
]

VerificationTest[
    Module[{pairs, rules, test},
        pairs = {{f[x_, y_], x_}, {p[x_, y_], x_}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        test[wrap_, pos_] := Module[{goal, path, chain},
            goal = {wrap[p[a, d]], wrap[f[a, b]]};
            path = {{wrap[p[f[a, b], d]], Append[pos, 1]}, {Last[goal], pos}};
            chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules, {1, 2}];
            If[ListQ[chain], Lookup[chain, "Position"], None]
        ];
        {test[Identity, {}], test[q[c, #]&, {2}]}
    ],
    {{{1}, {2}}, {{1, 2}, {2, 2}}},
    TestID -> "ATPShorten/move-an-inner-rewrite-to-the-root-of-a-projection"
]

VerificationTest[
    Module[{pairs, goal, rules, build, path, reverse, left, right},
        goal = {p[a, a, d], q[f[a, b]]};
        pairs = {{f[x_, y_], x_}, {p[x_, x_, y_], q[x_]}, {p[x_, y_, z_], q[z_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = {{p[f[a, b], a, d], {1}}, {p[f[a, b], f[a, b], d], {2}}, {Last[goal], {}}};
        reverse = {{path[[2, 1]], {}}, {path[[1, 1]], {2}}, {First[goal], {1}}};
        left = build[path, goal, rules, {1, 1, 2}];
        right = build[reverse, Reverse[goal], rules, {2, 1, 1}];
        If[MemberQ[{left, right}, $Failed], Return[None]];
        {Lookup[left, "RuleIdx"], Lookup[right, "RuleIdx"], Last[left]["NewExpr"],
            build[path, goal, rules, {1, 1, 3}]}
    ],
    {{3, 1}, {1, 3}, Inactive[Equal][q[a], q[a]], $Failed},
    TestID -> "ATPShorten/collapse-repeated-argument-edits-across-an-enclosing-rewrite"
]

VerificationTest[
    Module[{pairs, goal, rules, path, chain, build},
        goal = {s, t};
        pairs = {{s, p[a, a, a, d]}, {f[x_, y_], x_}, {p[x_, x_, x_, y_], q[x_]}, {t, q[f[a, b]]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = {{p[a, a, a, d], {}}, {p[f[a, b], a, a, d], {1}},
            {p[f[a, b], f[a, b], a, d], {2}}, {p[f[a, b], f[a, b], f[a, b], d], {3}},
            {q[f[a, b]], {}}, {t, {}}};
        chain = build[path, goal, rules, {1, 2, 2, 2, 3, 4}];
        If[chain === $Failed, Return[None]];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"], Last[chain]["NewExpr"],
            build[path, goal, rules, {1, 2, 2, 2, 3, 1}]}
    ],
    {{1, 5, 7, 3}, {{1}, {1}, {2}, {2, 1}}, Inactive[Equal][q[a], q[a]], $Failed},
    TestID -> "ATPShorten/preserve-citations-around-a-four-to-two-argument-shortcut"
]

VerificationTest[
    Module[{pairs, goal, rules, path, chain, build},
        goal = {p[a, a], q[b]};
        pairs = {{a, b}, {p[x_, x_], q[x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        build = WolframInstitute`THVMLink`ATP`Private`shortGroundChain;
        path = {{p[b, a], {1}}, {p[b, b], {2}}, {q[b], {}}};
        chain = build[path, goal, rules, {1, 1, 2}];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"], Last[chain]["NewExpr"],
            Length[build[path, goal, rules, {1, 1, 2}, False]]}
    ],
    {{3, 1}, {{1}, {1, 1}}, Inactive[Equal][q[b], q[b]], 3},
    TestID -> "ATPShorten/collapse-repeated-arguments-on-a-forward-replayable-path"
]

VerificationTest[
    Module[{goal, pairs, rules, path, chain},
        goal = {p[a, a], q[b, b]};
        pairs = {{a, b}, {p[x_, x_], q[b, x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        path = {{p[b, a], {1}}, {p[b, b], {2}}, {q[b, b], {}}};
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules, {1, 1, 2}];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"], Last[chain]["NewExpr"]}
    ],
    {{3, 1}, {{1}, {1, 2}}, Inactive[Equal][q[b, b], q[b, b]]},
    TestID -> "ATPShorten/skip-a-fixed-copy-before-the-carried-argument"
]

VerificationTest[
    Module[{goal, pairs, rules, path, chain, tail},
        tail[i_] := If[EvenQ[i], h[t[i]], h[g[t[i]]]];
        goal = {r[p[a, a], tail[0]], r[q[b], tail[12]]};
        pairs = Join[{{a, b}, {p[x_, x_], q[x_]}}, Table[
            If[OddQ[i], {tail[i - 1], tail[i]}, {g[t[i - 1]], t[i]}], {i, 12}]];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        path = Join[{{r[p[b, a], tail[0]], {1, 1}}, {r[p[b, b], tail[0]], {1, 2}},
            {r[q[b], tail[0]], {1}}}, Table[{r[q[b], tail[i]], If[OddQ[i], {2}, {2, 1}]}, {i, 12}]];
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules,
            Join[{1, 1, 2}, Range[3, 14]]];
        {Length[chain], Take[Lookup[chain, "RuleIdx"], 2], Last[chain]["NewExpr"] ===
            Inactive[Equal][Last[goal], Last[goal]]}
    ],
    {14, {3, 1}, True},
    TestID -> "ATPShorten/keep-replay-budget-across-unrelated-nested-steps"
]

VerificationTest[
    Module[{pairs, goal, rules, path, chain},
        goal = {r[p[a, a], p[a, a]], r[q[b], q[b]]};
        pairs = {{a, b}, {p[x_, x_], q[x_]}};
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        path = {{r[p[b, a], p[a, a]], {1, 1}}, {r[p[b, b], p[a, a]], {1, 2}},
            {r[q[b], p[a, a]], {1}}, {r[q[b], p[b, a]], {2, 1}},
            {r[q[b], p[b, b]], {2, 2}}, {Last[goal], {2}}};
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules, {1, 1, 2, 1, 1, 2}];
        {Lookup[chain, "RuleIdx"], Lookup[chain, "Position"], Last[chain]["NewExpr"]}
    ],
    {{3, 1, 3, 1}, {{1, 1}, {1, 1, 1}, {1, 2}, {1, 2, 1}},
        Inactive[Equal][r[q[b], q[b]], r[q[b], q[b]]]},
    TestID -> "ATPShorten/collapse-two-disjoint-repeated-argument-runs-in-one-chain"
]

VerificationTest[
    Module[{axioms, pairs, goal, rules, path, chain, data, original, result, score, valid},
        goal = {r[p[a, a], p[a, a]], r[q[b], q[b]]};
        axioms = {a == b, ForAll[x, p[x, x] == q[x]]};
        pairs = Partition[WolframInstitute`THVMLink`ATP`Private`kbcAxiomSides[axioms], 2];
        rules = WolframInstitute`THVMLink`ATP`Private`buildRuleList[pairs,
            Table[{"Axiom", id}, {id, Length[pairs]}]];
        path = {{r[p[b, a], p[a, a]], {1, 1}}, {r[p[b, b], p[a, a]], {1, 2}},
            {r[q[b], p[a, a]], {1}}, {r[q[b], p[b, a]], {2, 1}},
            {r[q[b], p[b, b]], {2, 2}}, {Last[goal], {2}}};
        chain = WolframInstitute`THVMLink`ATP`Private`shortGroundChain[path, goal, rules, Automatic, False];
        data = WolframInstitute`THVMLink`ATP`Private`assembleDataset[pairs, goal, chain, rules];
        original = ProofObject["EquationalLogic", Equal @@ goal, axioms,
            <|"Variables" -> {x}, "Constants" -> {}, "Proof" -> data|>];
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        valid = WolframInstitute`THVMLink`ATP`Private`shortValid;
        result = Block[{WolframInstitute`THVMLink`ATP`Private`atpProveBundle},
            TShortenProof[original, TimeConstraint -> 3]];
        {valid[original], First[score[original]], valid[result], First[score[result]],
            result[[2]] === original[[2]] && result[[3]] === original[[3]]}
    ],
    {True, 6, True, 4, True},
    TestID -> "ATPShorten/verify-repeated-argument-reductions-on-a-native-proof-object"
]

VerificationTest[
    Module[{term, scan, terms, rules, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        scan = WolframInstitute`THVMLink`ATP`Private`shortInterior;
        terms = term /@ {"a", "f(b)", "g(c)"};
        rules = WolframInstitute`THVMLink`ATP`Private`shortRules[Map[term /@ #&,
            <|1 -> {"a", "u"}, 2 -> {"a", "v"}, 3 -> {"f(X)", "m"},
                4 -> {"g(Y)", "m"}, 5 -> {"f(b)", "m"}|>]];
        edges[n_] := scan[terms, rules, 3, {}, <||>, <||>, n];
        {edges[0], Sort[Last /@ edges[1]], Sort[Last /@ edges[2]]}
    ],
    {{}, {3, 4, 5}, {3, 4, 5}},
    TestID -> "ATPShorten/recover-late-interior-meetings-with-parallel-citations"
]

VerificationTest[
    Module[{term, scan, terms, rules, edges},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        scan = WolframInstitute`THVMLink`ATP`Private`shortInterior;
        terms = term /@ {"a", "f(b)", "g(c)"};
        rules = WolframInstitute`THVMLink`ATP`Private`shortRules[Map[term /@ #&,
            <|1 -> {"a", "u"}, 2 -> {"f(X)", "u"}, 3 -> {"f(X)", "m"},
                4 -> {"g(Y)", "m"}, 5 -> {"f(b)", "m"}|>]];
        edges[ts_, n_] := Sort[Last /@ scan[ts, rules, 3, {}, <||>, <||>, n]];
        {edges[terms, 1], edges[Most[terms], 1], edges[terms, 2]}
    ],
    {{1, 2}, {1, 2}, {1, 2, 3, 4, 5}},
    TestID -> "ATPShorten/retain-confirmed-meetings-before-retrying-dropped-terms"
]

VerificationTest[
    Module[{a, b, d, z, m, rules, support, left, right, edges, path},
        {a, b, d, z, m} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@ {"a", "b", "d", "z", "m"};
        rules = Join[{a -> {b, 1}, z -> {d, 2}, b -> {m, 3}},
            Table[d -> {WolframInstitute`THVMLink`ATP`Private`shortTerm["u" <> ToString[i]], 1},
                {i, 160}], {d -> {m, 4}, d -> {m, 5}}];
        support = <|1 -> {0}, 2 -> {0}, 3 -> {0, 3}, 4 -> {0, 4}, 5 -> {0, 3}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 2, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left], Length[right], Sort[Last /@ edges], Last /@ path}
    ],
    {2, 2, {1, 2, 3, 4, 5}, {1, 3, 5, 2}},
    TestID -> "ATPShorten/recover-a-shared-meeting-beyond-the-omitted-edge-table"
]

VerificationTest[
    Module[{a, b, c, d, e, z, m, rules, support, left, right, edges, path},
        {a, b, c, d, e, z, m} = WolframInstitute`THVMLink`ATP`Private`shortTerm /@
            {"a", "b", "c", "d", "e", "z", "m"};
        rules = Join[{a -> {b, 1}, a -> {c, 1}, z -> {d, 2}, z -> {e, 2}, b -> {m, 3}},
            Table[d -> {WolframInstitute`THVMLink`ATP`Private`shortTerm["u" <> ToString[i]], 1},
                {i, 160}], {d -> {m, 4}, e -> {m, 5}}];
        support = <|1 -> {0}, 2 -> {0}, 3 -> {0, 3}, 4 -> {0, 3}, 5 -> {0, 5}|>;
        {left, right, edges} = WolframInstitute`THVMLink`ATP`Private`shortRadii[
            {a, z}, rules, 2, 2, 3, support, Length];
        path = WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, z}, edges, support];
        {Length[left], Length[right], Last /@ path}
    ],
    {3, 3, {1, 3, 4, 2}},
    TestID -> "ATPShorten/retain-distinct-sources-of-late-omitted-terms"
]

Clear[shortenTraceFixture]

VerificationTest[
    Module[{term, path, axioms, edges, join},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        join = WolframInstitute`THVMLink`ATP`Private`shortInteriorBridges;
        path = {term[#], 0}& /@ {"g(a)", "u", "v", "h(a)", "b"};
        axioms = <|1 -> (term /@ {"g(X)", "f(X)"}), 2 -> (term /@ {"h(X)", "f(X)"})|>;
        edges = join[term["a"], path, axioms, 4, 20];
        {edges === {{Sort[term /@ {"g(a)", "f(a)"}], 1},
            {Sort[term /@ {"h(a)", "f(a)"}], 2}}, join[term["a"], path, axioms, 4, 1]}
    ],
    {True, {}},
    TestID -> "ATPShorten/intersect-ground-interior-neighbors"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, lines, result, output},
        path[name_] := FileNameJoin[{dir, name}];
        lines = {"cnf(t0, axiom, f(X,Y) = g(X)", "cnf(t1, axiom, f(X,Y) = h(Y)",
            "cnf(goal_0, negated_conjecture, g(a) != h(b)"};
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ lines], "Text"];
        Export[path["src"], StringJoin[(# <> ", file('in.p')).\n")& /@ Most[lines],
            "cnf(t2, plain, g(X) = h(Y), inference(cp, [status(thm)], [t0, t1])).\n",
            Last[lines], ", file('in.p')).\n",
            "cnf(g0_0, plain, h(b) != h(b), inference(rw, [status(thm)], [goal_0, t2])).\n",
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_0])).\n"], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]]];
        output = If[FileExistsQ[path["out"]], Import[path["out"], "Text"], ""];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], StringCount[output, "inference(cp,"],
            StringCount[output, "inference(rw,"]}
    ],
    {2, 2, 0, 2},
    TestID -> "ATPShorten/prefer-fewer-critical-pairs-at-equal-count"
]

VerificationTest[
    Module[{steps, alternatives, chosen},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {0, 0}},
            3 -> {"rw", {1, 0}}, 4 -> {"rw", {1, 0}}, 5 -> {"rw", {2, 0}}|>;
        alternatives = <|3 -> {{"rw", {2, 0}}}, 4 -> {{"rw", {2, 0}}}|>;
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, {3, 4, 5}];
        Lookup[chosen, {3, 4, 5}]
    ],
    ConstantArray[{"rw", {2, 0}}, 3],
    TestID -> "ATPShorten/retire-shared-parent-with-paired-replacements"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Range[12, 21]},
        steps = AssociationMap[{"axiom", {}}&, Range[0, 9]];
        steps[10] = steps[11] = {"rw", {0, 1}};
        Do[steps[i] = {"rw", {10, i - 12}}, {i, 12, 20}];
        steps[21] = {"rw", {11, 9}};
        alternatives = AssociationMap[{{"rw", {# - 12, 11}}}&, Range[12, 20]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 10, roots];
        Last /@ Lookup[chosen, Most[roots]]
    ],
    Table[{i, 11}, {i, 0, 8}],
    TestID -> "ATPShorten/coordinate-replacements-with-different-free-axioms"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Join[Range[9], Range[12, 21]]},
        steps = Join[<|0 -> {"axiom", {}}|>, AssociationMap[{"rw", {0, 0}}&, Range[11]]];
        Do[steps[i] = {"rw", {10, i - 11}}, {i, 12, 20}];
        steps[21] = {"rw", {11, 0}};
        alternatives = AssociationMap[{{"rw", {# - 11, 11}}}&, Range[12, 20]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        Last /@ Lookup[chosen, Range[12, 20]]
    ],
    Table[{i, 11}, {i, 1, 9}],
    TestID -> "ATPShorten/coordinate-replacements-with-different-required-parents"
]

VerificationTest[
    Module[{steps, choices},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {1, 0}},
            3 -> {"rw", {1, 0}}, 4 -> {"rw", {2, 0}}, 5 -> {"rw", {3, 0}},
            6 -> {"rw", {4, 0}}, 7 -> {"rw", {6, 0}}|>;
        choices = <|6 -> {steps[6], {"rw", {5, 0}}}|>;
        {WolframInstitute`THVMLink`ATP`Private`shortRequired[steps, choices, {7}],
            WolframInstitute`THVMLink`ATP`Private`shortRequired[steps,
                Append[choices, 3 -> {steps[3], {"rw", {0, 0}}}], {7}]}
    ],
    {{0, 1, 6, 7}, {0, 6, 7}},
    TestID -> "ATPShorten/required-ancestors-through-different-intermediate-rows"
]

VerificationTest[
    Module[{steps, choices},
        steps = Join[<|0 -> {"axiom", {}}|>,
            AssociationMap[{"rw", {# - 1, 0}}&, Range[130]]];
        choices = <|129 -> {steps[129], {"rw", {65, 0}}}|>;
        WolframInstitute`THVMLink`ATP`Private`shortRequired[steps, choices, {130}]
    ],
    Join[Range[0, 65], {129, 130}],
    TestID -> "ATPShorten/track-required-ancestors-across-machine-words"
]

VerificationTest[
    Module[{steps, alternatives, chosen, support, edges},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {1, 0}},
            3 -> {"rw", {2, 0}}, 4 -> {"rw", {3, 0}}, 5 -> {"cp", {4, 0}}|>;
        alternatives = <|3 -> {{"rw", {0, 0}}}, 5 -> {{"rw", {4, 0}}}|>;
        {chosen, support} = WolframInstitute`THVMLink`ATP`Private`shortSearchSupport[
            steps, alternatives, 1, {2}];
        edges = Join[{{{a, f}, 5}}, {#, 0}& /@ Partition[{a, b, c, d, e, f}, 2, 1]];
        {chosen[2], chosen[3], chosen[5], support[5],
            WolframInstitute`THVMLink`ATP`Private`shortKnownPath[{a, f}, edges, support]}
    ],
    {{"rw", {1, 0}}, {"rw", {0, 0}}, {"rw", {4, 0}}, {0, 3, 4, 5}, {{f, 5}}},
    TestID -> "ATPShorten/price-unused-lemmas-before-searching-for-a-path"
]

VerificationTest[
    Module[{steps = <|0 -> {"axiom", {}}|>, alternatives = <||>, chosen, roots = {}},
        Do[
            steps[i] = steps[i + 1] = {"rw", {0, 0}};
            steps[i + 2] = steps[i + 3] = {"rw", {i, 0}};
            steps[i + 4] = {"rw", {i + 1, 0}};
            alternatives[i + 2] = alternatives[i + 3] = {steps[i + 4]};
            roots = Join[roots, Range[i + 2, i + 4]],
            {i, 1, 21, 5}
        ];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        Length[WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots]]
    ],
    21,
    TestID -> "ATPShorten/solve-independent-paired-replacements-exactly"
]

VerificationTest[
    Module[{steps, alternatives = <||>, chosen, roots = {}},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}|>;
        Do[
            steps[i] = steps[i + 1] = {"rw", {1, 0}};
            steps[i + 2] = steps[i + 3] = {"rw", {i, 1}};
            alternatives[i + 2] = alternatives[i + 3] = {{"rw", {i + 1, 1}}};
            steps[i + 4] = {"rw", {i + 2, i + 3}};
            steps[i + 5] = {"rw", {i + 1, i + 4}};
            AppendTo[roots, i + 5],
            {i, 2, 26, 6}
        ];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        Length[WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots]]
    ],
    27,
    TestID -> "ATPShorten/separate-independent-choices-under-required-lemmas"
]

VerificationTest[
    Module[{steps, alternatives, chosen},
        steps = Join[<|0 -> {"axiom", {}}, 1 -> {"cp", {0, 0}}|>,
            AssociationMap[{"cp", {1, # - 1}}&, Range[2, 10]]];
        alternatives = AssociationMap[{{"rw", {0, 0}}}&, Range[2, 10]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, Range[2, 10]];
        Union[Lookup[chosen, Range[2, 10]]]
    ],
    {{"rw", {0, 0}}},
    TestID -> "ATPShorten/fallback-for-large-dependency-choice-sets"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Range[12, 21]},
        steps = Join[<|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}|>,
            AssociationMap[{"rw", {1, 0}}&, Range[2, 21]]];
        steps[12] = steps[13] = {"rw", {2, 0}};
        alternatives = AssociationMap[{{"rw", {# - 10, 0}}}&, Range[14, 21]];
        alternatives[12] = alternatives[13] = {{"rw", {1, 0}}};
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots]
    ],
    Join[{0, 1}, Range[12, 21]],
    TestID -> "ATPShorten/coordinate-equivalent-rows-in-greedy-fallback"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Range[12, 21]},
        steps = Join[<|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}|>,
            AssociationMap[{"rw", {1, 0}}&, Range[2, 11]],
            AssociationMap[{"rw", {3, 0}}&, roots]];
        steps[12] = steps[13] = {"rw", {2, 0}};
        alternatives = AssociationMap[{{"rw", {# - 10, 0}}}&, Range[14, 21]];
        alternatives[12] = {{"cp", {3, 0}}};
        alternatives[13] = {{"rw", {3, 0}}};
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots]
    ],
    Join[{0, 1, 3}, Range[12, 21]],
    TestID -> "ATPShorten/retire-a-parent-shared-by-different-inference-choices"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Range[12, 21]},
        steps = Join[<|0 -> {"axiom", {}}|>,
            AssociationMap[{"rw", {0, 0}}&, Range[11]],
            AssociationMap[{"rw", {# - 11, 0}}&, roots]];
        alternatives = AssociationMap[{{"cp", {11, 0}}}&, roots];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots]
    ],
    Join[{0, 11}, Range[12, 21]],
    TestID -> "ATPShorten/share-one-dormant-parent-across-distinct-groups"
]

VerificationTest[
    Module[{steps, alternatives, chosen, roots = Range[16, 25], options, exact, live},
        steps = Join[<|0 -> {"axiom", {}}|>,
            AssociationMap[{"rw", {0, 0}}&, Range[15]],
            AssociationMap[{"rw", {# - 15, 0}}&, roots]];
        alternatives = AssociationThread[roots, {{"rw", #}}& /@ Subsets[Range[11, 15], {2}]];
        options = {Last[steps[#]], Last[First[alternatives[#]]]}& /@ roots;
        exact = Min[Length[DeleteCases[Union @@ #, 0]]& /@ Tuples[options]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            steps, alternatives, 1, roots];
        live = WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots];
        {exact, Length[Complement[live, roots, {0}]], Intersection[live, Range[15]]}
    ],
    {5, 5, Range[11, 15]},
    TestID -> "ATPShorten/coordinate-overlapping-pairs-against-exhaustive-choices"
]

VerificationTest[
    Module[{roots = Range[27, 52], steps, alternatives, chosen, live, left, right},
        steps = Join[<|0 -> {"axiom", {}}|>,
            AssociationMap[{If[OddQ[#], "cp", "rw"], {0, 0}}&, Range[26]]];
        alternatives = <||>;
        Do[
            {left, right} = If[OddQ[i], {i, i + 1}, {Mod[i, 26] + 1, i}];
            steps[26 + i] = {"rw", {left, 0}};
            alternatives[26 + i] = {{If[i == 1, "cp", "rw"], {right, 0}}},
            {i, 26}
        ];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[steps, alternatives, 1, roots];
        live = WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, roots];
        {Intersection[live, Range[26]], Count[chosen /@ live, {"cp", _}]}
    ],
    {Range[2, 26, 2], 1},
    TestID -> "ATPShorten/cut-required-derivations-beyond-the-optional-row-limit"
]

VerificationTest[
    Module[{steps, roots = Range[13, 22], choices, selected, score, exact},
        steps = Join[<|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"cp", {0, 0}}|>,
            AssociationMap[{"rw", {If[OddQ[#], 1, 2], 0}}&, Range[3, 12]],
            AssociationMap[{"rw", {# - 10, 0}}&, roots]];
        choices = AssociationMap[{{If[# == 15, "cp", "rw"], {3 + Mod[# - 12, 10], 0}}}&, roots];
        score[proof_] := WolframInstitute`THVMLink`ATP`Private`shortCharge[proof, Rest[
            WolframInstitute`THVMLink`ATP`Private`shortAncestors[proof, roots]]];
        selected = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[steps, choices, 1, roots];
        exact = Min[score[Join[steps, AssociationThread[roots, #]]]& /@
            Tuples[Table[Prepend[choices[i], steps[i]], {i, roots}]]];
        {score[selected] === exact, score[selected] < score[steps]}
    ],
    {True, True},
    TestID -> "ATPShorten/check-transitive-derivation-cut-against-1024-assignments"
]

VerificationTest[
    Module[{steps, choices, chosen},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"cp", {0, 0}},
            3 -> {"rw", {1, 0}}, 4 -> {"rw", {3, 0}}, 5 -> {"cp", {2, 0}}|>;
        choices = <|4 -> {steps[4], {"cp", {2, 0}}, {"rw", {2, 0}}},
            5 -> {steps[5], {"rw", {3, 0}}}|>;
        chosen = WolframInstitute`THVMLink`ATP`Private`shortDependencyModels[
            steps, choices, Range[5], {0, 4, 5}, {4, 5}, 1];
        {chosen[4], chosen[5],
            WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, {4, 5}]}
    ],
    {{"rw", {2, 0}}, {"cp", {2, 0}}, {0, 2, 4, 5}},
    TestID -> "ATPShorten/satisfy-transitive-parents-and-prefer-rewrite-ties"
]

VerificationTest[
    Module[{bound, variables = {a, b, c, d}, count},
        bound = WolframInstitute`THVMLink`ATP`Private`shortDependencyBound;
        count[score_] := SatisfiabilityCount[bound[variables, 2, score], variables];
        {count[2], count[5/2], count[4], count[9/2], count[7],
            bound[Array[z, 24], 0, 13]}
    ],
    {0, 1, 5, 11, 16, True},
    TestID -> "ATPShorten/bound-sat-rows-with-room-for-critical-pair-ties"
]

VerificationTest[
    Module[{steps, later, ordered, alternatives, chosen, rank},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {1, 0}},
            3 -> {"rw", {2, 0}}, 4 -> {"rw", {3, 0}}, 5 -> {"rw", {0, 0}}|>;
        steps[6] = {"axiom", {}};
        later = <|3 -> {{"rw", {4, 0}}, {"rw", {5, 0}}},
            4 -> {{"rw", {4, 0}}}|>;
        {ordered, alternatives} = WolframInstitute`THVMLink`ATP`Private`shortOrderAlternatives[
            steps, <||>, later];
        rank = AssociationThread[Keys[ordered], Range[Length[ordered]]];
        chosen = WolframInstitute`THVMLink`ATP`Private`shortSelectSteps[
            ordered, alternatives, 1, {4}];
        {rank[6] < rank[5] < rank[3] < rank[4], alternatives,
            WolframInstitute`THVMLink`ATP`Private`shortAncestors[chosen, {4}]}
    ],
    {True, <|3 -> {{"rw", {5, 0}}}|>, {0, 3, 4, 5}},
    TestID -> "ATPShorten/order-later-parents-and-exclude-cyclic-alternatives"
]

VerificationTest[
    Module[{steps, later, ordered, alternatives, rank},
        steps = <|0 -> {"axiom", {}}, 1 -> {"rw", {0, 0}}, 2 -> {"rw", {0, 0}},
            3 -> {"rw", {2, 0}}, 4 -> {"rw", {1, 0}}|>;
        later = <|1 -> {{"rw", {3, 0}}}, 2 -> {{"rw", {4, 0}}}|>;
        Table[
            {ordered, alternatives} =
                WolframInstitute`THVMLink`ATP`Private`shortOrderAlternatives[steps, <||>, alts];
            rank = AssociationThread[Keys[ordered], Range[Length[ordered]]];
            Length[alternatives] === 1 && rank[1] < rank[4] && rank[2] < rank[3] &&
                If[KeyExistsQ[alternatives, 1], rank[3] < rank[1], rank[4] < rank[2]],
            {alts, {later, Reverse[later]}}
        ]
    ],
    {True, True},
    TestID -> "ATPShorten/retain-one-of-two-mutually-cyclic-choices"
]

VerificationTest[
    Module[{dir = CreateDirectory[], file, lines, trace, steps, label, term, text, checked},
        file = FileNameJoin[{dir, "in.p"}];
        lines = {"cnf(t0, axiom, a = b", "cnf(t1, axiom, b = c", "cnf(t2, axiom, c = d",
            "cnf(goal_0, negated_conjecture, a != d"};
        Export[file, StringJoin[(# <> ").\n")& /@ lines], "Text"];
        lines = (# <> ", file('in.p')).")& /@ lines;
        trace = <|"Prefix" -> Most[lines], "Middle" -> {Last[lines]}, "Tail" -> {}|>;
        steps = <|0 -> {"axiom", {}}, 1 -> {"axiom", {}}, 2 -> {"axiom", {}},
            4 -> {"rw", {0, 1}}, 3 -> {"rw", {4, 2}}|>;
        Do[label[i] = "t" <> ToString[i], {i, 0, 2}];
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        text = WolframInstitute`THVMLink`ATP`Private`shortWrite[
            trace, {{term /@ {"d", "d"}, 3}}, Range[0, 4],
            <|4 -> (term /@ {"a", "c"}), 3 -> (term /@ {"a", "d"})|>, steps, 3, label, <||>];
        checked = Catch[
            WolframInstitute`THVMLink`ATP`Private`shortCheckText[
                FileNameJoin[{dir, "checked"}], text]; True,
            WolframInstitute`THVMLink`ATP`Private`shortFail];
        DeleteDirectory[dir, DeleteContents -> True];
        checked
    ],
    True,
    TestID -> "ATPShorten/replay-citations-in-topological-order"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, axioms, goal, step, proof, result, dormant, rows,
        automatic},
        path[name_] := FileNameJoin[{dir, name}];
        axioms = MapIndexed["cnf(t" <> ToString[First[#2]] <> ", axiom, " <> #1&,
            {"a = e", "e = f", "f = g", "g = d", "a = b", "b = c", "c = d"}];
        goal = "cnf(goal_0, negated_conjecture, p(a,a) != p(d,d)";
        Export[path["in.p"], StringJoin[(# <> ").\n")& /@ Append[axioms, goal]], "Text"];
        step[id_, eq_, refs_] := "cnf(" <> id <> ", plain, " <> eq <>
            ", inference(rw, [status(thm)], [" <> refs <> "])).\n";
        proof[rows_] := StringJoin[(# <> ", file('in.p')).\n")& /@ axioms, rows,
            goal, ", file('in.p')).\n",
            step["g0_0", "p(d,a) != p(d,d)", "goal_0, lem"],
            step["g0_1", "p(d,d) != p(d,d)", "g0_0, lem"],
            "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, ",
            "[status(thm)], [g0_1])).\n"];
        rows = {step["l1", "a = f", "t1, t2"], step["l2", "a = g", "l1, t3"],
            step["lem", "a = d", "l2, t4"]};
        Export[path["src"], proof[rows], "Text"];
        Export[path["late"], proof[Append[rows, step["l3", "a = c", "t5, t6"]]], "Text"];
        Export[path["hint"], proof[{step["l3", "a = c", "t5, t6"],
            step["lem", "a = d", "l3, t7"]}], "Text"];
        result = TShortenProof[File[path["src"]], File[path["out"]],
            "Hints" -> {File[path["src"]], File[path["hint"]]}, MaxIterations -> 1];
        dormant = TShortenProof[File[path["late"]], File[path["out2"]], MaxIterations -> 1];
        automatic = TShortenProof[File[path["src"]], File[path["out3"]], MaxIterations -> 1];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["Before"], result["After"], dormant["Before"], dormant["After"],
            automatic["Before"], automatic["After"]}
    ],
    {5, 4, 6, 4, 5, 4},
    TestID -> "ATPShorten/checked-later-parents-precede-generated-reverse-rewrites"
]

VerificationTest[
    Module[{p, rows, step, conclusion, result},
        p = FindEquationalProof[a == c, {a == b, b == c}];
        rows = p[[4, "Proof"]];
        step[n_, statement_, sign_, rule_] := {"SubstitutionLemma", n} ->
            <|"Statement" -> statement, "Proof" -> <|
                "Input" -> {"SubstitutionLemma", n - 1}, "Position" -> {},
                "Construct" -> {"Axiom", 1}, "Orientation" -> sign, "Rule" -> rule,
                "OutputExpression" -> statement, "ConstructSide" -> 1,
                "InputOrientation" -> If[n === 2, -1, 1], "Side" -> 2|>|>;
        conclusion = ReplacePart[Last[rows], {
            {2, "Proof", "Construct"} -> {"SubstitutionLemma", 3},
            {2, "Proof", "Orientation"} -> -1}];
        rows = Join[Most[rows], {step[2, HoldForm[c == b], -1, a -> b],
            step[3, HoldForm[c == a], 1, b -> a], conclusion}];
        p = ReplacePart[p, {4, "Proof"} -> rows];
        result = TShortenProof[p, TimeConstraint -> 0];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[p],
            Length[result[[4, "Proof"]]], WolframInstitute`THVMLink`ATP`Private`shortValid[result]}
    ],
    {True, 5, True},
    TestID -> "ATPShorten/remove-reversed-loop-and-flip-citation"
]

VerificationTest[
    Module[{p, rows, result},
        p = FindEquationalProof[a == c, {a == b, b == c}];
        rows = p[[4, "Proof"]];
        rows = Join[Most[rows], {
            {"Axiom", 3} -> <|"Statement" -> HoldForm[a == c], "Proof" -> <||>|>,
            Last[rows] /. {"SubstitutionLemma", 1} -> {"Axiom", 3}}];
        p = ReplacePart[p, {3 -> {a == b, b == c, a == c}, {4, "Proof"} -> rows}];
        result = TShortenProof[p, TimeConstraint -> 0];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[p],
            WolframInstitute`THVMLink`ATP`Private`shortScore[result],
            WolframInstitute`THVMLink`ATP`Private`shortValid[result]}
    ],
    {True, {1, 3}, True},
    TestID -> "ATPShorten/avoid-reviving-earlier-expensive-lemma"
]

VerificationTest[
    Module[{p, rows, result},
        p = FindEquationalProof[a == c, {a == b, b == c}];
        rows = p[[4, "Proof"]];
        rows = Append[rows, {"Axiom", 3} ->
            <|"Statement" -> HoldForm[c == a], "Proof" -> <||>|>];
        p = ReplacePart[p, {3 -> {a == b, b == c, c == a}, {4, "Proof"} -> rows}];
        result = TShortenProof[p, TimeConstraint -> 0];
        {WolframInstitute`THVMLink`ATP`Private`shortValid[p],
            WolframInstitute`THVMLink`ATP`Private`shortScore[result],
            result[[3]] === p[[3]], WolframInstitute`THVMLink`ATP`Private`shortValid[result]}
    ],
    {True, {1, 3}, True, True},
    TestID -> "ATPShorten/replace-lemma-with-later-reversed-axiom"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, result, trace, hints, disabled, automatic, winner},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(two,axiom,g(X) = h(X)).\n",
            "cnf(three,axiom,h(X) = k(X)).\n",
            "cnf(goal,negated_conjecture,f(a) != k(a)).\n"], "Text"];
        result = TShortenProof[File[path["in.p"]], File[path["out"]], TimeConstraint -> 0];
        trace = WolframInstitute`THVMLink`ATP`Private`shortTrace[Import[path["out"], "Text"]];
        hints = WolframInstitute`THVMLink`ATP`Private`shortFileHints[
            path["in.p"], path["trial"], trace, <||>, 4];
        disabled = WolframInstitute`THVMLink`ATP`Private`shortFileHints[
            path["in.p"], path["trial"], trace, <||>, 0];
        winner = WolframInstitute`THVMLink`ATP`Private`shortBestCertificate[
            <|"Score" -> {100, 0, 0}, "Certificate" -> ""|>, hints];
        automatic = TShortenProof[File[path["in.p"]], File[path["auto"]], TimeConstraint -> 2];
        DeleteDirectory[dir, DeleteContents -> True];
        {result["After"], MatchQ[hints, {__Association}], disabled === {}, automatic["After"],
            WolframInstitute`THVMLink`ATP`Private`shortTrace[winner["Certificate"]] ===
                KeyDrop[winner, "Certificate"]}
    ],
    {3, True, True, 3, True},
    TestID -> "ATPShorten/verify-alternate-native-file-proofs"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, certificate, failed, fallback, lanes = {}},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], "cnf(one,axiom,f(X)=g(X)).\ncnf(q,negated_conjecture,f(a)!=g(a)).\n", "Text"];
        certificate = WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[path["in.p"], "bare", 2];
        Block[{WolframInstitute`THVMLink`ATP`Private`shortLibraryProof},
            WolframInstitute`THVMLink`ATP`Private`shortLibraryProof[_, lane_, _, _] := (
                AppendTo[lanes, lane];
                If[lane === "bare", StringReplace[certificate, "g(a)" -> "k(a)"], certificate]
            );
            failed = TShortenProof[File[path["in.p"]], File[path["bad"]], TimeConstraint -> 0];
            fallback = TShortenProof[File[path["in.p"]], File[path["ok"]], TimeConstraint -> 3]
        ];
        With[{files = FileNameTake /@ FileNames["*", dir]},
            DeleteDirectory[dir, DeleteContents -> True];
            {FailureQ[failed], fallback["After"], MemberQ[lanes, "weighted"], Sort[files]}]
    ],
    {True, 1, True, {"in.p", "ok"}},
    TestID -> "ATPShorten/retry-unverified-library-proof-only-with-search-budget"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, proofs, disabled, search},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(goal,negated_conjecture,f(a) != g(a)).\n"], "Text"];
        search = WolframInstitute`THVMLink`ATP`Private`shortFileHints;
        disabled = search[path["in.p"], path["trial"], None, <||>, 0];
        proofs = search[path["in.p"], path["trial"], None, <||>, 3];
        DeleteDirectory[dir, DeleteContents -> True];
        {disabled, Length[proofs], First[proofs[[1, "Score"]]]}
    ],
    {{}, 1, 1},
    TestID -> "ATPShorten/native-file-portfolio-without-initial-trace"
]

VerificationTest[
    Module[{dir = CreateDirectory[], path, trial},
        path[name_] := FileNameJoin[{dir, name}];
        Export[path["in.p"], StringJoin[
            "cnf(one,axiom,f(X) = g(X)).\n",
            "cnf(two,axiom,g(X) = h(X)).\n",
            "cnf(goal,negated_conjecture,f(a) != h(a)).\n"], "Text"];
        trial = WolframInstitute`THVMLink`ATP`Private`shortNativeTrial[
            path["in.p"], path["trial"], Automatic, 3];
        DeleteDirectory[dir, DeleteContents -> True];
        AssociationQ[trial] && trial["Chain"] =!= {} &&
            WolframInstitute`THVMLink`ATP`Private`shortTrace[trial["Certificate"]] ===
                KeyDrop[trial, "Certificate"]
    ],
    True,
    TestID -> "ATPShorten/replay-native-scheduled-file-proof"
]

VerificationTest[
    Module[{input, proof, trial, ok, wrong, missing, unrelated},
        input = WolframInstitute`THVMLink`ATP`Private`shortInput[StringJoin[
            "cnf(one,axiom,f(X)=g(X)).\ncnf(two,axiom,g(X)=h(X)).\n",
            "cnf(goal,negated_conjecture,f(a)!=h(a)).\n"]];
        proof = StringRiffle[{
            "cnf(c0, plain, f(X0) = g(X0), inference(cnf_transformation, [status(esa)], [f0_sk])).",
            "cnf(c1, plain, g(X0) = h(X0), inference(cnf_transformation, [status(esa)], [f1_sk])).",
            "cnf(p3, plain, f(X0) = h(X0), inference(demodulation, [status(thm)], [c0, c1])).",
            "cnf(c2, plain, f(a) != h(a), inference(cnf_transformation, [status(esa)], [f2_sk])).",
            "cnf(p4, plain, f(a) != f(a), inference(demodulation, [status(thm)], [p3, c2])).",
            "cnf(p5, plain, $false, inference(equality_resolution, [status(thm)], [p4]))."
        }, "\n"];
        trial[text_] := Block[{WolframInstitute`THVMLink`ATP`Private`atpTptpRunText},
            WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[___] :=
                <|"SZS" -> "Theorem", "Proof" -> text|>;
            WolframInstitute`THVMLink`ATP`Private`shortNativeTrial[input, "trial", Automatic, 3]
        ];
        ok = trial[proof];
        wrong = trial[StringReplace[proof, "f(X0) = h(X0)" -> "f(X0) = h(a)"]];
        missing = trial[StringReplace[proof, "[p3, c2]" -> "[p9, c2]"]];
        unrelated = trial[StringReplace[proof, "g(X0) = h(X0)" -> "f(X0) = h(X0)"]];
        {If[AssociationQ[ok], {First[ok["Score"]], Length[ok["Chain"]]}],
            FailureQ[wrong], FailureQ[missing], FailureQ[unrelated]}
    ],
    {{2, 1}, True, True, True},
    TestID -> "ATPShorten/replay-scheduled-demodulation-and-reject-invalid-parents"
]

VerificationTest[
    Module[{input, proof, trial, ok, wrong, missing, unrelated, wrongSource, mixed},
        input = WolframInstitute`THVMLink`ATP`Private`shortInput[StringJoin[
            "cnf(one,axiom,f(X)=g(X)).\ncnf(two,axiom,g(X)=h(X)).\n",
            "cnf(goal,negated_conjecture,f(a)!=h(a)).\n"]];
        proof = StringRiffle[{
            "cnf(c0, axiom, (f(X) = g(X)), file('input', one)).",
            "cnf(c1, axiom, g(X) = h(X), file('input', two)).",
            "cnf(p3, plain, f(X0) = h(X0), inference(demodulation, [status(thm)], [c0, c1])).",
            "cnf(c2, negated_conjecture, f(a) != h(a), file('input', goal)).",
            "cnf(p4, plain, $false, inference(resolution, [status(thm)], [p3, c2]))."
        }, "\n"];
        trial[text_] := Block[{WolframInstitute`THVMLink`ATP`Private`atpTptpRunText, WolframInstitute`THVMLink`ATP`$TPTPInProcess = True},
            WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[___] := <|"SZS" -> "Unsatisfiable", "Proof" -> text|>;
            WolframInstitute`THVMLink`ATP`Private`shortNativeTrial[input, "trial", Automatic, 3]
        ];
        ok = trial[proof];
        wrong = trial[StringReplace[proof, "f(X0) = h(X0)" -> "f(X0) = h(a)"]];
        missing = trial[StringReplace[proof, "[p3, c2]" -> "[p3, p9]"]];
        unrelated = trial[StringReplace[proof, "[p3, c2]" -> "[c0, c2]"]];
        wrongSource = trial[StringReplace[proof, "file('input', one)" -> "file('input', two)"]];
        mixed = trial[StringReplace[proof,
            "cnf(c1, axiom, g(X) = h(X), file('input', two))." ->
                "cnf(c1, plain, g(X0) = h(X0), inference(cnf_transformation, [status(esa)], [f1_sk]))."]];
        {If[AssociationQ[ok], {First[ok["Score"]], Length[ok["Chain"]],
                StringContainsQ[ok["Certificate"], "file('./input', one)"]}],
            FailureQ[wrong], FailureQ[missing], FailureQ[unrelated], FailureQ[wrongSource],
            AssociationQ[mixed] && First[mixed["Score"]] === 2}
    ],
    {{2, 1, True}, True, True, True, True, True},
    TestID -> "ATPShorten/replay-direct-scheduled-clauses-and-pin-sources"
]

VerificationTest[
    Module[{input, calls = {}, modes, search},
        input = WolframInstitute`THVMLink`ATP`Private`shortInput[
            "cnf(one,axiom,f(X)=X).\ncnf(goal,negated_conjecture,f(a)!=a).\n"];
        search = WolframInstitute`THVMLink`ATP`Private`shortFileHints;
        Block[{WolframInstitute`THVMLink`ATP`Private`atpTptpRunText, WolframInstitute`THVMLink`ATP`$TPTPInProcess = True},
            WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[_, _, args___] := (
                AppendTo[calls, {args}];
                <|"SZS" -> "GaveUp", "Proof" -> ""|>
            );
            WolframInstitute`THVMLink`ATP`Private`shortNativeTrial[input, "trial", "bare", 1];
            search[input, "trial", None, <||>, 5]
        ];
        modes = If[Length[calls] === 5 && ListQ[Last[Last[calls]]],
            {BitShiftRight[First[#]["Completion"][[2]], 32]& /@ Most[calls],
                BitShiftRight[Last[Last[calls]][[2]], 34], Last[calls][[-2]]}];
        modes
    ],
    {{0, 1, 1, 1}, 1, {0, -1, -1}},
    TestID -> "ATPShorten/enable-native-pruning-only-on-additional-file-searches"
]

VerificationTest[
    Module[{trace, other, premises, allowed, candidates, node},
        node = WolframInstitute`THVMLink`ATP`Private`shortNode;
        trace = <|"Goal" -> {node["a"], node["b"]},
            "Axioms" -> <|"t0" -> {node["a"], node["c"]}|>|>;
        other = <|"Goal" -> Reverse[trace["Goal"]],
            "Axioms" -> <|"t0" -> {node["c"], node["b"]}|>|>;
        premises = <|"extra" -> {other["Axioms"]["t0"], "citation"}|>;
        candidates = {other, Append[other, "Goal" -> {node["d"], node["b"]}],
            Append[other, "Axioms" -> <|"t0" -> {node["a"], node["d"]}|>]};
        allowed = WolframInstitute`THVMLink`ATP`Private`shortCompatibleHints;
        {allowed[trace, premises, candidates] === {other}, allowed[trace, <||>, candidates]}
    ],
    {True, {}},
    TestID -> "ATPShorten/pool-only-compatible-fallback-certificates"
]

VerificationTest[
    Module[{trace, other, duplicate, distinct},
        trace = <|"Goal" -> {a, b}, "Axioms" -> <|"t0" -> {a, b}|>, "Rows" -> {},
            "Chain" -> {{{b, b}, "t0"}}, "Score" -> {1, 0, 7}|>;
        other = Append[trace, "Axioms" -> <|"t0" -> {a, "X"}|>];
        duplicate = Append[trace, "Score" -> {1, 0, 6}];
        distinct = WolframInstitute`THVMLink`ATP`Private`shortDistinctTraces;
        distinct[{trace, other, duplicate}] === {duplicate, other}
    ],
    True,
    TestID -> "ATPShorten/retain-identical-steps-with-different-axiom-bindings"
]

VerificationTest[
    Module[{dir = CreateDirectory[], file, result},
        file = FileNameJoin[{dir, "ordinary-file"}];
        Export[file, "unchanged", "Text"];
        result = Quiet[Catch[
            WolframInstitute`THVMLink`ATP`Private`shortCheckText[
                FileNameJoin[{file, "blocked"}], "new certificate"],
            WolframInstitute`THVMLink`ATP`Private`shortFail]];
        With[{original = Import[file, "Text"]},
            DeleteDirectory[dir, DeleteContents -> True];
            {MatchQ[result, Failure["ProofWriteFailed", _]], original}
        ]
    ],
    {True, "unchanged"},
    TestID -> "ATPShorten/reject-failed-write-before-certificate-check"
]

VerificationTest[
    Module[{check, bad, good, current, calls = {}},
        bad = <|"Score" -> {1, 0, 3}, "Certificate" -> "bad"|>;
        good = <|"Score" -> {2, 0, 4}, "Certificate" -> "good"|>;
        current = <|"Score" -> {3, 0, 5}|>;
        check = WolframInstitute`THVMLink`ATP`Private`shortCheckedImprovement;
        Block[{WolframInstitute`THVMLink`ATP`Private`shortReplay},
            WolframInstitute`THVMLink`ATP`Private`shortReplay[_, text_] := (
                AppendTo[calls, text];
                If[text === "bad", WolframInstitute`THVMLink`ATP`Private`shortFail[
                    "StrictReplayFailed"]]
            );
            {check["test", current, bad, {good}] === good,
                check["test", current, bad, {}] === None,
                check["test", good, current, {}] === None, calls}
        ]
    ],
    {True, True, True, {"bad", "good", "bad"}},
    TestID -> "ATPShorten/retain-verified-proof-after-failed-optional-replay"
]

VerificationTest[
    Module[{p, q, corrupt, key, score},
        p = FindEquationalProof[op[a, e] == a, {
            ForAll[{x, y, z}, op[op[x, y], z] == op[x, op[y, z]]],
            ForAll[x, op[e, x] == x], ForAll[x, op[inv[x], x] == e]}];
        key = FirstCase[Keys[p[[4, "Proof"]]], {"CriticalPairLemma", _}];
        q = TShortenProof[p, TimeConstraint -> 0];
        corrupt = ReplacePart[p, {4, "Proof"} -> Replace[p[[4, "Proof"]],
            (key -> row_) :> key -> ReplacePart[row, {"Proof", "Position"} -> {999}], {1}]];
        score = WolframInstitute`THVMLink`ATP`Private`shortScore;
        {Head[q], q[[2]] === p[[2]] && q[[3]] === p[[3]], OrderedQ[{score[q], score[p]}],
            WolframInstitute`THVMLink`ATP`Private`shortValid[q],
            FailureQ[Quiet[TShortenProof[corrupt, TimeConstraint -> 0]]]}
    ],
    {ProofObject, True, True, True, True},
    TestID -> "ATPShorten/native-group-proof-and-corrupt-critical-pair"
]

VerificationTest[
    Module[{input, proof, replay, cases},
        input = StringRiffle[{
            "cnf(erase,axiom,f(X)=X).",
            "cnf(pair,axiom,p(f(X),f(Y))=q(X,Y)).",
            "cnf(goal,negated_conjecture,p(a,b)!=q(a,b))."
        }, "\n"];
        proof = StringRiffle[{
            "cnf(t1, axiom, f(X) = X, file('./input', erase)).",
            "cnf(t2, axiom, p(f(X),f(Y)) = q(X,Y), file('./input', pair)).",
            "cnf(t3, plain, p(X,Y) = q(X,Y), inference(rw, [status(thm)], [t2, t1])).",
            "cnf(t4, plain, q(a,b) = p(a,b), inference(instantiate, [status(thm)], [t3])).",
            "cnf(goal_0, negated_conjecture, p(a,b) != q(a,b), file('./input', goal)).",
            "cnf(contradiction_0, plain, $false, inference(resolution, [status(thm)], [goal_0, t4]))."
        }, "\n"];
        replay[text_] := Catch[
            WolframInstitute`THVMLink`ATP`Private`shortReplay["", text,
                WolframInstitute`THVMLink`ATP`Private`shortInput[input]],
            WolframInstitute`THVMLink`ATP`Private`shortFail
        ];
        cases = {
            proof,
            StringReplace[proof, "p(X,Y) = q(X,Y)" -> "p(X,Y) = q(X,X)"],
            StringReplace[proof, "q(a,b) = p(a,b)" -> "q(a,b) = p(b,a)"],
            StringReplace[proof, "[t3]" -> "[t3, t1]"],
            StringReplace[proof, "[goal_0, t4]" -> "[goal_0, t1]"],
            StringReplace[proof, "[goal_0, t4]" -> "[goal_0, missing]"]
        };
        (AssociationQ[replay[#]]&) /@ cases
    ],
    {True, False, False, False, False, False},
    TestID -> "ATPShorten/replay-disjoint-substitution-and-direct-resolution"
]

VerificationTest[
    Module[{replay, rule, goal, step, close},
        rule = "cnf(t1, axiom, f(X) = X, file('./input', r)).";
        goal = "cnf(goal_0, negated_conjecture, f(g(a)) != g(f(a)), file('./input', goal)).";
        step = "cnf(g0_4, plain, g(a) != g(a), inference(rw, [status(thm)], [goal_0, t1])).";
        close = "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, [status(thm)], [g0_4])).";
        replay[steps_] := AssociationQ[Catch[
            WolframInstitute`THVMLink`ATP`Private`shortReplay["", StringRiffle[Join[{rule, goal}, steps], "\n"],
                WolframInstitute`THVMLink`ATP`Private`shortInput["cnf(r,axiom,f(X)=X)." <> "\ncnf(goal,negated_conjecture,f(g(a))!=g(f(a)))."]],
            WolframInstitute`THVMLink`ATP`Private`shortFail
        ]];
        {
            replay[{step, close}],
            replay[{StringReplace[step, "g(a) != g(a)" -> "g(b) != g(b)"], close}],
            replay[{"cnf(contradiction_0, plain, $false, inference(resolution, [status(thm)], [goal_0, t1]))."}]
        }
    ],
    {True, False, False},
    TestID -> "ATPShorten/replay-simultaneous-goal-rewrite"
]

VerificationTest[
    Module[{check, term, pair},
        term = WolframInstitute`THVMLink`ATP`Private`shortTerm;
        pair[text_] := term /@ StringSplit[text, "="];
        check[host_, result_] := WolframInstitute`THVMLink`ATP`Private`shortParallelQ[
            pair[host], pair["f(X)=X"], pair[result]];
        {
            check["p(f(X),f(Y))=q(X,Y)", "p(a,b)=q(a,b)"],
            check["p(f(X),f(Y))=q(X,Y)", "q(a,b)=p(a,b)"],
            check["p(f(X),f(X))=q(Y)", "p(a,b)=q(c)"],
            check["p(f(X),f(Y))=q(X,Y)", "p(a,b)=q(b,a)"],
            check["p(f(f(a)),f(b))=c", "p(a,b)=c"],
            check["p(f(a),b)=c", "p(a,f(b))=c"],
            check["p(X,Y)=q(X,Y)", "p(a,b)=q(a,b)"]
        }
    ],
    {True, True, False, False, False, False, False},
    TestID -> "ATPShorten/parallel-sites-share-host-substitution"
]

VerificationTest[
    Module[{check, input, proof},
        input = "cnf(r,axiom,f(X)=X).\ncnf(goal,negated_conjecture,f(f(a))!=a).";
        proof = StringRiffle[{
            "cnf(t1, axiom, f(X) = X, file('./input', r)).",
            "cnf(goal_0, negated_conjecture, f(f(a)) != a, file('./input', goal)).",
            "cnf(g0_2, plain, f(a) != a, inference(rw, [status(thm)], [goal_0, t1])).",
            "cnf(contradiction_0, plain, $false, inference(resolution, [status(thm)], [g0_2, t1]))."
        }, "\n"];
        check[text_] := Catch[
            WolframInstitute`THVMLink`ATP`Private`shortReplay["", text,
                WolframInstitute`THVMLink`ATP`Private`shortInput[input]],
            WolframInstitute`THVMLink`ATP`Private`shortFail
        ];
        {
            First[check[proof]["Score"]],
            FailureQ[check[StringReplace[proof, "[g0_2, t1]" -> "[goal_0, t1]"]]],
            FailureQ[check[StringReplace[proof, "[g0_2, t1]" -> "[g0_2, g0_2]"]]],
            FailureQ[check[StringReplace[proof, "resolution" -> "other"]]]
        }
    ],
    {2, True, True, True},
    TestID -> "ATPShorten/count-direct-resolution-once-and-reject-other-closures"
]
