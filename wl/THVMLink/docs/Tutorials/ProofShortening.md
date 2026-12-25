---
Template: TechNote
Name: ProofShortening
Title: 15. Shortening Equational Proofs
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/tutorial/ProofShortening
Keywords: [proof shortening, equational logic, proof graph, rewriting, proof verification, completion, TPTP, TSTP]
RelatedGuides: [THVMLink]
RelatedTutorials: [ATP, AtpMethods, CASCBenchmarks, TPTPImport]
---

A function that leaves its argument unchanged can be removed from an expression one application at a time. If the axioms also tell us that two applications cancel, a proof can take a shortcut. This example follows the same theorem from its first proof through a shorter derivation and a check of the result.

## Find the first proof

The first axiom says that a single application has no effect.

```wl
one = ForAll[x, f[x] == x]
```

<!-- => ForAll[x, f[x] == x] -->

The second says that two applications cancel. It follows from the first, so a completion procedure can discard it while simplifying the input.

```wl
two = ForAll[x, f[f[x]] == x]
```

<!-- => ForAll[x, f[f[x]] == x] -->

Ask [TFindProof]() to cancel four applications.

```wl
original = TFindProof[f[f[f[f[a]]]] == a, {one, two}]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Look at the statements in the proof. The first axiom removes one function at a time.

```wl
Column[Values[Normal[original["ProofDataset"][All, "Statement"]]]]
```

<!-- => the six statements of the original proof -->

The proof contains one axiom row, a hypothesis, three substitutions and a conclusion. The conclusion accounts for the last of the four rewrites.

```wl
original["ProofLength"]
```

<!-- => 6 -->

## Try a different derivation

Every step contributes to the conclusion. Removing unused steps alone leaves the proof unchanged.

```wl
TShortenProof[original, TimeConstraint -> 0]["ProofLength"]
```

<!-- => 6 -->

Allow [TShortenProof]() to search the original axioms for another path. The default budget for this search is five seconds.

```wl
short = TShortenProof[original]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

The shorter proof uses the second axiom twice. Its intermediate statement has just two function applications left.

```wl
Column[Values[Normal[short["ProofDataset"][All, "Statement"]]]]
```

<!-- => the four statements of the shortened proof -->

There are now two rewrite steps and four rows in all.

```wl
short["ProofLength"]
```

<!-- => 4 -->

Compare the two proof graphs. Each vertex stands for a row. Follow the edges from the axiom to see how often its rule is used.

```wl
GraphicsRow[{original["ProofGraph"], short["ProofGraph"]}, ImageSize -> 450]
```

<!-- => the six-row and four-row proof graphs side by side -->

[TShortenProof]() first checks an equational [ProofObject](). It can then use [FindShortestPath]() on a graph of terms, try verified lemmas as additional rules and run configurations from [TFindProof](). This term graph is a search space. The `"ProofGraph"` shown above records the dependencies of the resulting proof.

A substitution or conclusion costs one rewrite. A critical pair compares two rewrites of a common term, so it costs two. At equal cost the shorter proof by row count wins. A shared lemma contributes its derivation once. The result is the best verified proof found during the search, with no guarantee that the global minimum was reached.

## Verify the result

Check that the shortened proof retains the list of axioms, including the axiom it no longer uses.

```wl
short["Axioms"] === original["Axioms"]
```

<!-- => True -->

Apply its proof function to the original theorem.

