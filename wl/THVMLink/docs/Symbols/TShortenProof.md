---
Template: Symbol
Name: TShortenProof
Context: WolframInstitute`THVMLink`ATP`
ContextPath: [Global`]
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TShortenProof
Keywords: [proof shortening, equational logic, proof minimization, rewriting, completion, replay, TPTP, TSTP]
SeeAlso: [TFindProof, FindEquationalProof, ProofObject, TToProofObject, TFindEquationalPath, FindShortestPath]
RelatedGuides: [THVMLink]
RelatedTutorials: ["[Shortening Equational Proofs](ProofShortening)", "[Theorem Proving with THVMLink](ATP)", "[Methods and Presets for TFindProof](AtpMethods)"]
---

## Usage

<code>[TShortenProof]()[*proof*]</code> searches for a shorter proof of the same equational theorem from the same axioms and gives a verified [ProofObject]().

<code>[TShortenProof]()[[File]()[*src*], [File]()[*dst*]]</code> reads a unit equality problem or a completion proof from *src*, writes a checked proof to *dst* and gives an association of inference counts and the output file.

## Details & Options

- *proof* can be an equational [ProofObject]() from [FindEquationalProof]() or [TFindProof](). Use [TToProofObject]() first for an equational [TProofObject]().
- [TShortenProof]() checks the input, removes unused steps and redirects references to duplicate equations. It can search for shorter rewrite paths, reuse proved lemmas and try other configurations of the prover.
- The result keeps the original axioms and conjectures. Each replacement must pass replay. If no improvement is found, the original proof is returned. The search does not establish global minimality.
- For a [ProofObject](), each critical pair counts as two rewrites, each substitution or conclusion as one. Ties favor fewer rows. The `"ProofLength"` property counts all rows, including axioms and hypotheses.
- The file form accepts unit equations in conjunctive normal form in the Thousands of Problems for Theorem Provers (TPTP) format, with one ground negated conjecture. Use unquoted names and one equation per clause.
- A proof file must use the completion format written by [TShortenProof]() in the Thousands of Solutions from Theorem Provers (TSTP) syntax. Keep the original problem accessible at the path cited by the proof.
- *dst* must be a new file in the same directory as *src*. The output is moved into place only after successful replay. Unsupported input, invalid derivations and invalid destinations give a [Failure]().
- In a file, each critical pair and each rewrite count once. Ties favor fewer critical pairs, then fewer lines. The result has the following entries.

| | |
| --- | --- |
| `"Before"` | inference count of the input proof or first checked proof of the problem |
| `"After"` | inference count of the proof written to *dst* |
| `"Improvements"` | number of passes that improved the proof, including tie breaks |
| `"Output"` | [File]() with the absolute path to the checked result |

- The following options can be given.

| | | |
| --- | --- | --- |
| [TimeConstraint]() | `5` | seconds for additional proof search |
| [Method]() | [Automatic]() | prover schedule for a proof object |
| `"Hints"` | `{}` | list of additional proof files for the file form |
| [MaxIterations]() | `3` | maximum number of passes over a file proof |
| `"SearchDepth"` | `5` | rewrites to try from each endpoint |
| `"TermLimit"` | `7` | function applications allowed in a new goal term |
| `"StateLimit"` | `25000` | terms to keep per endpoint |

- For an object, [Automatic]() selects configurations from the structure of the problem. `"Portfolio"` uses a fixed schedule and `"AllPresets"` tries a wider range of configurations. With <code>[TimeConstraint]() -> 0</code> the object is checked and pruned without a new search.
- For a problem file, the first in-process completion attempt has a separate limit of 30 seconds. [TimeConstraint]() bounds extra prover runs. Even at zero, the file form can shorten an existing derivation by searching from both ends of a rewrite path. Reading, rebuilding and checking proofs take additional time.
- Each hint must be a checked proof of the same goal using only permitted premises. Give each hint as a [File](). The iteration, depth, term and state limits for files are positive integers.

## Basic Examples

Shorten a proof in which four applications of a function cancel.

```wl
TShortenProof[TFindProof[f[f[f[f[a]]]] == a, {ForAll[x, f[x] == x], ForAll[x, f[f[x]] == x]}]]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

---

Start with a proof of an equality by transitivity.

```wl
p = TFindProof[a == d, {a == b, b == c, c == d, b == d}]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Count the rows in the original proof.

```wl
p["ProofLength"]
```

<!-- => 7 -->

Use the last axiom to bypass the middle equation.

```wl
q = TShortenProof[p]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Count the rows that remain.

```wl
q["ProofLength"]
```

<!-- => 5 -->

## Scope

### Equational proofs

A proof of reassociation for five factors can be shortened by changing the order of the replacements. Begin with a proof from [FindEquationalProof]().

```wl
p = FindEquationalProof[f[f[f[f[a, b], c], d], e] == f[a, f[b, f[c, f[d, e]]]], {ForAll[{x, y, z}, f[f[x, y], z] == f[x, f[y, z]]]}]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Inspect the original proof graph.

```wl
p["ProofGraph"]
```

<!-- => a proof graph with eight vertices -->

Compare the graph after shortening.

```wl
TShortenProof[p]["ProofGraph"]
```

<!-- => a proof graph with five vertices -->

### Problem files

Prove a ground equation and read the number of inferences in the checked output. Keep both files in a temporary directory for the duration of the example.

```wl
Module[{dir = CreateDirectory[], src, dst},
    WithCleanup[
        src = FileNameJoin[{dir, "input.p"}];
        dst = FileNameJoin[{dir, "short.tstp"}];
        Export[src, "cnf(ax,axiom,f(f(X))=X).\ncnf(g,negated_conjecture,f(f(a))!=a).\n", "Text"];
        TShortenProof[File[src], File[dst]]["After"],
        DeleteDirectory[dir, DeleteContents -> True]
    ]
]
```

<!-- => 1 -->

## Options

### TimeConstraint

The proof below uses the axiom for a single application of the function four times.

```wl
p = TFindProof[f[f[f[f[a]]]] == a, {ForAll[x, f[x] == x], ForAll[x, f[f[x]] == x]}]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Pruning alone keeps all six rows.

```wl
TShortenProof[p, TimeConstraint -> 0]["ProofLength"]
```

<!-- => 6 -->

Allow the prover to look for an alternative using the axiom for a double application.

```wl
TShortenProof[p, TimeConstraint -> 2]["ProofLength"]
```

<!-- => 4 -->

### Method

Use the full schedule of prover configurations.

```wl
TShortenProof[TFindProof[a == d, {a == b, b == c, c == d, b == d}], Method -> "AllPresets"]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

## Properties and Relations

Start with a proof from [FindEquationalProof]().

```wl
p = FindEquationalProof[a == c, {a == b, b == c, a == c}]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

Find a proof using the direct equality.

```wl
q = TShortenProof[p]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

The original axioms remain available even if the shorter derivation uses only one of them.

```wl
q["Axioms"] === p["Axioms"]
```

<!-- => True -->

Check the new derivation against the original theorem.

```wl
q["ProofFunction"][p["Theorems"]]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!"|>] -->

## Possible Issues

A source and destination must be distinct. Asking to overwrite the input gives a [Failure]() and leaves the file intact.

```wl
Module[{file = CreateFile[]},
    WithCleanup[
        FailureQ[TShortenProof[File[file], File[file]]],
        DeleteFile[file]
    ]
]
```

<!-- => True -->
