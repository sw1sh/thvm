(* Tests for general TProofObject across Equational, Predicate/EquationalLogic,
   FirstOrder (FOF/CNF), TypedFirstOrder (TF0), TypedArithmetic (TFA),
   HigherOrder (THF), and FiniteModel (FNT/SAT), including ProofDataset,
   ProofGraph, AxiomDependencyGraph, ProofFunction/VerificationFunction,
   ProofNotebook, tamper detection, and TToProofObject. *)

(* 1. EquationalLogic preserves exact original ProofObject structure. *)
VerificationTest[
    Module[{p, po},
        p = TFindProof[
            ((a \[CircleTimes] b) \[CircleTimes] c) \[CircleTimes] d == a \[CircleTimes] (b \[CircleTimes] (c \[CircleTimes] d)),
            {(x_ \[CircleTimes] y_) \[CircleTimes] z_ -> x_ \[CircleTimes] (y_ \[CircleTimes] z_)},
            "ProofForm" -> "TProofObject", TimeConstraint -> 10];
        po = TToProofObject[p];
        {Head[p], p["ProofType"], p["Logic"], Head[po], Head[p["ProofFunction"][]], Head[p["VerificationFunction"][]]}
    ],
    {TProofObject, "Equational", "EquationalLogic", ProofObject, Success, Success},
    TestID -> "ATP/tproofobject/equational-unchanged"
]

(* 2. Predicate/EquationalLogic preserves exact original ProofObject structure. *)
VerificationTest[
    Module[{p, po},
        p = TFindProof[
            mortal[socrates],
            {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]},
            "TProofObject", TimeConstraint -> 10];
        po = TToProofObject[p];
        {Head[p], p["ProofType"], p["Logic"], Head[po], po[[1]], Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "Equational", "Predicate/EquationalLogic", ProofObject, "Predicate/EquationalLogic", Success},
    TestID -> "ATP/tproofobject/predicate-equational-unchanged"
]

(* 3. FirstOrder (FOF) in-process default TFindProof["TPTP" -> text] returns general TProofObject. *)
VerificationTest[
    Module[{fof, p, fail},
        fof = "fof(rule, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a)).\n";
        p = TFindProof["TPTP" -> fof, TimeConstraint -> 10];
        fail = Quiet[TToProofObject[p], TToProofObject::nonequational];
        {
            Head[p],
            p["ProofType"],
            p["Logic"],
            p["Status"],
            p["UsedAxioms"],
            Head[p["ProofDataset"]],
            GraphQ[p["ProofGraph"]],
            GraphQ[p["AxiomDependencyGraph"]],
            Head[p["ProofNotebook"]],
            Head[p["ProofFunction"][]],
            Head[p["VerificationFunction"][]],
            p["ProofLength"] > 0,
            Head[fail]
        }
    ],
    {TProofObject, "FirstOrder", "FirstOrderLogic", "Theorem", {"rule", "fact"}, Dataset, True, True, Notebook, Success, Success, True, Failure},
    TestID -> "ATP/tproofobject/first-order-fof"
]

