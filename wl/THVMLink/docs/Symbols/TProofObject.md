---
Template: Symbol
Name: TProofObject
Context: WolframInstitute`THVMLink`ATP`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/TProofObject
Keywords: [proof object, equational proof, first-order proof, typed arithmetic, higher-order proof, finite model, saturation, ATP, ProofObject, proof steps]
SeeAlso: [TToProofObject, TFindProof, TFindStringProof, TFindEquationalPath, ProofObject, FindEquationalProof]
RelatedGuides: [THVMLink]
---

## Usage

<code>[TProofObject]()[*data*]</code> represents a proof whose type, logic, theorem, axioms, variables and steps are given in the [Association]() *data*.

## Details & Options

- <code>[TFindProof]()[*conjecture*, *axioms*, "ProofForm" -> "TProofObject"]</code> and <code>[TFindProof]()[*conjecture*, *axioms*, "TProofObject"]</code> give a [TProofObject]() instead of a [ProofObject]().
- <code>[TFindProof]()["TPTP" -> *text*]</code> gives a general [TProofObject]() directly for first-order, typed first-order, typed arithmetic, higher-order, finite-model and saturation results.
- <code>[TFindStringProof]()[*thm*, *axioms*, "ProofForm" -> "TProofObject"]</code> gives an equational [TProofObject]() for string-rewriting proofs.
- [TProofObject]() displays as a summary box with the type, the status and the number of derived steps of the proof.
- The supported `"ProofType"` values, each with its `"Logic"` value and the proofs it covers, are:

| | | |
| --- | --- | --- |
| `"Equational"` | `"EquationalLogic"` or `"Predicate/EquationalLogic"` | Equational completion and equationalized predicate proofs; preserves built-in [ProofObject]() structure |
| `"FirstOrder"` | `"FirstOrderLogic"` | Unsorted first-order (`fof`) and clausal (`cnf`) refutation proofs |
| `"TypedFirstOrder"` | `"TypedFirstOrderLogic"` | Monomorphic (`TF0`) and polymorphic (`TF1`) typed first-order proofs |
| `"TypedArithmetic"` | `"TypedArithmeticLogic"` | Typed first-order arithmetic (`TFA`) over `$int`, `$rat` and `$real`, with Farkas/LP certificates |
| `"HigherOrder"` | `"HigherOrderLogic"` | Monomorphic (`TH0`) and polymorphic (`TH1`) higher-order (`thf`) proofs |
| `"FiniteModel"` | Input logic | Verified finite model (`"Satisfiable"`) or countermodel (`"CounterSatisfiable"`) with parsed `"Model"` |
| `"Saturation"` | Input logic | Clausal saturation establishing `"Satisfiable"` or `"CounterSatisfiable"` without deriving `$false` |

- *data* has the keys `"ProofType"`, `"Logic"`, `"Theorem"`, `"Axioms"`, `"Types"`, `"UsedAxioms"`, `"Variables"`, `"Constants"`, `"Steps"`, `"Status"`, `"TPTP"`, `"Model"` and `"Statistics"`.
- For `"Equational"` (`"EquationalLogic"` and `"Predicate/EquationalLogic"`), `"Steps"` keeps the exact built-in [ProofObject]() structure (`{"Axiom", 1}`, `{"Hypothesis", 1}`, `{"CriticalPairLemma", 1}`, `{"SubstitutionLemma", 1}`, `{"Conclusion", 1}`), and [TToProofObject]() converts it directly to a built-in [ProofObject]().
- For general TPTP (Thousands of Problems for Theorem Provers) and clausal proof types, `"Steps"` is an [Association]() from step keys `{kind, name}` (`"Type"`, `"Axiom"`, `"Hypothesis"`, `"Conjecture"`, `"NegatedConjecture"`, `"Definition"`, `"Lemma"`, `"Step"`, `"Conclusion"`) to `<|"Statement" -> ..., "Role" -> ..., "Proof" -> <|"Rule" -> ..., "Inputs" -> ..., ...|>|>` (carrying `"Bindings"` and arithmetic `"Certificate"` entries when present).
- <code>*proof*["*prop*"]</code> gives a property of *proof*. The properties are:

| | |
| --- | --- |
| `"ProofType"` | the proof type (`"Equational"`, `"FirstOrder"`, `"TypedFirstOrder"`, `"TypedArithmetic"`, `"HigherOrder"`, `"FiniteModel"`, `"Saturation"`) |
| `"Logic"` | the logic name (`"EquationalLogic"`, `"Predicate/EquationalLogic"`, `"FirstOrderLogic"`, `"TypedFirstOrderLogic"`, `"TypedArithmeticLogic"`, `"HigherOrderLogic"`) |
| `"Theorem"`, `"Theorems"` | the proved theorem |
| `"Axioms"` | the axioms |
| `"Types"` | type declarations for typed or higher-order proofs |
| `"UsedAxioms"` | the axioms cited by the proof |
| `"Variables"` | the variables of the axioms |
| `"Constants"` | the constants |
| `"Status"` | the status of the proof |
| `"Statistics"` | statistics of the proof search, including rule counts |
| `"ProofAssociation"` | the steps as an [Association]() |
| `"ProofDataset"` | the steps as a [Dataset]() |
| `"ProofLength"` | the number of derived steps |
| `"ProofGraph"` | the layered derivation [Graph]() of the steps |
| `"AxiomDependencyGraph"` | the reduced [Graph]() from premise leaves to the conclusion |
| `"ProofFunction"`, `"VerificationFunction"` | a function that checks the proof and returns [Success]() or [Failure]() |
| `"ProofNotebook"` | a formatted [Notebook]() representation of the proof |
| `"ProofObject"` | the equivalent [ProofObject]() (for equational proof types) |
| `"TPTP"` | the underlying TSTP derivation or finite model text |
| `"Model"` | parsed finite domain, constant, function and predicate tables for `"FiniteModel"` disproofs |
| `"Properties"` | the list of properties |

- An unknown property gives a [Missing]() value.
- [TToProofObject]() converts an `"Equational"` (`"EquationalLogic"` or `"Predicate/EquationalLogic"`) [TProofObject]() to a built-in [ProofObject](), and returns a [Failure]() for non-equational proof types.

## Basic Examples

A proof that `f[f[f[a]]] == f[a]` follows from `f[f[x_]] == x_` in one step:

```wl
TProofObject[<|"ProofType" -> "Equational", "Theorem" -> f[f[f[a]]] == f[a], "Axioms" -> {f[f[x_]] == x_}, "Variables" -> {x}, "Constants" -> {}, "Steps" -> <|{"Axiom", 1} -> <|"Statement" -> HoldForm[f[f[x]] == x], "Proof" -> <||>|>, {"Hypothesis", 1} -> <|"Statement" -> HoldForm[f[f[f[a]]] == f[a]], "Proof" -> <||>|>, {"Conclusion", 1} -> <|"Statement" -> HoldForm[f[a] == f[a]], "Proof" -> <|"Input" -> {"Hypothesis", 1}, "Construct" -> {"Axiom", 1}, "Position" -> {}, "Rule" -> f[f[x_]] -> x, "Orientation" -> 1, "ConstructSide" -> 1, "InputOrientation" -> 1, "Side" -> 1, "OutputExpression" -> HoldForm[f[a] == f[a]]|>|>|>, "Status" -> "Proved"|>]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved, Steps 1 -->