```wl
short["ProofFunction"][original["Theorems"]]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!"|>] -->

For a harder theorem, <code>[Method]() -> "AllPresets"</code> tries a wider range of prover settings. [TimeConstraint]() bounds the search for another proof. Building and verifying the result also take time.

## Save a checked proof

The same problem can be written in the Thousands of Problems for Theorem Provers (TPTP) format. Each positive unit clause is an equation. The negated conjecture states that the two sides of the goal differ.

```wl
problem = StringRiffle[{
    "cnf(one,axiom,f(X)=X).",
    "cnf(two,axiom,f(f(X))=X).",
    "cnf(goal,negated_conjecture,f(f(f(f(a))))!=a)."
}, "\n"]
```

<!-- => the three clauses of the problem -->

Create a temporary directory for the example. Keeping both files together lets the proof cite its source by a relative path.

```wl
dir = CreateDirectory[]
```

<!-- => a new temporary directory -->

Write the input to a text file.

```wl
src = Export[FileNameJoin[{dir, "four.p"}], problem, "Text"]
```

<!-- => the path to four.p -->

Choose a name for the proof. [TShortenProof]() refuses to overwrite an existing file.

```wl
dst = FileNameJoin[{dir, "short.tstp"}]
```

<!-- => the path to short.tstp -->

The library first finds a proof. Even with the budget for additional prover calls set to zero, the file shortener can join rewrite paths from the two ends of the goal. Compare the inference counts before and after this pass.

```wl
Lookup[TShortenProof[File[src], File[dst], TimeConstraint -> 0], {"Before", "After"}]
```

<!-- => {4, 2} -->

Read the two rewrites from the saved proof. The second rewrite leaves identical terms on both sides of a disequality. This contradiction proves the original equation.

```wl
Select[Import[dst, "Lines"], StringContainsQ["inference(rw,"]]
```

<!-- => two rewrite records, ending in a reflexive disequality -->

One can also start with the saved proof. Each pass must replay successfully against the cited problem. An additional proof of the same goal can supply alternative paths through the `"Hints"` option.

```wl
TShortenProof[File[dst], File[FileNameJoin[{dir, "again.tstp"}]], TimeConstraint -> 0]["After"]
```

<!-- => 2 -->

Remove the temporary example files.

```wl
DeleteDirectory[dir, DeleteContents -> True]
```

<!-- => Null -->

For problem files the initial completion attempt has a separate 30-second limit. [MaxIterations]() limits passes over the proof. The options `"SearchDepth"`, `"TermLimit"` and `"StateLimit"` control the size of the bidirectional search. Counts in the report include each critical pair or rewrite once. They exclude input clauses, orientations and the final contradiction.

## Shorten during proof search

When working to a single time budget, ask [TFindProof]() to shorten the proof as it writes it. <code>[Method]() -> {"Clausal", "ShortenProof" -> [True]()}</code> keeps the default clausal portfolio and enables this step for one call. It does not launch a second search. One can also choose a specific strategy.

Here the two sides of a disequality contain a removable function application at different positions. A second axiom about `h` lies outside the part of the problem relevant to the goal.

```wl
mixed = StringRiffle[{
    "cnf(eq,axiom,f(X)=X).",
    "cnf(unused,axiom,h(b)=b).",
    "cnf(goal,negated_conjecture,f(g(a))!=g(f(a)))."
}, "\n"]
```

<!-- => three clauses with one irrelevant axiom -->

Use the same strategy with shortening off and on. Keep the rewrite statements and the final contradiction from each certificate.

```wl
chains = Table[
    Cases[
        TFindProof["TPTP" -> mixed, "ProofSteps",
            Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion", "ShortenProof" -> setting},
            TimeConstraint -> 5],
        step_ /; step["Inference"] === "rw" || step["Formula"] === HoldForm[False] :> step["Formula"]
    ],
    {setting, {False, True}}
]
```

<!-- => two chains of held formulas, each ending in False -->

Count the rewrite records before the final contradiction.

```wl
Length /@ (Most /@ chains)
```

<!-- => {2, 1} -->

The clausal writer can apply the cited equation at disjoint positions on both sides in a single record. The shorter certificate still performs two replacements. The standalone file form can replay such a record too. Comparing the same kind of proof before and after shortening keeps these counts meaningful.

Both clausal certificates end in a contradiction.

```wl
AllTrue[chains, Last[#] === HoldForm[False] &]
```

<!-- => True -->