(* 4. TypedFirstOrder (TF0) in-process TProofObject carries Types and passes ProofFunction. *)
VerificationTest[
    Module[{tf0, p},
        tf0 = "tff(t_type, type, t: $tType).\ntff(p_type, type, p: t > $o).\ntff(q_type, type, q: t > $o).\ntff(a_type, type, a: t).\ntff(qa, axiom, q(a)).\ntff(qp, axiom, ! [X: t] : (q(X) => p(X))).\ntff(goal, conjecture, p(a)).\n";
        p = TFindProof["TPTP" -> tf0, TimeConstraint -> 10];
        {Head[p], p["ProofType"], p["Logic"], p["Status"], Length[p["Types"]] > 0, p["UsedAxioms"], GraphQ[p["ProofGraph"]], Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "TypedFirstOrder", "TypedFirstOrderLogic", "Theorem", True, {"qa", "qp"}, True, Success},
    TestID -> "ATP/tproofobject/typed-first-order-tf0"
]

(* 5. TypedArithmetic (TFA) in-process TProofObject checks arithmetic certificates. *)
VerificationTest[
    Module[{tfa, p},
        tfa = "tff(a_type, type, a: $int).\ntff(b_type, type, b: $int).\ntff(h1, axiom, $less(a, b)).\ntff(h2, axiom, $less(b, $sum(a, 1))).\ntff(g, conjecture, $false).\n";
        p = TFindProof["TPTP" -> tfa, TimeConstraint -> 10];
        {Head[p], p["ProofType"], p["Logic"], p["Status"], GraphQ[p["ProofGraph"]], Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "TypedArithmetic", "TypedArithmeticLogic", "Theorem", True, Success},
    TestID -> "ATP/tproofobject/typed-arithmetic-tfa"
]

(* 6. HigherOrder (THF) in-process TProofObject. *)
VerificationTest[
    Module[{thf, p},
        thf = "thf(a_type, type, a: $i).\nthf(p_type, type, p: $i > $o).\nthf(ax1, axiom, ! [F: $i > $o] : (F @ a)).\nthf(goal, conjecture, p @ a).\n";
        p = TFindProof["TPTP" -> thf, TimeConstraint -> 10];
        {Head[p], p["ProofType"], p["Logic"], p["Status"], GraphQ[p["ProofGraph"]], Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "HigherOrder", "HigherOrderLogic", "Theorem", True, Success},
    TestID -> "ATP/tproofobject/higher-order-thf"
]

(* 7. FiniteModel (FNT) disproof TProofObject carries parsed Model and verifies. *)
VerificationTest[
    Module[{fnt, p},
        fnt = "fof(ax1, axiom, p(a)).\nfof(goal, conjecture, p(b)).\n";
        p = TFindProof["TPTP" -> fnt, TimeConstraint -> 10];
        {Head[p], p["ProofType"], p["Status"], AssociationQ[p["Model"]], Length[p["Model"]["Domain"]] >= 1, Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "FiniteModel", "CounterSatisfiable", True, True, Success},
    TestID -> "ATP/tproofobject/finite-model-fnt"
]

(* 8. Tamper rejection: missing conclusion, out-of-order parent, bad Farkas multiplier, unsound ground resolution. *)
VerificationTest[
    Module[{badNoConc, badOrder, badCert, badRes},
        badNoConc = TProofObject[<|
            "ProofType" -> "FirstOrder", "Logic" -> "FirstOrderLogic", "Status" -> "Theorem",
            "Steps" -> <|{"Axiom", "a1"} -> <|"Statement" -> HoldForm["p"[]], "Role" -> "axiom", "Proof" -> <||>|>|>
        |>];
        badOrder = TProofObject[<|
            "ProofType" -> "FirstOrder", "Logic" -> "FirstOrderLogic", "Status" -> "Theorem",
            "Steps" -> <|
                {"Conclusion", "c1"} -> <|"Statement" -> HoldForm[False], "Role" -> "plain",
                    "Proof" -> <|"Rule" -> "Resolution", "Inputs" -> {{"Axiom", "a1"}, {"Axiom", "a2"}}|>|>,
                {"Axiom", "a1"} -> <|"Statement" -> HoldForm["p"[]], "Role" -> "axiom", "Proof" -> <||>|>,
                {"Axiom", "a2"} -> <|"Statement" -> HoldForm[Not["p"[]]], "Role" -> "axiom", "Proof" -> <||>|>
            |>
        |>];
        badCert = TProofObject[<|
            "ProofType" -> "TypedArithmetic", "Logic" -> "TypedArithmeticLogic", "Status" -> "Theorem",
            "Steps" -> <|
                {"Conclusion", "c1"} -> <|"Statement" -> HoldForm[False], "Role" -> "plain",
                    "Proof" -> <|"Rule" -> "ArithmeticLemma", "Inputs" -> {},
                        "Certificate" -> {<|"Step" -> "sum", "Combination" -> <|"h1" -> -1|>, "Constant" -> 1|>}|>|>
            |>
        |>];
        badRes = TProofObject[<|
            "ProofType" -> "FirstOrder", "Logic" -> "FirstOrderLogic", "Status" -> "Theorem",
            "Steps" -> <|
                {"Axiom", "a1"} -> <|"Statement" -> HoldForm["p"[]], "Role" -> "axiom", "Proof" -> <||>|>,
                {"Axiom", "a2"} -> <|"Statement" -> HoldForm["q"[]], "Role" -> "axiom", "Proof" -> <||>|>,
                {"Conclusion", "c1"} -> <|"Statement" -> HoldForm[False], "Role" -> "plain",
                    "Proof" -> <|"Rule" -> "Resolution", "Inputs" -> {{"Axiom", "a1"}, {"Axiom", "a2"}}|>|>
            |>
        |>];
        Head[#["ProofFunction"][]] & /@ {badNoConc, badOrder, badCert, badRes}
    ],
    {Failure, Failure, Failure, Failure},
    TestID -> "ATP/tproofobject/tamper-rejection"
]

(* 9. WL expression Method -> {"Clausal", ...} with ProofForm -> "TProofObject" returns TProofObject. *)
VerificationTest[
    Module[{p},
        p = TFindProof[
            mortal[socrates],
            {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]},
            Method -> {"Clausal", "Strategy" -> "Superposition"}, "ProofForm" -> "TProofObject", TimeConstraint -> 15];
        {Head[p], p["ProofType"], p["Theorem"], Head[p["ProofFunction"][]]}
    ],
    {TProofObject, "FirstOrder", mortal[socrates], Success},
    TestID -> "ATP/tproofobject/wl-clausal-proof-form"
]