---

[TFindProof]() gives a [TProofObject]() with the option `"ProofForm" -> "TProofObject"`:

```wl
TFindProof[((a \[CircleTimes] b) \[CircleTimes] c) \[CircleTimes] d == a \[CircleTimes] (b \[CircleTimes] (c \[CircleTimes] d)), {(x_ \[CircleTimes] y_) \[CircleTimes] z_ -> x_ \[CircleTimes] (y_ \[CircleTimes] z_)}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved, Steps 2 -->

---

[TFindProof]() on a TPTP problem returns a general [TProofObject]() directly:

```wl
TFindProof["TPTP" -> "fof(rule, axiom, ! [X] : (man(X) => mortal(X))).\nfof(fact, axiom, man(socrates)).\nfof(goal, conjecture, mortal(socrates)).\n"]
```

<!-- => a TProofObject summary box: Type FirstOrder, Status Theorem -->

## Scope

### Equational Logic

Find an equational proof:

```wl
p = TFindProof[((a \[CircleTimes] b) \[CircleTimes] c) \[CircleTimes] d == a \[CircleTimes] (b \[CircleTimes] (c \[CircleTimes] d)), {(x_ \[CircleTimes] y_) \[CircleTimes] z_ -> x_ \[CircleTimes] (y_ \[CircleTimes] z_)}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved, Steps 2 -->

The proof type and logic:

```wl
p["ProofType"]
```

<!-- => "Equational" -->

```wl
p["Logic"]
```

<!-- => "EquationalLogic" -->

The status, theorem, axioms, variables and constants:

```wl
p["Status"]
```

<!-- => "Proved" -->

```wl
p["Theorem"]
```

<!-- => ((a ⊗ b) ⊗ c) ⊗ d == a ⊗ (b ⊗ (c ⊗ d)) -->

```wl
p["Axioms"]
```

<!-- => {((x_) ⊗ (y_)) ⊗ (z_) -> (x_) ⊗ ((y_) ⊗ (z_))} -->

```wl
p["Variables"]
```

<!-- => {x, y, z} -->

```wl
p["Constants"]
```

<!-- => {} -->

The number of derived steps and the steps as a [Dataset]():

```wl
p["ProofLength"]
```

<!-- => 2 -->

```wl
p["ProofDataset"]
```

<!-- => a Dataset with one row for each step -->

The graph of the steps, laid out from left to right:

```wl
Graph[p["ProofGraph"], GraphLayout -> {"LayeredDigraphEmbedding", "Orientation" -> Left}]
```

<!-- => a Graph from the axiom and the hypothesis to the conclusion -->

The list of all supported properties:

```wl
p["Properties"]
```

<!-- => {"ProofType", "Logic", "Theorem", "Theorems", "Axioms", "Types", "UsedAxioms", "Variables", "Constants", "Status", "Statistics", "ProofAssociation", "ProofDataset", "ProofLength", "ProofGraph", "AxiomDependencyGraph", "ProofFunction", "VerificationFunction", "ProofNotebook", "ProofObject", "TPTP", "Model", "Properties"} -->

### Predicate / Equational Logic

Predicate logic proofs proved via equationalization preserve the exact built-in [ProofObject]() structure:

```wl
p = TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved -->

Its logic is `"Predicate/EquationalLogic"`:

```wl
p["Logic"]
```

<!-- => "Predicate/EquationalLogic" -->

It converts directly to a built-in [ProofObject]():

```wl
TToProofObject[p]
```

<!-- => a ProofObject summary box, logic Predicate/EquationalLogic -->

Verify the proof:

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!"|>] -->

### String Rewriting

[TFindStringProof]() also produces an equational [TProofObject]() with `"ProofForm" -> "TProofObject"`:

```wl
p = TFindStringProof["ABA" -> "AAB", {"BA" -> "AB"}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved -->

Inspect its derivation graph:

```wl
p["ProofGraph"]
```

<!-- => a Graph of the string-rewriting proof -->

### First-Order Logic (FOF and Clausal CNF)

Prove a first-order TPTP formula (`fof`):

```wl
p = TFindProof["TPTP" -> "fof(rule, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).\n"]
```

<!-- => a TProofObject summary box: Type FirstOrder, Status Theorem -->

Inspect the proof type, logic, status and cited axioms:

```wl
p["ProofType"]
```

<!-- => "FirstOrder" -->

```wl
p["Logic"]
```

<!-- => "FirstOrderLogic" -->

```wl
p["UsedAxioms"]
```

<!-- => {"rule", "fact"} -->

Inspect the derivation steps as a [Dataset]() and as a layered [Graph]():

```wl
p["ProofDataset"]
```

<!-- => a Dataset of the TSTP derivation steps -->

```wl
p["ProofGraph"]
```

<!-- => a layered Graph of the derivation -->

The reduced dependency graph from input leaves to the conclusion:

```wl
p["AxiomDependencyGraph"]
```

<!-- => a Graph from input axioms and negated conjecture to the conclusion -->

Verify the derivation:

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

Refute an unsatisfiable clausal CNF problem with equality (`cnf`):

```wl
p = TFindProof["TPTP" -> "cnf(left_id, axiom, mul(e, X) = X).\ncnf(left_inv, axiom, mul(inv(X), X) = e).\ncnf(assoc, axiom, mul(mul(X, Y), Z) = mul(X, mul(Y, Z))).\ncnf(goal, negated_conjecture, mul(a, e) != a).\n"]
```

<!-- => a TProofObject summary box: Type FirstOrder, Status Unsatisfiable -->

Its status is `"Unsatisfiable"` and it verifies cleanly:

```wl
p["Status"]
```

<!-- => "Unsatisfiable" -->

```wl
p["ProofFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

Wolfram Language predicate problems can also be solved directly with the native clausal engine:

```wl
p = TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, Method -> {"Clausal", "Strategy" -> "Superposition"}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type FirstOrder, Status Theorem -->

```wl
p["ProofFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

### Typed First-Order Logic (TF0 and TF1)

Monomorphic typed first-order logic (`TF0`) preserves sort and symbol declarations in `"Types"`:

```wl
p = TFindProof["TPTP" -> "tff(t_type, type, t: $tType).\ntff(p_type, type, p: t > $o).\ntff(q_type, type, q: t > $o).\ntff(a_type, type, a: t).\ntff(qa, axiom, q(a)).\ntff(qp, axiom, ! [X: t] : (q(X) => p(X))).\ntff(goal, conjecture, p(a)).\n"]
```

<!-- => a TProofObject summary box: Type TypedFirstOrder, Status Theorem -->

```wl
p["ProofType"]
```

<!-- => "TypedFirstOrder" -->

```wl
p["Types"]
```

<!-- => {"t: $tType", "p: t > $o", "q: t > $o", "a: t"} -->

```wl
p["ProofGraph"]
```

<!-- => a layered Graph of the typed derivation -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

Polymorphic typed first-order logic (`TF1`) with type quantification (`!> [A: $tType]`):

```wl
p = TFindProof["TPTP" -> "tff(id_type, type, id: !> [A: $tType] : (A > A)).\ntff(id_def, axiom, ! [A: $tType, X: A] : id(A, X) = X).\ntff(s_type, type, s: $tType).\ntff(c_type, type, c: s).\ntff(goal, conjecture, id(s, id(s, c)) = c).\n"]
```

<!-- => a TProofObject summary box: Type TypedFirstOrder, Status Theorem -->

```wl
p["Status"]
```

<!-- => "Theorem" -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

### Typed Arithmetic (TFA)

Integer arithmetic proofs (`$int`) carry machine-checkable Farkas/cutting-plane certificates verified by `"VerificationFunction"`:

```wl
p = TFindProof["TPTP" -> "tff(a_type, type, a: $int).\ntff(b_type, type, b: $int).\ntff(h1, axiom, $less(a, b)).\ntff(h2, axiom, $less(b, $sum(a, 1))).\ntff(g, conjecture, $false).\n"]
```

<!-- => a TProofObject summary box: Type TypedArithmetic, Status Theorem -->

```wl
p["ProofType"]
```

<!-- => "TypedArithmetic" -->

```wl
p["ProofDataset"]
```

<!-- => a Dataset including the ArithmeticLemma step with its Certificate -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

Rational arithmetic with `$floor` and inequalities:

```wl
p = TFindProof["TPTP" -> "tff(x_type, type, x: $rat).\ntff(h, axiom, $less(0/1, x) & $less(x, 1/1)).\ntff(g, conjecture, $floor(x) = 0/1).\n"]
```

<!-- => a TProofObject summary box: Type TypedArithmetic, Status Theorem -->

```wl
p["Logic"]
```

<!-- => "TypedArithmeticLogic" -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

### Higher-Order Logic (THF)

Monomorphic higher-order logic (`TH0`) with quantification over predicates and lambda abstraction:

```wl
p = TFindProof["TPTP" -> "thf(a_type, type, a: $i).\nthf(p_type, type, p: $i > $o).\nthf(ax1, axiom, ! [F: $i > $o] : (F @ a)).\nthf(goal, conjecture, (^ [X: $i] : (p @ X)) @ a).\n"]
```

<!-- => a TProofObject summary box: Type HigherOrder, Status Theorem -->

```wl
p["ProofType"]
```

<!-- => "HigherOrder" -->

```wl
p["Logic"]
```

<!-- => "HigherOrderLogic" -->

```wl
p["ProofGraph"]
```

<!-- => a layered Graph of the higher-order derivation -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

Polymorphic higher-order logic (`TH1`) with type quantification:

```wl
p = TFindProof["TPTP" -> "thf(id_type, type, id: !> [A: $tType] : (A > A)).\nthf(id_def, axiom, ! [A: $tType, X: A] : ((id @ A @ X) = X)).\nthf(c_type, type, c: $i).\nthf(goal, conjecture, (id @ $i @ c) = c).\n"]
```

<!-- => a TProofObject summary box: Type HigherOrder, Status Theorem -->

```wl
p["Status"]
```

<!-- => "Theorem" -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

### Finite Models

Disprove a non-theorem with a verified finite countermodel (`"CounterSatisfiable"`):

```wl
p = TFindProof["TPTP" -> "fof(ax1, axiom, p(a)).\nfof(goal, conjecture, p(b)).\n"]
```

<!-- => a TProofObject summary box: Type FiniteModel, Status CounterSatisfiable -->

Inspect the proof type, logic and finite domain elements:

```wl
p["ProofType"]
```

<!-- => "FiniteModel" -->

```wl
p["Logic"]
```

<!-- => "FirstOrderLogic" -->

```wl
p["Model"]["Domain"]
```

<!-- => {"'fmb_$i_1'", "'fmb_$i_2'"} -->

Inspect the constant and predicate interpretations of the countermodel:

```wl
Keys[p["Model"]["Constants"]]
```

<!-- => {"a", "b"} -->

```wl
Keys[p["Model"]["Predicates"]]
```

<!-- => {"p"} -->

Verify the finite model:

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

---

A higher-order countermodel uses the full space of predicates on each domain. Here a predicate separates two individuals, refuting the conjecture:

```wl
p = TFindProof["TPTP" -> "thf(at,type,a:$i).\nthf(bt,type,b:$i).\nthf(pt,type,p:$i>$o).\nthf(pos,axiom,p @ a).\nthf(neg,axiom,~ (p @ b)).\nthf(goal,conjecture,! [Q:$i>$o] : ((Q @ a) <=> (Q @ b))).\n"]
```

<!-- => a TProofObject with a checked finite countermodel -->

```wl
{p["Logic"], p["Status"], Length[p["Model"]["Domains"]["$i"]], Keys[p["Model"]["Predicates"]]}
```

<!-- => {"HigherOrderLogic", "CounterSatisfiable", 2, {"p"}} -->

`"Domains"` groups the elements of `"Domain"` by base sort. `"FunctionValues"` gives the tables of named functions used as arguments. The solver checks the model against the original formulas. The object's verification function checks the presence of the finite domain.

---

Construct a finite model for a consistent axiom set (`"Satisfiable"`):

```wl
p = TFindProof["TPTP" -> "fof(swap1, axiom, f(a) = b).\nfof(swap2, axiom, f(b) = a).\nfof(diff, axiom, a != b).\n"]
```

<!-- => a TProofObject summary box: Type FiniteModel, Status Satisfiable -->

```wl
p["Status"]
```

<!-- => "Satisfiable" -->

```wl
Keys[p["Model"]["Functions"]]
```

<!-- => {"f"} -->

### Saturation Proofs

An axiom set with only infinite models (such as an injective non-surjective successor) has no finite model and is proved `"Satisfiable"` by clausal saturation:

```wl
p = TFindProof["TPTP" -> "fof(succ_ne, axiom, ! [X] : s(X) != zero).\nfof(succ_inj, axiom, ! [X, Y] : (s(X) = s(Y) => X = Y)).\n"]
```

<!-- => a TProofObject summary box: Type Saturation, Status Satisfiable -->

```wl
p["ProofType"]
```

<!-- => "Saturation" -->

```wl
p["Status"]
```

<!-- => "Satisfiable" -->

```wl
p["VerificationFunction"][]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!", ...|>] -->

## Properties and Relations

Find an equational proof:

```wl
p = TFindProof[((a \[CircleTimes] b) \[CircleTimes] c) \[CircleTimes] d == a \[CircleTimes] (b \[CircleTimes] (c \[CircleTimes] d)), {(x_ \[CircleTimes] y_) \[CircleTimes] z_ -> x_ \[CircleTimes] (y_ \[CircleTimes] z_)}, "ProofForm" -> "TProofObject"]
```

<!-- => a TProofObject summary box: Type Equational, Status Proved, Steps 2 -->

The `"ProofFunction"` checks the proof:

```wl
p["ProofFunction"][p["Theorems"]]
```

<!-- => Success["ProofFunction", <|"MessageTemplate" -> "Success!"|>] -->

The `"ProofObject"` property gives the equivalent [ProofObject]():

```wl
p["ProofObject"]
```

<!-- => a ProofObject summary box, logic EquationalLogic -->

[TToProofObject]() gives the same [ProofObject]():

```wl
TToProofObject[p] === p["ProofObject"]
```

<!-- => True -->

---

Every [TProofObject]() also exposes its raw TSTP derivation text (for general proofs) and a formatted [Notebook]():

```wl
p = TFindProof["TPTP" -> "fof(rule, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).\n"]
```

<!-- => a TProofObject summary box: Type FirstOrder, Status Theorem -->

```wl
StringQ[p["TPTP"]]
```

<!-- => True -->

```wl
Head[p["ProofNotebook"]]
```

<!-- => Notebook -->

## Possible Issues

An unknown property gives a [Missing]() value:

```wl
TFindProof[((a \[CircleTimes] b) \[CircleTimes] c) \[CircleTimes] d == a \[CircleTimes] (b \[CircleTimes] (c \[CircleTimes] d)), {(x_ \[CircleTimes] y_) \[CircleTimes] z_ -> x_ \[CircleTimes] (y_ \[CircleTimes] z_)}, "ProofForm" -> "TProofObject"]["Foo"]
```

<!-- => Missing["UnknownProperty", "Foo"] -->

---

[TToProofObject]() returns a [Failure]() for non-equational proof types, since built-in [ProofObject]() supports only `"EquationalLogic"` and `"Predicate/EquationalLogic"`:

```wl
Quiet[TToProofObject[TFindProof["TPTP" -> "fof(a, axiom, q(a)).\nfof(g, conjecture, q(a)).\n"]]]
```

<!-- => a Failure: Built-in ProofObject only supports EquationalLogic and Predicate/EquationalLogic -->

---

`"VerificationFunction"` rejects tampered proofs, such as an unsound ground resolution step:

```wl
TProofObject[<|"ProofType" -> "FirstOrder", "Logic" -> "FirstOrderLogic", "Status" -> "Theorem", "Steps" -> <|{"Axiom", "a1"} -> <|"Statement" -> HoldForm["p"[]], "Role" -> "axiom", "Proof" -> <||>|>, {"Axiom", "a2"} -> <|"Statement" -> HoldForm["q"[]], "Role" -> "axiom", "Proof" -> <||>|>, {"Conclusion", "c1"} -> <|"Statement" -> HoldForm[False], "Role" -> "plain", "Proof" -> <|"Rule" -> "Resolution", "Inputs" -> {{"Axiom", "a1"}, {"Axiom", "a2"}}|>|>|>|>]["VerificationFunction"][]
```

<!-- => Failure["ProofVerificationFailed", ...] -->

---

When no proof is found, [TFindProof]() gives a [Failure]() rather than a [TProofObject]():

```wl
TFindProof[a == c, {a == b}, "ProofForm" -> "TProofObject"]
```

<!-- => a Failure: "No proof was found: the completion saturated without joining the two sides of the conjecture." -->
