(* TFindProof's clausal routes. The expression tests use the FindProof program.
   The "TPTP" -> text tests use the LibraryLink prover. *)

(* The syllogism cites the rule and the fact it needs; the fact about plato is left out. *)
VerificationTest[
    TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates], man[plato]},
        "UsedAxioms", Method -> "Clausal", TimeConstraint -> 20],
    {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]},
    TestID -> "ATP/clausal/used-axioms-syllogism"
]

(* A case split completion cannot make: r[a] from p[x] | q[x], p => r and q => r. *)
VerificationTest[
    TFindProof[r[a], {ForAll[x, Or[p[x], q[x]]], ForAll[x, Implies[p[x], r[x]]], ForAll[x, Implies[q[x], r[x]]]},
        {"Status", "UsedAxioms"}, Method -> "Clausal", TimeConstraint -> 20],
    <|"Status" -> "Proved", "UsedAxioms" -> {ForAll[x, Or[p[x], q[x]]], ForAll[x, Implies[p[x], r[x]]], ForAll[x, Implies[q[x], r[x]]]}|>,
    TestID -> "ATP/clausal/non-horn-case-split"
]

(* Equality and patterns: a pattern axiom is universally quantified. *)
VerificationTest[
    TFindProof[f[f[f[f[c]]]] == c, {f[f[x_]] == x_, g[y_] == y_}, "UsedAxioms", Method -> "Clausal", TimeConstraint -> 20],
    {f[f[x_]] == x_},
    TestID -> "ATP/clausal/equality-patterns"
]

(* A conjecture that does not follow is not proved, and "UsedAxioms" says why. *)
VerificationTest[
    {MemberQ[{"Refuted", "Failed", "TimedOut"}, TFindProof[mortal[zeus], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, "Status", Method -> "Clausal", TimeConstraint -> 5]],
     Replace[TFindProof[mortal[zeus], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, "UsedAxioms", Method -> "Clausal", TimeConstraint -> 5], f_Failure :> {f[[1]], f[[2, "Tag"]]}]},
    {True, {"TFindProof", "noproof"}},
    TestID -> "ATP/clausal/non-theorem"
]

(* The proof is TSTP text whose leaves cite the axioms. *)
VerificationTest[
    StringContainsQ[TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, "TPTP", Method -> "Clausal", TimeConstraint -> 20], "SZS output start"],
    True,
    TestID -> "ATP/clausal/tptp-proof"
]

(* A ProofObject needs the equational methods. *)
VerificationTest[
    Replace[TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]}, Method -> "Clausal"], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "clausalspec"},
    {TFindProof::clausalspec},
    TestID -> "ATP/clausal/no-proofobject"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        Replace[TFindProof[mortal[socrates], {man[socrates]}, "Status", Method -> "Clausal"], f_Failure :> {f[[1]], f[[2, "Tag"]]}]],
    {"TFindProof", "noclausal"},
    {TFindProof::noclausal},
    TestID -> "ATP/clausal/no-binary"
]

(* $AtpClausalProver says whether the engine is there without running anything. *)
VerificationTest[
    {StringQ[$AtpClausalProver],
     Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &}, $AtpClausalProver]},
    {True, None},
    TestID -> "ATP/clausal/prover-path"
]

(* "TPTP" -> text: a problem as TypeTheory's exporter writes it, typed tff, which FindProof reads as
   it stands.  The results stay in TPTP's terms: the SZS word and the names of the formulas the
   proof cites, in the order the problem writes them. *)
$atpClausalTyped = "tff(t_type, type, t: $tType).
tff(p_type, type, p: t > $o).
tff(q_type, type, q: t > $o).
tff(a_type, type, a: t).
tff(b_type, type, b: t).
tff(qa, axiom, q(a)).
tff(pb, axiom, p(b)).
tff(qp, axiom, ! [X: t] : (q(X) => p(X))).
tff(goal, conjecture, p(a)).
";

VerificationTest[
    TFindProof["TPTP" -> $atpClausalTyped, {"Status", "UsedAxioms"}, Method -> "Clausal", TimeConstraint -> 20],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"qa", "qp"}|>,
    TestID -> "ATP/clausal/tptp-text-typed"
]

VerificationTest[
    With[{text = "tff(r_type,type,r:$tType).\ntff(n_type,type,n:$tType).\ntff(p_type,type,p:r>$o).\ntff(f_type,type,f:n>r).\ntff(a,axiom, ! [X:r] : p(X)).\ntff(g,conjecture, ! [Y:n] : p(f(Y)))."},
        With[{proof = TFindProof["TPTP" -> text, "TPTP", TimeConstraint -> 20]},
            StringQ[proof] && StringContainsQ[proof, "Y:n"] && StringContainsQ[proof, "proof_witness_"] &&
                StringContainsQ[proof, RegularExpression["bind\\(Y,[^\\n]*\\[f[0-9]+_neg\\]"]]
        ]
    ],
    True,
    TestID -> "ATP/clausal/tptp-typed-proof-skolem-binding"
]

(* Arithmetic decides the conjecture, so the proof cites no axiom. *)
VerificationTest[
    TFindProof["TPTP" -> "tff(goal, conjecture, ! [X: $int] : $less(X, $sum(X, 1))).", {"Status", "UsedAxioms"}, TimeConstraint -> 20],
    <|"Status" -> "Theorem", "UsedAxioms" -> {}|>,
    TestID -> "ATP/clausal/tptp-text-arithmetic"
]

(* The decision cites the axiom it read: n > 0 gives n + n > 1 over the integers. *)
VerificationTest[
    TFindProof["TPTP" -> "tff(n_type, type, n: $int).\ntff(pos, axiom, $less(0, n)).\ntff(goal, conjecture, $less(1, $sum(n, n))).", {"Status", "UsedAxioms"}, TimeConstraint -> 20],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"pos"}|>,
    TestID -> "ATP/clausal/tptp-text-arithmetic-premise"
]

VerificationTest[
    TFindProof["TPTP" -> "fof('ax one', axiom, p(a)).\nfof(unused, axiom, q(b)).\nfof(g, conjecture, p(a)).", "UsedAxioms", TimeConstraint -> 20],
    {"ax one"},
    TestID -> "ATP/clausal/tptp-text-quoted-name"
]

VerificationTest[
    StringContainsQ[TFindProof["TPTP" -> $atpClausalTyped, "TPTP", TimeConstraint -> 20], "SZS output start"],
    True,
    TestID -> "ATP/clausal/tptp-text-proof"
]

(* A conjecture that does not follow: the SZS word, and no premises. *)
VerificationTest[
    With[{text = "tff(t_type, type, t: $tType).\ntff(p_type, type, p: t > $o).\ntff(a_type, type, a: t).\ntff(b_type, type, b: t).\ntff(pa, axiom, p(a)).\ntff(goal, conjecture, p(b))."},
        {MemberQ[{"CounterSatisfiable", "GaveUp", "Timeout"}, TFindProof["TPTP" -> text, "Status", TimeConstraint -> 5]],
         Replace[TFindProof["TPTP" -> text, "UsedAxioms", TimeConstraint -> 5], f_Failure :> {f[[1]], f[[2, "Tag"]]}]}],
    {True, {"TFindProof", "noproof"}},
    TestID -> "ATP/clausal/tptp-text-non-theorem"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        {$TPTPInProcess, TFindProof["TPTP" -> $atpClausalTyped, "Status"]}
    ],
    {True, "Theorem"},
    TestID -> "ATP/clausal/tptp-text-no-binary"
]

VerificationTest[
    With[{text = "fof(side, axiom, ! [X] : (q(X) | p(f(X)))).\nfof(target, axiom, (~p(f(a)) | q(a))).\nfof(g, conjecture, q(a))."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> text, {"Status", "UsedAxioms"},
                Method -> {"Clausal", "ForwardSubsumptionResolution" -> True}, TimeConstraint -> 20]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"side", "target"}|>,
    TestID -> "ATP/clausal/tptp-text-forward-subsumption-resolution"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> $atpClausalTyped, "Status",
        Method -> {"Clausal", "ForwardSubsumptionResolution" -> "Unsupported"}]],
    True,
    {TFindProof::clausalfsr},
    TestID -> "ATP/clausal/invalid-forward-subsumption-resolution"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpRunLimited =
        Function[{argv, seconds, merge},
            <|"Output" -> If[MemberQ[argv, "--fol-fsr=2"], "% SZS status Theorem\n", ""],
                "TimedOut" -> False|>]},
        TFindProof[q[a], {q[a]}, "Status",
            Method -> {"Clausal", "ForwardSubsumptionResolution" -> "Discount"}]
    ],
    "Proved",
    TestID -> "ATP/clausal/forward-subsumption-resolution-process-argument"
]

VerificationTest[
    With[{
        prove = Function[{text, seconds},
            TFindProof["TPTP" -> text, "Status", TimeConstraint -> seconds]
        ]
    },
        {
            prove[$atpClausalTyped, 20],
            prove["tff(g, conjecture, (", 20],
            prove[$atpClausalTyped, 0],
            prove[$atpClausalTyped, 20]
        }
    ],
    {"Theorem", "Error", "Timeout", "Theorem"},
    TestID -> "ATP/clausal/tptp-text-reuse-after-error-and-timeout"
]

VerificationTest[
    With[{large = StringRepeat["% deadline check\n", 500000] <> $atpClausalTyped},
        {
            TFindProof["TPTP" -> large, "Status", TimeConstraint -> .001],
            TFindProof["TPTP" -> $atpClausalTyped, "Status", TimeConstraint -> 20]
        }
    ],
    {"Timeout", "Theorem"},
    TestID -> "ATP/clausal/tptp-text-cooperative-deadline"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`$atpTptpSolveFn = $Failed},
        {$TPTPInProcess, FailureQ[TFindProof["TPTP" -> $atpClausalTyped, "Status"]]}
    ],
    {False, True},
    {TFindProof::notptplink},
    TestID -> "ATP/clausal/tptp-text-native-entry-required"
]

VerificationTest[
    Block[{
        WolframInstitute`THVMLink`ATP`$TPTPInProcess = True,
        WolframInstitute`THVMLink`ATP`Private`$atpTptpSolveFn = (StringToByteArray["Theorem"] &)
    },
        TFindProof["TPTP" -> $atpClausalTyped, "Status"]
    ],
    "Error",
    TestID -> "ATP/clausal/tptp-text-invalid-native-response"
]

(* "ProofSteps": the proof as steps.  A formula reads into String heads, names as written, sorts
   kept, held so that nothing in it evaluates; text that is no fof, tff or cnf formula stays text. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpTstpFormula /@ {
        "! [X: $int, Y: t] : (p(X) => ~ q(Y, 'a b'))",
        "(a = b | f(X) != \"c\" | $less($sum(X, -1), 3/2))",
        "? [Z] : ((p <=> q) & (r <~> s) & (p ~| q))",
        "$ite(p & q, a, b) = c",
        "(X = X | ~ ~ p)",
        "p @ q"},
    {
        HoldForm[ForAll[{Typed[Global`X_, "$int"], Typed[Global`Y_, "t"]}, Implies["p"[Global`X_], ! "q"[Global`Y_, "a b"[]]]]],
        HoldForm[Or[Equal["a"[], "b"[]], Unequal["f"[Global`X_], "\"c\""[]], "$less"["$sum"[Global`X_, "-1"[]], "3/2"[]]]],
        HoldForm[Exists[{Global`Z_}, And[Equivalent["p"[], "q"[]], Xor["r"[], "s"[]], ! Or["p"[], "q"[]]]]],
        HoldForm[Equal["$ite"[And["p"[], "q"[]], "a"[], "b"[]], "c"[]]],
        HoldForm[Or[Equal[Global`X_, Global`X_], ! ! "p"[]]],
        "p @ q"},
    TestID -> "ATP/clausal/tstp-read"
]

(* An annotation reads as a general term, the TPTP terms in it as formulas' terms. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpTstpGeneral[
        "introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h1:1], 1), product(q1, h9, $fot(sk_Y)), sum([c1:1, h2:1, q1:-1], -1)])])"],
    "introduced"["tautology", {"arithmetic_lemma", "certificate"[{
        "cut"["c1", {"h1" -> 1}, 1],
        "product"["q1", "h9", "sk_Y"[]],
        "sum"[{"c1" -> 1, "h2" -> 1, "q1" -> -1}, -1]}]}],
    TestID -> "ATP/clausal/tstp-general-term"
]

VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpTstpGeneral["inference(instantiation, [status(thm), bind(X, $sum(sk_Y, -1))], [tv5])"],
    "inference"["instantiation", {"status"["thm"], "bind"["X", "$sum"["sk_Y"[], "-1"[]]]}, {"tv5"}],
    TestID -> "ATP/clausal/tstp-general-bind"
]

VerificationTest[
    With[
        {steps = WolframInstitute`THVMLink`ATP`Private`atpProofSteps[
            "thf(thwi,plain,(~ (two = two)),inference(instantiation,[status(thm)]," <>
            "[thwn:[bind(N,$thf(two)),bind(M,$thf(one))]])).\n"
        ]},
        {steps[[1]]["Parents"], steps[[1]]["Bindings"]}
    ],
    {{"thwn"}, <|"N" -> "two"[], "M" -> "one"[]|>},
    TestID -> "ATP/clausal/tstp-parent-witnesses"
]

VerificationTest[
    With[
        {steps = WolframInstitute`THVMLink`ATP`Private`atpProofSteps[
            "thf(i,plain,p,inference(instantiation,[status(thm)]," <>
            "[n:[bind(F,$thf((^ [X:$i] : X)))]])).\n"
        ]},
        {steps[[1]]["Parents"], steps[[1]]["Bindings"]}
    ],
    {{"n"}, <|"F" -> "(^ [X:$i] : X)"|>},
    TestID -> "ATP/clausal/tstp-parent-abstraction"
]

VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpClausalUsedNames[
        "thf(c,conjecture,? [N:$i>$i] : ! [X:$i] : ((N @ X) = X)).",
        "thf(t,type,ident:$i>$i,file('input',ident_t)).\n" <>
        "thf(d,definition,(ident = (^ [Y:$i] : Y)),file('input',ident_d)).\n" <>
        "thf(g,conjecture,? [N:$i>$i] : ! [X:$i] : ((N @ X) = X),file('input',c)).\n"
    ],
    {"ident_d"},
    TestID -> "ATP/clausal/tstp-included-type-not-premise"
]

(* A decided conjecture's proof (tests/atp/data/tfa/shifted.p) read into steps. *)
$atpClausalShiftedProof = "% SZS output start Proof for shifted.p
tff(sk_Y_type, type, sk_Y: $int).
tff(tv0, conjecture, ! [Y: $int] : ($less(Y, 1) | ~ ($less(g(f(Y)), 0))), file('shifted.p', g_f_nonnegative)).
tff(tv1, negated_conjecture, ~ (! [Y: $int] : ($less(Y, 1) | ~ ($less(g(f(Y)), 0)))), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, (~ $less(sk_Y, 1) & $less(g(f(sk_Y)), 0)), inference(skolemize, [status(esa), new_symbols(skolem, [sk_Y]), bind(Y, sk_Y)], [tv1])).
tff(tv3, plain, (~ $less(g(f(sk_Y)), 0) | $less(sk_Y, 1) | $sum(g(f(sk_Y)), 1) != sk_Y), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h1:1], 1), sum([c1:1, h2:1, h3:1], -1)])])).
tff(tv4, axiom, ! [X: $int] : ($less(X, 0) | g(f($sum(X, 1))) = X), file('shifted.p', g_f_shift)).
tff(tv5, plain, ! [X: $int] : ($less(X, 0) | g(f($sum(X, 1))) = X), inference(clausify, [status(thm)], [tv4])).
tff(tv6, plain, ($less($sum(sk_Y, -1), 0) | g(f($sum($sum(sk_Y, -1), 1))) = $sum(sk_Y, -1)), inference(instantiation, [status(thm), bind(X, $sum(sk_Y, -1))], [tv5])).
tff(tv7, plain, ($less(sk_Y, 1) | $sum(g(f(sk_Y)), 1) = sk_Y), inference(theory_normalization, [status(thm)], [tv6])).
tff(tv8, plain, $false, inference(resolution, [status(thm)], [tv2, tv3, tv7])).
% SZS output end Proof for shifted.p
";

VerificationTest[
    With[{steps = WolframInstitute`THVMLink`ATP`Private`atpProofSteps[$atpClausalShiftedProof]},
        {Length[steps],
         Union[Keys /@ steps],
         Lookup[steps, "Inference"],
         steps[[1]]["Formula"],
         steps[[2]]["Parents"],
         steps[[5]]["Certificate"],
         MatchQ[steps[[5]]["Formula"], HoldForm[_Or]],
         MatchQ[steps[[8]]["Bindings"], <|"X" -> Except[_String, _String[___]]|>],
         MatchQ[steps[[4]]["Bindings"], <|"Y" -> Except[_String, _String[___]]|>],
         steps[[-1]]["Formula"]}],
    {10,
     {{"Name", "Role", "Formula", "Inference", "Parents", "Bindings", "Certificate"}},
     {None, "file", "negated_conjecture", "skolemize", "arithmetic_lemma", "file", "clausify", "instantiation",
      "theory_normalization", "resolution"},
     "sk_Y: $int",
     {"g_f_nonnegative"},
     {<|"Step" -> "cut", "Name" -> "c1", "Combination" -> <|"h1" -> 1|>, "Denominator" -> 1|>,
      <|"Step" -> "sum", "Combination" -> <|"c1" -> 1, "h2" -> 1, "h3" -> 1|>, "Constant" -> -1|>},
     True, True, True, HoldForm[False]},
    TestID -> "ATP/clausal/proof-steps-read"
]

(* The completion route's proof as TPTP: its variables upper-case, a name that is no TPTP lower
   word quoted, and the goal's variables Skolem constants in its negation. *)
VerificationTest[
    {StringContainsQ[TFindProof[f[f[f[a]]] == f[a], {ForAll[x, f[f[x]] == x]}, "TPTP"], "cnf(ax1, axiom, f(f(X)) = X)."],
     StringContainsQ[TFindProof["InverseOfInverse", "AbelianGroupAxioms", "TPTP"],
        "cnf(negated_conjecture, negated_conjecture, 'OverBar'('OverBar'(sk_X1)) != sk_X1)."]},
    {True, True},
    TestID -> "ATP/clausal/completion-tptp"
]

(* The completion route's proof ("TPTP", a cnf refutation) read the same way. *)
VerificationTest[
    With[{steps = TFindProof[f[f[f[a]]] == f[a], {ForAll[x, f[f[x]] == x]}, "ProofSteps"]},
        {ListQ[steps] && AllTrue[steps, AssociationQ],
         MemberQ[steps, KeyValuePattern[{"Role" -> "axiom", "Inference" -> None}]],
         Lookup[Last[steps], {"Name", "Inference", "Formula"}]}],
    {True, True, {"contradiction", "rw", HoldForm[False]}},
    TestID -> "ATP/clausal/proof-steps-completion"
]

(* End to end: n > 0 gives n + n > 1 over the integers, decided with a certified lemma. *)
VerificationTest[
    With[{steps = TFindProof["TPTP" -> "tff(n_type, type, n: $int).\ntff(pos, axiom, $less(0, n)).\ntff(goal, conjecture, $less(1, $sum(n, n))).",
            "ProofSteps", TimeConstraint -> 20]},
        {ListQ[steps] && AllTrue[steps, AssociationQ],
         MemberQ[steps, KeyValuePattern[{"Inference" -> "file", "Parents" -> {"pos"}}]],
         MemberQ[steps, KeyValuePattern[{"Role" -> "conjecture", "Parents" -> {"goal"}}]],
         MemberQ[steps, KeyValuePattern[{"Inference" -> "arithmetic_lemma", "Certificate" -> {___, KeyValuePattern["Step" -> "sum"]}}]],
         steps[[-1]]["Formula"]}],
    {True, True, True, True, HoldForm[False]},
    TestID -> "ATP/clausal/tptp-text-proof-steps"
]

VerificationTest[
    Module[{problem, results, steps},
        problem = "cnf(eq,axiom,f(X)=X).\ncnf(unused,axiom,g(a)=a).\ncnf(goal,negated_conjecture,f(f(f(a)))!=a).";
        results = Table[
            TFindProof["TPTP" -> problem, {"Status", "UsedAxioms", "ProofSteps"},
                Method -> {"Clausal", "ShortenProof" -> setting}, TimeConstraint -> 5],
            {setting, {False, True, False}}
        ];
        steps = Lookup[results, "ProofSteps"];
        {
            AllTrue[results, #["Status"] === "Unsatisfiable" && #["UsedAxioms"] === {"eq"} &],
            AllTrue[steps, ListQ[#] && Last[#]["Formula"] === HoldForm[False] &],
            Length[steps[[2]]] < Length[steps[[1]]],
            First[steps] === Last[steps]
        }
    ],
    {True, True, True, True},
    TestID -> "ATP/clausal/shorten-per-call"
]

VerificationTest[
    With[{result = TFindProof[
        "TPTP" -> "tcf (s_type, type, s: $tType).\ntcf(p_type, type, p: s > $o).\ntcf(q_type, type, q: s > $o).\ntcf(c_type, type, c: s).\ntcf (step, axiom, ! [X: s] : ~p(X) | q(X)).\ntcf(seed, axiom, p(c)).\ntcf (goal, negated_conjecture, ~q(c)).",
        {"Status", "UsedAxioms"}, TimeConstraint -> 10
    ]}, Lookup[result, {"Status", "UsedAxioms"}]],
    {"Unsatisfiable", {"step", "seed"}},
    TestID -> "ATP/clausal/tcf-text-in-process"
]

VerificationTest[
    With[{text = "fof(bridge, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\nfof(noise, axiom, r(b)).\nfof(goal, conjecture, q(a))."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                TFindProof["TPTP" -> text, "Status",
                    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}, TimeConstraint -> 10],
                TFindProof["TPTP" -> text, {"Status", "UsedAxioms"},
                    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2,
                        "ForwardSubsumptionResolution" -> "Discount"}, TimeConstraint -> 10],
                TFindProof["TPTP" -> text, "Status",
                    Method -> {"Clausal", "AxiomRelevance" -> "MePo"}, TimeConstraint -> 0],
                TFindProof["TPTP" -> text, "Status", TimeConstraint -> 10]
            }
        ]
    ],
    {"GaveUp", <|"Status" -> "Theorem", "UsedAxioms" -> {"bridge", "fact"}|>, "Timeout", "Theorem"},
    TestID -> "ATP/clausal/tptp-text-mepo-premise-limit"
]

VerificationTest[
    With[{text = StringJoin[
        "tff(list_type,type,list:$tType>$tType).\n",
        "tff(nil_type,type,nil:!>[A:$tType]:list(A)).\n",
        "tff(len_type,type,len:!>[A:$tType]:list(A)>$int).\n",
        "tff(len_nil,axiom,![A:$tType]:len(A,nil(A))=0).\n",
        "tff(goal,conjecture,![A:$tType]:$lesseq(0,len(A,nil(A)))).\n"
    ]},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, TimeConstraint -> 10]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"len_nil"}|>,
    TestID -> "ATP/clausal/tf1-arithmetic-in-process"
]

VerificationTest[
    With[{problems = {
        "fof(bridge,axiom,![X]:(p(X)=>q(X))).\nfof(fact,axiom,p(a)).\nfof(goal,conjecture,?[X]:q(X)).",
        StringJoin[
            "tff(p_type,type,p:!>[A:$tType]:A>$o).\n",
            "tff(q_type,type,q:!>[A:$tType]:A>$o).\n",
            "tff(bridge,axiom,![A:$tType,X:A]:(p(A,X)=>q(A,X))).\n",
            "tff(fact,axiom,p($o,$false)).\n",
            "tff(goal,conjecture,q($o,$false)).\n"
        ]
    }},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            Function[text, {
                TFindProof["TPTP" -> text, "Status", TimeConstraint -> 10,
                    Method -> {"Clausal", "AxiomRelevance" -> {"SInE", "SineDepth" -> 1}}],
                TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, TimeConstraint -> 10,
                    Method -> {"Clausal", "AxiomRelevance" -> {"SInE", "SineDepth" -> 2}}]
            }] /@ problems
        ]
    ],
    ConstantArray[{"GaveUp", <|"Status" -> "Theorem", "UsedAxioms" -> {"bridge", "fact"}|>}, 2],
    TestID -> "ATP/clausal/tptp-sine-depth"
]

VerificationTest[
    With[{text = StringJoin[
        "fof(bridge,axiom,![X]:(p(X)=>q(X))).\n",
        "fof(fact,axiom,p(a)).\n",
        "fof(padding,axiom,![X]:(q(X)|r(X))).\n",
        "fof(goal,conjecture,?[X]:q(X)).\n"
    ]},
        Function[args, TFindProof["TPTP" -> text, "Status", TimeConstraint -> 10,
            Method -> {"Clausal", "AxiomRelevance" -> Prepend[args, "SInE"]}]] /@ {{1, 2, 0}, {2, 2, 0}, {1, 2, 3}}
    ],
    {"GaveUp", "Theorem", "Theorem"},
    TestID -> "ATP/clausal/tptp-sine-trigger-options"
]

VerificationTest[
    With[{text = "fof(pos,axiom,![X]:p(X)).\nfof(neg,axiom,~p(a)).\nfof(goal,conjecture,q(a))."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            Function[sos,
                TFindProof[
                    "TPTP" -> text,
                    "Status",
                    Method -> {
                        "Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2, "SetOfSupport" -> sos
                    },
                    TimeConstraint -> 10
                ]
            ] /@ {True, False, True}
        ]
    ],
    {"GaveUp", "Theorem", "GaveUp"},
    TestID -> "ATP/clausal/tptp-set-of-support-per-call"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        TFindProof[
            q[a], {ForAll[x, Implies[p[x], q[x]]], p[a]}, "Status", Method -> {"Clausal", "SetOfSupport" -> True}
        ]
    ],
    "Proved",
    TestID -> "ATP/clausal/set-of-support-expression-in-process"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> $atpClausalTyped, "Status", Method -> {"Clausal", "SetOfSupport" -> 1}]],
    True,
    {TFindProof::clausalsos},
    TestID -> "ATP/clausal/invalid-set-of-support"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> "fof(goal,conjecture,p(a)).", "Status",
        Method -> {"Clausal", "AxiomRelevance" -> {"SInE", "SineGenerality" -> -1}}]],
    True,
    {TFindProof::sineopts},
    TestID -> "ATP/clausal/tptp-sine-reject-invalid-option"
]

VerificationTest[
    With[{text = StringJoin[
        "tff(p_type,type,p:!>[A:$tType]:A>$o).\n",
        "tff(q_type,type,q:!>[A:$tType]:A>$o).\n",
        "tff(r_type,type,r:$o>$o).\n",
        "tff(bridge,axiom,![A:$tType,X:A]:(p(A,X)=>q(A,X))).\n",
        "tff(fact,axiom,p($o,$false)).\n",
        "tff(noise,axiom,r($ite(n(a),$true,$false))<=>$true).\n",
        "tff(goal,conjecture,q($o,$false)).\n"
    ]},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                TFindProof["TPTP" -> text, "Status", TimeConstraint -> 10,
                    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}],
                TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, TimeConstraint -> 10,
                    Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2}]
            }
        ]
    ],
    {"GaveUp", <|"Status" -> "Theorem", "UsedAxioms" -> {"bridge", "fact"}|>},
    TestID -> "ATP/clausal/tx1-mepo-original-premises"
]

VerificationTest[
    With[{types = StringJoin[
        "tff(a_type,type,a:$tType).\ntff(b_type,type,b:$tType).\n",
        "tff(c_type,type,c:a).\ntff(d_type,type,d:b).\n",
        "tff(f_type,type,f:b>a).\ntff(p_type,type,p:b>$o).\n"
    ]},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof[
                "TPTP" -> types <> "tff(one,axiom,![X:a]:X=c).\ntff(noise,axiom,p(d)).\ntff(goal,conjecture,f(d)=c).",
                {"Status", "UsedAxioms"},
                Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1},
                TimeConstraint -> 10
            ]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"one"}|>,
    TestID -> "ATP/clausal/tf0-mepo-original-premises"
]

VerificationTest[
    TFindProof[
        "TPTP" -> "tff(p_type,type,p:!>[A:$tType]:A>$o).\ntff(first,axiom,p($i,a)).\ntff(second,axiom,~p($i,a)).",
        "Status", TimeConstraint -> 10,
        Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}
    ],
    "GaveUp",
    TestID -> "ATP/clausal/tf1-mepo-no-relevance-seed"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        TFindProof[q[a], {ForAll[x, Implies[p[x], q[x]]], p[a]}, "Status",
            Method -> {"Clausal", "AxiomRelevance" -> "MePo"}]
    ],
    "Proved",
    TestID -> "ATP/clausal/mepo-expression-in-process"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> $atpClausalTyped, "Status",
        Method -> {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 0}]],
    True,
    {TFindProof::clausalpremiselimit},
    TestID -> "ATP/clausal/invalid-mepo-premise-limit"
]

VerificationTest[
    With[{declarations = "thf(p_type, type, p: $i > $o).\nthf(a_type, type, a: $i).\n",
          goal = "thf(goal, conjecture, p @ (@+ [X: $i] : (p @ X)))."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                TFindProof["TPTP" -> declarations <> "thf(fact, axiom, p @ a).\n" <> goal,
                    {"Status", "UsedAxioms"}, TimeConstraint -> 10],
                TFindProof["TPTP" -> declarations <> "thf(empty, axiom, ! [X: $i] : ~ (p @ X)).\n" <> goal,
                    "Status", TimeConstraint -> 10]
            }
        ]
    ],
    {<|"Status" -> "Theorem", "UsedAxioms" -> {"fact"}|>, "GaveUp"},
    TestID -> "ATP/clausal/thf-choice-binders-in-process"
]

VerificationTest[
    With[
        {
            declarations = "thf(p_type, type, p: $i > $o).\nthf(a_type, type, a: $i).\n",
            fact = "thf(fact, axiom, p @ a).\n",
            goal = "thf(goal, conjecture, p @ ((@@- @ $i) @ p))."
        },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                TFindProof[
                    "TPTP" -> declarations <> fact <> "thf(unique, axiom, ! [X: $i] : ((p @ X) => (X = a))).\n" <> goal,
                    {"Status", "UsedAxioms"},
                    Method -> "Clausal",
                    TimeConstraint -> 10
                ],
                MemberQ[{"GaveUp", "Timeout"}, TFindProof[
                    "TPTP" -> declarations <> fact <> "thf(b_type, type, b: $i).\n" <>
                        "thf(second, axiom, p @ b).\nthf(distinct, axiom, a != b).\n" <> goal,
                    "Status",
                    Method -> "Clausal",
                    TimeConstraint -> 3
                ]]
            }
        ]
    ],
    {<|"Status" -> "Theorem", "UsedAxioms" -> {"fact", "unique"}|>, True},
    TestID -> "ATP/clausal/thf-definite-description-in-process"
]

VerificationTest[
    With[{text = StringJoin[
            "thf(list_type, type, list: $tType > $tType).\n",
            "thf(data_type, type, data: $tType).\n",
            "thf(id_type, type, id: !>[A: $tType] : (A > A)).\n",
            "thf(id_rule, axiom, ![A: $tType, X: A] : ((id @ A @ X) = X)).\n",
            "thf(a_type, type, a: list @ data).\n",
            "thf(goal, conjecture, (id @ (list @ data) @ a) = a).\n"
        ]},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, TimeConstraint -> 10]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"id_rule"}|>,
    TestID -> "ATP/clausal/th1-type-instance-in-process"
]

VerificationTest[
    With[{
        tf1 = StringJoin[
            "tff(list_type, type, list: $tType > $tType).\n",
            "tff(nil_type, type, nil: !>[A: $tType] : list(A)).\n",
            "tff(cons_type, type, cons: !>[A: $tType] : (A * list(A)) > list(A)).\n",
            "tff(one_list, axiom, ![A: $tType, L: list(A)] : L = nil(A)).\n",
            "tff(goal, conjecture, ![A: $tType, X: A] : cons(A, X, nil(A)) = nil(A)).\n"
        ],
        tx1 = StringJoin[
            "tff(id_type, type, id: !>[A: $tType] : (A > A)).\n",
            "tff(identity, axiom, ![A: $tType, X: A] : id(A, X) = X).\n",
            "tff(goal, conjecture, ![P: $o] : (id($o, P) <=> P)).\n"
        ]
    },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> #, {"Status", "UsedAxioms"}, TimeConstraint -> 10] & /@ {tf1, tx1, tf1}
        ]
    ],
    {
        <|"Status" -> "Theorem", "UsedAxioms" -> {"one_list"}|>,
        <|"Status" -> "Theorem", "UsedAxioms" -> {"identity"}|>,
        <|"Status" -> "Theorem", "UsedAxioms" -> {"one_list"}|>
    },
    TestID -> "ATP/clausal/tx1-boolean-type-instance-in-process"
]

VerificationTest[
    With[
        {
            text = StringRiffle[
                {
                    "tff(f_type, type, f: $i > $i).",
                    "tff(g_type, type, g: $i > $i).",
                    "tff(a_type, type, a: $i).",
                    "tff(rule, axiom, ! [X: $i] : f(g(X)) = g(f(X))).",
                    "tff(fact, axiom, f(a) = a).",
                    "tff(goal, conjecture, f(g(a)) = g(a))."
                },
                "\n"
            ],
            method = {"Clausal", "Ordering" -> "LPO", "SymbolPrecedence" -> "Arity",
                "SymbolPrecedenceBoost" -> "GoalThenUnits", "SetOfSupport" -> True, "AxiomRelevance" -> "SInE"}
        },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, Method -> method, TimeConstraint -> 10]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"rule", "fact"}|>,
    TestID -> "ATP/clausal/lpo-goal-then-units-in-process"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> $atpClausalTyped, "Status", Method -> {"Clausal", "SymbolPrecedence" -> _String}]],
    True,
    {TFindProof::clausalorder},
    TestID -> "ATP/clausal/precedence-requires-a-named-mode"
]

VerificationTest[
    With[{text = "fof(rule, axiom, p(a) => q(a)).\nfof(fact, axiom, p(a)).\nfof(goal, conjecture, q(a))."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            TFindProof["TPTP" -> text, {"Status", "UsedAxioms"},
                Method -> {"Clausal", "SetOfSupport" -> "All"}, TimeConstraint -> 10]
        ]
    ],
    <|"Status" -> "Theorem", "UsedAxioms" -> {"rule", "fact"}|>,
    TestID -> "ATP/clausal/set-of-support-all-in-process"
]

VerificationTest[
    With[
        {
            text = "fof(bridge, axiom, ! [X] : (p(X) => q(X))).\nfof(fact, axiom, p(a)).\n" <>
                "fof(noise, axiom, r(b)).\nfof(goal, conjecture, q(a)).",
            method = {"Clausal", "SearchSchedule" -> {
                {1, {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}},
                {All, {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 2}}
            }}
        },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                TFindProof["TPTP" -> text, {"Status", "UsedAxioms"}, Method -> method, TimeConstraint -> 10],
                TFindProof[q[a], {ForAll[x, Implies[p[x], q[x]]], p[a]}, "Status",
                    Method -> {"Clausal", "SearchSchedule" -> {{All, "Clausal"}}}, TimeConstraint -> 10],
                TFindProof["TPTP" -> text, "Status", Method -> method, TimeConstraint -> 0]
            }
        ]
    ],
    {<|"Status" -> "Theorem", "UsedAxioms" -> {"bridge", "fact"}|>, "Proved", "Timeout"},
    TestID -> "ATP/clausal/search-schedule-in-process"
]

VerificationTest[
    Block[{calls = {}, WolframInstitute`THVMLink`ATP`Private`atpTptpRunText},
        WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[text_, seconds_, args___] := (
            AppendTo[calls, {seconds, args}];
            If[Length[calls] == 1, Pause[0.15]; <|"SZS" -> "Timeout", "Proof" -> ""|>,
                <|"SZS" -> "CounterSatisfiable", "Proof" -> ""|>]
        );
        With[
            {
                status = TFindProof[
                    "TPTP" -> "fof(goal, conjecture, p).",
                    "Status",
                    TimeConstraint -> 2,
                    Method -> {"Clausal", "SearchSchedule" -> {
                        {0.25, {"Clausal", "AxiomRelevance" -> "MePo", "PremiseLimit" -> 1}},
                        {All, {"Clausal", "ForwardSubsumptionResolution" -> "Discount",
                            "AxiomRelevance" -> {"SInE", 2.5, 4, 0}, "SetOfSupport" -> "All",
                            "Ordering" -> "LPO", "SymbolPrecedence" -> "Arity",
                            "SymbolPrecedenceBoost" -> "GoalThenUnits"}},
                        {All, "Clausal"}
                    }}
                ]
            },
            {
                status,
                Length[calls],
                calls[[1, 1]] === 0.25,
                0 < calls[[2, 1]] < 1.9,
                Rest /@ calls
            }
        ]
    ],
    {"CounterSatisfiable", 2, True, True, {
        {Automatic, 1, None, Automatic, None}, {2, 0, {2.5, 4, 0}, "All", {1, 3, 3}}
    }},
    TestID -> "ATP/clausal/search-schedule-budget-options-and-stop"
]

VerificationTest[
    Block[{calls = 0, WolframInstitute`THVMLink`ATP`Private`atpTptpRunText},
        WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[___] := (
            calls++; <|"SZS" -> "Theorem", "Proof" -> ""|>
        );
        {
            FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
                Method -> {"Clausal", "SearchSchedule" -> {
                    {1, "Clausal"}, {All, {"Clausal", "PremiseLimit" -> 0}}
                }}]],
            calls
        }
    ],
    {True, 0},
    {TFindProof::clausalpremiselimit},
    TestID -> "ATP/clausal/search-schedule-validates-later-options"
]

VerificationTest[
    FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
        Method -> {"Clausal", "SearchSchedule" -> {{All, {"VampireProcess", "Arguments" -> {}}}}}]],
    True,
    {TFindProof::clausalschedule},
    TestID -> "ATP/clausal/search-schedule-requires-native-method"
]

VerificationTest[
    With[
        {
            predicates = "fof(fact, axiom, q(a)).\nfof(noise, axiom, r(a)).\nfof(goal, conjecture, q(a))."
        },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary =
            (Throw["Unexpected FindProof lookup", "NativeOnly"] &)},
            Catch[
                {
                    TFindProof["TPTP" -> predicates, {"Status", "UsedAxioms"}, Method -> {
                        "Clausal", "Strategy" -> "Resolution", "LiteralSelection" -> "LargestNegative",
                        "SetOfSupport" -> "Passive", "SymbolPrecedence" -> "ReverseFrequency"
                    }, TimeConstraint -> 5],
                    TFindProof["TPTP" -> predicates, {"Status", "UsedAxioms"}, Method -> {
                        "Clausal", "SearchSchedule" -> {{All, {"Clausal", "Strategy" -> "GoalPredicates",
                            "AVATAR" -> False}}}
                    }, TimeConstraint -> 5],
                    TFindProof[q[a], {ForAll[x, Implies[p[x], q[x]]], p[a]}, "Status",
                        Method -> {"Clausal", "Strategy" -> "Resolution", "AVATAR" -> True}, TimeConstraint -> 5],
                    TFindProof["TPTP" -> "fof(eq, axiom, a = b).\nfof(goal, conjecture, a = b).", "Status",
                        Method -> {"Clausal", "Strategy" -> "GoalPredicates"}, TimeConstraint -> 5]
                } === {Sequence @@ ConstantArray[<|"Status" -> "Theorem", "UsedAxioms" -> {"fact"}|>, 2],
                    "Proved", "GaveUp"},
                "NativeOnly"
            ]
        ]
    ],
    True,
    TestID -> "ATP/clausal/explicit-strategies-in-process"
]

VerificationTest[
    {
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
            Method -> {"Clausal", "Strategy" -> "Unknown"}]],
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
            Method -> {"Clausal", "LiteralSelection" -> 3}]]
    },
    {True, True},
    {TFindProof::clausalorder, TFindProof::clausalorder},
    TestID -> "ATP/clausal/explicit-strategy-option-validation"
]

VerificationTest[
    {
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
            Method -> {"Clausal", "AVATAR" -> 1}]],
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, p).", "Status",
            Method -> {"Clausal", "Strategy" -> "GoalPredicates", "AxiomRelevance" -> "SInE"}]]
    },
    {True, True},
    {TFindProof::clausalorder, TFindProof::clausalstrategyrelevance},
    TestID -> "ATP/clausal/explicit-strategy-splitting-and-relevance-validation"
]

VerificationTest[
    With[{eqs = "fof(eq, axiom, a = b).\nfof(noise, axiom, h(c) = c).\nfof(goal, conjecture, a = b)."},
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = (Throw["Unexpected FindProof lookup", "NativeOnly"] &)},
            Catch[
                TFindProof["TPTP" -> eqs, {"Status", "UsedAxioms"},
                    Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion"}, TimeConstraint -> 5
                ] === <|"Status" -> "Theorem", "UsedAxioms" -> {"eq"}|>,
                "NativeOnly"
            ]
        ]
    ],
    True,
    TestID -> "ATP/clausal/goal-weighted-completion-in-process"
]

VerificationTest[
    Module[{problem, steps},
        problem = "cnf(eq,axiom,f(X)=X).\ncnf(unused,axiom,h(b)=b).\ncnf(goal,negated_conjecture,f(g(a))!=g(f(a))).";
        steps = Table[
            TFindProof["TPTP" -> problem, "ProofSteps",
                Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion", "ShortenProof" -> setting},
                TimeConstraint -> 5],
            {setting, {False, True, False}}
        ];
        {
            AllTrue[steps, ListQ[#] && Last[#]["Formula"] === HoldForm[False] &],
            Count[Lookup[#, "Inference"], "rw"] & /@ steps,
            First[steps] === Last[steps]
        }
    ],
    {True, {2, 1, 2}, True},
    TestID -> "ATP/clausal/goal-weighted-shorten-closing-chain"
]

VerificationTest[
    With[{eqs = "fof(eq, axiom, a = b).\nfof(goal, conjecture, a = b).",
        method = {"Clausal", "Strategy" -> "GoalWeightedCompletion"}},
        {
            TFindProof["TPTP" -> eqs, "Status", Method -> method],
            TFindProof["TPTP" -> eqs, "Status", Method -> Append[method, "GoalConeRequired" -> False]],
            TFindProof["TPTP" -> eqs, "Status", Method -> {"Clausal", "SearchSchedule" -> {{1, method}, {All, "Clausal"}}}],
            TFindProof["TPTP" -> eqs, "Status", Method -> method, TimeConstraint -> 0]
        }
    ],
    {"GaveUp", "Theorem", "Theorem", "Timeout"},
    TestID -> "ATP/clausal/goal-weighted-completion-schedule-and-cone"
]

VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpTptpRunText, args},
        WolframInstitute`THVMLink`ATP`Private`atpTptpRunText[_, _, options_] := (
            args = options["Completion"];
            <|"SZS" -> "GaveUp", "Proof" -> ""|>
        );
        {
            TFindProof["TPTP" -> "fof(goal, conjecture, a = b).", "Status",
                Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion", "GoalWeightMode" -> 2, "NonGoalWeight" -> 7,
                    "LRS" -> False, "GoalConeRequired" -> False, "SInE" -> False}, MaxSteps -> 21],
            args
        }
    ],
    {"GaveUp", {21, 2, 7, 0, 0, 0}},
    TestID -> "ATP/clausal/goal-weighted-completion-option-forwarding"
]

VerificationTest[
    {
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, a = b).", "Status",
            Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion", "NonGoalWeight" -> 1}]],
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, a = b).", "Status",
            Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion", "LiteralSelection" -> "Negative"}]],
        FailureQ[TFindProof["TPTP" -> "fof(goal, conjecture, a = b).", "Status",
            Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion"}, TimeConstraint -> "Invalid"]]
    },
    {True, True, True},
    {TFindProof::clausalorder, TFindProof::completionopts, TFindProof::completiontime},
    TestID -> "ATP/clausal/goal-weighted-completion-option-validation"
]

VerificationTest[
    With[{
        hard = StringRiffle[{
            "fof(comm, axiom, ! [X, Y] : f(X, Y) = f(Y, X)).",
            "fof(assoc, axiom, ! [X, Y, Z] : f(f(X, Y), Z) = f(X, f(Y, Z))).",
            "fof(dist, axiom, ! [X, Y, Z] : g(X, f(Y, Z)) = f(g(X, Y), g(X, Z))).",
            "fof(gcomm, axiom, ! [X, Y] : g(X, Y) = g(Y, X)).",
            "fof(gassoc, axiom, ! [X, Y, Z] : g(g(X, Y), Z) = g(X, g(Y, Z))).",
            "fof(noise, axiom, h(c) = c).",
            "fof(goal, conjecture, a = b)."
        }, "\n"],
        easy = "fof(eq, axiom, a = b).\nfof(noise, axiom, h(c) = c).\nfof(goal, conjecture, a = b).",
        method = {"Clausal", "Strategy" -> "GoalWeightedCompletion", "GoalConeRequired" -> False}
    },
        {
            MemberQ[{"Timeout", "ResourceOut", "GaveUp"},
                TFindProof["TPTP" -> hard, "Status", Method -> method, TimeConstraint -> 2.5]],
            TFindProof["TPTP" -> easy, {"Status", "UsedAxioms"},
                Method -> {"Clausal", "Strategy" -> "GoalWeightedCompletion"}, TimeConstraint -> 5] ===
                <|"Status" -> "Theorem", "UsedAxioms" -> {"eq"}|>
        }
    ],
    {True, True},
    TestID -> "ATP/clausal/goal-weighted-completion-embedded-perm-tail-safety"
]

VerificationTest[
    With[{
        tfa = StringRiffle[{
            "tff(type_primeQ, type, primeQ: $int > $o).",
            "tff(type_divisible, type, divisible: ($int * $int) > $o).",
            "tff(type_gCD, type, gCD: ($int * $int) > $int).",
            "tff(range_gCD, axiom, ! [X0: $int, X1: $int] : $lesseq(0, gCD(X0, X1))).",
            "tff(definition_primeQ, axiom, ! [X0: $int] : ($lesseq(0, X0) => (primeQ(X0) <=> ($lesseq(2, X0) & ! [X1: $int] : ($lesseq(0, X1) => (divisible(X0, X1) => ((X1 = 1) | (X1 = X0)))))))).",
            "tff(gcdDividesFirst, axiom, ! [X0: $int] : ($lesseq(0, X0) => ! [X1: $int] : ($lesseq(0, X1) => divisible(X0, gCD(X0, X1))))).",
            "tff(gcdDividesSecond, axiom, ! [X0: $int] : ($lesseq(0, X0) => ! [X1: $int] : ($lesseq(0, X1) => divisible(X1, gCD(X0, X1))))).",
            "tff(conjecture, conjecture, ! [X0: $int] : ($lesseq(0, X0) => ! [X1: $int] : ($lesseq(0, X1) => (primeQ(X0) => ((gCD(X0, X1) = 1) | divisible(X1, X0))))))."
        }, "\n"]
    },
        Module[{res, proof},
            res = TFindProof["TPTP" -> tfa, {"Status", "TPTP"}, TimeConstraint -> 10];
            proof = res["TPTP"];
            {
                res["Status"] === "Theorem",
                StringContainsQ[proof, "tff("],
                StringContainsQ[proof, "$int"],
                StringContainsQ[proof, "$less"],
                ! StringContainsQ[proof, "fof(" | "cnf(" | "int_less" | "int_0" | "int_1" | "sk0"]
            }
        ]
    ],
    {True, True, True, True, True},
    TestID -> "ATP/clausal/tfa-clausal-proof-lifting"
]

VerificationTest[
    With[{
        prob = StringRiffle[{
            "cnf(p2_refl, axiom, p2(X, X)).",
            "cnf(p3_refl, axiom, p3(X, X)).",
            "cnf(p3_fact, axiom, p3(f12(c22, c21), c22)).",
            "cnf(p2_lift, axiom, p2(f9(X), f9(Y)) | ~ p3(X, Y)).",
            "cnf(p3_sym, axiom, p3(X, Y) | ~ p3(Z, X) | ~ p3(Z, Y)).",
            "cnf(p17_cong, axiom, p17(X, Y) | ~ p2(Z, X) | ~ p2(W, Y) | ~ p17(Z, W)).",
            "cnf(p17_fact, axiom, p17(f9(c22), c20)).",
            "cnf(goal, negated_conjecture, ~ p17(f9(f12(X, c21)), c20))."
        }, "\n"]
    },
        {
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "Largest",
                    "ForwardSubsumptionResolution" -> True}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "LargestNegativePreference",
                    "ForwardSubsumptionResolution" -> True}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "LargestNegativeEquality",
                    "ForwardSubsumptionResolution" -> True}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "MaximalNegative"}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "AllNegativeLargest"}, TimeConstraint -> 5]
        }
    ],
    {"Unsatisfiable", "Unsatisfiable", "Unsatisfiable", "Unsatisfiable", "Unsatisfiable"},
    TestID -> "ATP/clausal/superposition-strategy-and-vampire-selection"
]

VerificationTest[
    With[{
        prob = StringRiffle[{
            "cnf(def_f, axiom, f(X) = g(g(X))).",
            "cnf(pos, axiom, p(g(g(a)))).",
            "cnf(neg, negated_conjecture, ~ p(f(a)))."
        }, "\n"]
    },
        {
            TFindProof["TPTP" -> prob, {"Status", "UsedAxioms"},
                Method -> {"Clausal", "Strategy" -> "Superposition", "DefinitionUnfolding" -> True,
                    "AgeWeightRatio" -> {3, 1}, "LimitedResourceStrategy" -> True, "SaturationLoop" -> "Discount"},
                TimeConstraint -> 5] === <|"Status" -> "Unsatisfiable", "UsedAxioms" -> {"def_f", "pos"}|>,
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "DefinitionUnfolding" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "AgeWeightRatio" -> {0, 0}}]]
        }
    ],
    {True, True, True},
    {TFindProof::clausalorder, TFindProof::clausalorder},
    TestID -> "ATP/clausal/definition-unfolding-and-extended-options"
]

VerificationTest[
    WithCleanup[
        Off[General::stop],
        With[{
            prob = StringRiffle[{
                "cnf(rule, axiom, ~ p(X) | ~ q(X) | r(X)).",
                "cnf(fp, axiom, p(a)).",
                "cnf(fq, axiom, q(a)).",
                "cnf(goal, negated_conjecture, ~ r(a))."
            }, "\n"]
        },
        {
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "UnitResultingResolution" -> True,
                    "BackwardSubsumptionResolution" -> True}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "UnitResultingResolution" -> "EmptyClauseOnly",
                    "BackwardSubsumptionResolution" -> False}, TimeConstraint -> 5],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "UnitResultingResolution" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "BackwardSubsumptionResolution" -> "Invalid"}]],
            TFindProof["TPTP" -> "cnf(a, axiom, X != f(Y) | p(X, Y)).\ncnf(g, negated_conjecture, ~ p(f(a), a)).", "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "DestructiveEqualityResolution" -> True,
                    "UnitResultingResolution" -> True, "BinaryResolution" -> False}, TimeConstraint -> 5],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "DestructiveEqualityResolution" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "BinaryResolution" -> "Invalid"}]],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "LiteralSelection" -> "LargestNegativePreference",
                    "ReversePolarity" -> True, "KBOWeightScheme" -> "Arity",
                    "AgeQueue" -> "DerivationDepth", "NonGoalWeightCoefficient" -> 2.0,
                    "ForwardDemodulation" -> "Preordered", "BackwardDemodulation" -> "Off",
                    "ArithmeticAxioms" -> "Order", "SortEncoding" -> "Guards"}, TimeConstraint -> 5],
            TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Strategy" -> "Superposition", "SortEncoding" -> "Native",
                    "AVATAR" -> True, "SplitAtActivation" -> True, "GoalSubtermDefinitions" -> True,
                    "Condensation" -> True, "GoalTier" -> False, "SInEToAge" -> 2,
                    "SInESplitCutoff" -> 3, "AxiomRelevance" -> "SInE",
                    "FormulaSInEIncluded" -> True},
                TimeConstraint -> 5],
            TFindProof["TPTP" -> "thf(thm, axiom, ! [X: $o] : (X | ~ X)).", "Status", TimeConstraint -> 5],
            TFindProof["TPTP" -> "tff(c, conjecture, ! [X: $int, Y: $int] : ($sum(X, Y) = 8 => (X = 4 & Y = 4))).",
                "Status", TimeConstraint -> 5],
            TFindProof["TPTP" -> "tff(a, axiom, ? [X: $int] : $sum(X, 3) = 10).", "Status", TimeConstraint -> 5],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "SplitAtActivation" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "GoalSubtermDefinitions" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "Condensation" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "GoalTier" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "SInEToAge" -> -1}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "SInESplitCutoff" -> -1}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "FormulaSInEIncluded" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "ReversePolarity" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "KBOWeightScheme" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "AgeQueue" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "NonGoalWeightCoefficient" -> -1}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "ForwardDemodulation" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "BackwardDemodulation" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "ArithmeticAxioms" -> "Invalid"}]],
            FailureQ[TFindProof["TPTP" -> prob, "Status",
                Method -> {"Clausal", "SortEncoding" -> "Invalid"}]]
        }
        ],
        On[General::stop]
    ],
    {"Unsatisfiable", "Unsatisfiable", True, True, "Unsatisfiable", True, True, "Unsatisfiable", "Unsatisfiable", "Satisfiable", "CounterSatisfiable", "Satisfiable", True, True, True, True, True, True, True, True, True, True, True, True, True, True, True},
    {TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder,
        TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder,
        TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder,
        TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder,
        TFindProof::clausalorder, TFindProof::clausalorder, TFindProof::clausalorder},
    TestID -> "ATP/clausal/urr-bsr-der-options"
]

(* In-process finite model finding (size 2) and UEQ completion without FindProof binary. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            fmbProb = "fof(distinct, axiom, a != b).\nfof(p_a, axiom, p(a)).\nfof(goal, conjecture, p(b)).",
            ueqProb = "cnf(left_id, axiom, m(e, X) = X).\ncnf(left_inv, axiom, m(i(X), X) = e).\ncnf(assoc, axiom, m(m(X, Y), Z) = m(X, m(Y, Z))).\ncnf(goal, negated_conjecture, m(a, e) != a)."
        },
            {
                TFindProof["TPTP" -> fmbProb, "Status",
                    Method -> {"Clausal", "Strategy" -> "FiniteModel"}, TimeConstraint -> 5],
                StringContainsQ[
                    TFindProof["TPTP" -> fmbProb, "TPTP",
                        Method -> {"Clausal", "Strategy" -> "FiniteModel"}, TimeConstraint -> 5],
                    "SZS output start FiniteModel"],
                TFindProof["TPTP" -> fmbProb, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> ueqProb, {"Status", "UsedAxioms"}, TimeConstraint -> 10],
                StringContainsQ[
                    TFindProof["TPTP" -> ueqProb, "TPTP", TimeConstraint -> 10],
                    "SZS output start Proof"]
            }
        ]
    ],
    {
        "CounterSatisfiable",
        True,
        "CounterSatisfiable",
        <|"Status" -> "Unsatisfiable", "UsedAxioms" -> {"left_id", "left_inv", "assoc"}|>,
        True
    },
    TestID -> "ATP/clausal/in-process-fmb-and-ueq"
]

(* NamingThreshold option and 128-bit / existential TFA decisions in-process. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            pgProb = StringJoin[
                "fof(d, axiom, ((p(a) & p(b) & p(c)) | (q(a) & q(b) & q(c)) | (r(a) & r(b) & r(c)))).\n",
                "fof(n1, axiom, ~p(a)).\nfof(n2, axiom, ~q(b)).\nfof(g, conjecture, r(c))."
            ],
            ariBig = "tff(g, conjecture, ? [X:$int] : (X = $sum(18446744073709551616, 18446744073709551616) & $greater(X, 0))).",
            ariWit = "tff(g, conjecture, ? [U:$int] : $less($sum($product(U, 3), -5), -12))."
        },
            {
                TFindProof["TPTP" -> pgProb, "Status",
                    Method -> {"Clausal", "NamingThreshold" -> 2}, TimeConstraint -> 5],
                TFindProof["TPTP" -> pgProb, "Status",
                    Method -> {"Clausal", "NamingThreshold" -> False}, TimeConstraint -> 5],
                FailureQ[TFindProof["TPTP" -> pgProb, "Status",
                    Method -> {"Clausal", "NamingThreshold" -> 99}, TimeConstraint -> 5]],
                TFindProof["TPTP" -> ariBig, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> ariWit, "Status", TimeConstraint -> 5]
            }
        ]
    ],
    {"Theorem", "Theorem", True, "Theorem", "Theorem"},
    {TFindProof::clausalorder},
    TestID -> "ATP/clausal/naming-threshold-and-tfa-witness"
]

(* MaximalComplex, MaximalSize literal selection and BlockedClauseElimination. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            prob = StringJoin[
                "cnf(c1, axiom, ~p(X) | q(f(X))).\n",
                "cnf(c2, axiom, p(a)).\n",
                "cnf(blk, axiom, r(X) | s(X)).\n",
                "cnf(g, negated_conjecture, ~q(f(a))).\n"
            ]
        },
            {
                TFindProof["TPTP" -> prob, "Status",
                    Method -> {"Clausal", "Strategy" -> "Superposition",
                        "LiteralSelection" -> "MaximalComplex", "BlockedClauseElimination" -> True},
                    TimeConstraint -> 5],
                TFindProof["TPTP" -> prob, "Status",
                    Method -> {"Clausal", "Strategy" -> "Superposition",
                        "LiteralSelection" -> "MaximalSize"},
                    TimeConstraint -> 5],
                FailureQ[TFindProof["TPTP" -> prob, "Status",
                    Method -> {"Clausal", "BlockedClauseElimination" -> "Invalid"},
                    TimeConstraint -> 5]]
            }
        ]
    ],
    {"Unsatisfiable", "Unsatisfiable", True},
    {TFindProof::clausalorder},
    TestID -> "ATP/clausal/maximal-selection-and-bce"
]

(* TFA $floor/$ceiling/$quotient axioms, Cauchy integer polynomial refutation, and conjecture universal lifting. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            tfaFloor = "tff(x_type, type, x: $rat).\ntff(h, axiom, $less(0/1, x) & $less(x, 1/1)).\ntff(g, conjecture, $floor(x) = 0/1).",
            tfaCeil = "tff(x_type, type, x: $rat).\ntff(h, axiom, $less(0/1, x) & $less(x, 1/1)).\ntff(g, conjecture, $ceiling(x) = 1/1).",
            tfaQuot = "tff(x_type, type, x: $rat).\ntff(y_type, type, y: $rat).\ntff(h, axiom, $less(0/1, y) & $quotient(x, y) = 2/1).\ntff(g, conjecture, x = $product(2/1, y)).",
            tfaPoly = "tff(g, conjecture, ! [X: $int] : $greater($sum($product(X, X), 1), 0)).",
            tfaLift = "tff(p_type, type, p: $int > $o).\ntff(g, conjecture, ((! [X: $int] : ($less(0, X) => p(X))) & $less(0, 5)) => p(5))."
        },
            TFindProof["TPTP" -> #, "Status", TimeConstraint -> 5] & /@ {tfaFloor, tfaCeil, tfaQuot, tfaPoly, tfaLift}
        ]
    ],
    {"Theorem", "Theorem", "Theorem", "Theorem", "Theorem"},
    TestID -> "ATP/clausal/tfa-floor-ceiling-quotient-poly-lift"
]

(* THF curried Skolemization, TFA $to_real/$quotient cross-mult/ground unsat, and multi-sorted FMB. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            thfChoice = "thf(a,type,a:$tType).\nthf(b,type,b:$tType).\nthf(r,type,r:a>b>$o).\nthf(rtotal,axiom,![X:a]:?[Y:b]:(r@X@Y)).\nthf(sk,conjecture,?[F:a>b]:![X:a]:(r@X@(F@X))).",
            tfaToReal = "tff(g,conjecture,![X:$real]:($less($to_int(X),$to_int($ceiling(X))) => ($to_real($to_int(X)) != X))).",
            tfaQuotCmp = "tff(x_t,type,x:$real).\ntff(h1,hypothesis,$greater(x,0.0)).\ntff(h2,hypothesis,$less(x,1.0)).\ntff(c,conjecture,$greater($quotient(1.0,$sum($product(-1.0,x),1.0)),$quotient(1.0,$sum($product(-1.0,$product(x,x)),1.0)))).",
            tfaGroundUnsat = "tff(a_t,type,a:$int).\ntff(h1,axiom,$greatereq(60,$product(a,a))).\ntff(h2,axiom,$lesseq(50,$product(a,a))).",
            fmbMultiSort = "fof(a1,axiom,p(a) & ~p(b)).\nfof(a2,axiom,![X]:![Y]:(r(X,Y) => q(Y))).\nfof(a3,axiom,q(c) & r(a,c))."
        },
            TFindProof["TPTP" -> #, "Status", TimeConstraint -> 5] & /@
                {thfChoice, tfaToReal, tfaQuotCmp, tfaGroundUnsat, fmbMultiSort}
        ]
    ],
    {"Theorem", "Theorem", "Theorem", "Unsatisfiable", "Satisfiable"},
    TestID -> "ATP/clausal/thf-skolem-tfa-toreal-quot-unsat-fmb-multisort"
]

(* Commit 9: ForwardGroundJoinability option, THF conjecture universal Skolemization, and TX1 arithmetic decision. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            fgjProb = "cnf(comm, axiom, f(X, Y) = f(Y, X)).\ncnf(g, negated_conjecture, g(f(a, b)) != g(f(b, a))).",
            thfConjSk = "thf(a,type,a:$tType).\nthf(g,conjecture,![F:a>a>a]:((![X:a,Y:a]:((F@X@Y) = (F@Y@X))) => (![U:a,V:a]:((F@U@V) = (F@V@U))))).",
            tx1Arith = "tff(t_arr,type,arr:$tType>$tType).\ntff(t_mk,type,mk:!>[A:$tType]:($int>arr(A))).\ntff(g,conjecture,![X:$int]:$let(y:arr($int),y:=mk($int,X),($lesseq(0,X)=>$lesseq(0,0)&$lesseq(X,X)&$lesseq(0,X))))."
        },
            {
                TFindProof["TPTP" -> fgjProb, "Status",
                    Method -> {"Clausal", "Strategy" -> "Superposition", "ForwardGroundJoinability" -> True},
                    TimeConstraint -> 5],
                FailureQ[TFindProof["TPTP" -> fgjProb, "Status",
                    Method -> {"Clausal", "ForwardGroundJoinability" -> "Invalid"},
                    TimeConstraint -> 5]],
                TFindProof["TPTP" -> thfConjSk, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> tx1Arith, "Status", TimeConstraint -> 5]
            }
        ]
    ],
    {"Unsatisfiable", True, "Theorem", "Theorem"},
    {TFindProof::clausalorder},
    TestID -> "ATP/clausal/fgj-thf-conj-skolem-tx1-arith"
]

(* Commit 11: TFA positive-product monotonicity and small integer gap witness facts. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            tfaProdMono = StringRiffle[{
                "tff(x_t, type, x: $real).",
                "tff(y_t, type, y: $real).",
                "tff(h1, hypothesis, $greater(x, 0.0)).",
                "tff(h2, hypothesis, $greater(y, 2.0)).",
                "tff(goal, conjecture, $greater($product(x, y), $product(x, 2.0)))."
            }, "\n"],
            tfaIntGap = StringRiffle[{
                "tff(p_t, type, p: $int > $o).",
                "tff(goal, conjecture, (! [Z: $int] : (($lesseq(5, Z) & $lesseq(Z, 7)) => p(Z))) => ? [X: $int] : p($product(3, X)))."
            }, "\n"]
        },
            {
                TFindProof["TPTP" -> tfaProdMono, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> tfaIntGap, "Status", TimeConstraint -> 5]
            }
        ]
    ],
    {"Theorem", "Theorem"},
    TestID -> "ATP/clausal/tfa-product-monotonicity-and-int-gap"
]

(* Soundness regressions: SYN375+1 under AVATAR+FSR, and TF0 SortEncoding->Native with nonmonotonic bool sort. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            syn375 = "fof(x2126, conjecture, (![X]: (big_p(X) <=> ?[Y]: big_p(Y))) <=> (![X]: big_p(X) <=> ?[Y]: big_p(Y))).",
            tf0TwoSorts = StringRiffle[{
                "tff(t_b, type, b: $tType).",
                "tff(t_s, type, s: $tType).",
                "tff(t_tt, type, tt: b).",
                "tff(t_ff, type, ff: b).",
                "tff(t_a1, type, a1: s).",
                "tff(t_a2, type, a2: s).",
                "tff(t_a3, type, a3: s).",
                "tff(ax_b_ex, axiom, ! [X: b] : (X = tt | X = ff)).",
                "tff(ax_b_di, axiom, tt != ff).",
                "tff(ax_s_12, axiom, a1 != a2).",
                "tff(ax_s_13, axiom, a1 != a3).",
                "tff(ax_s_23, axiom, a2 != a3)."
            }, "\n"]
        },
            {
                TFindProof["TPTP" -> syn375, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> tf0TwoSorts, "Status",
                    Method -> {"Clausal", "SortEncoding" -> "Native"}, TimeConstraint -> 5] =!= "Unsatisfiable",
                TFindProof["TPTP" -> tf0TwoSorts, "Status", TimeConstraint -> 5] =!= "Unsatisfiable"
            }
        ]
    ],
    {"Theorem", True, True},
    TestID -> "ATP/clausal/avatar-reactivate-and-native-nonmonotonic-soundness"
]

(* Top-level named clausal, first-order, finite-model, and CASC method presets. *)
VerificationTest[
    With[{
        expected = {"Clausal", "CASC", "Superposition", "Resolution", "AVATAR",
                    "FiniteModel", "SInE", "MePo", "GoalPredicates", "GoalWeightedCompletion", "SMT"},
        conj = r[a],
        ax = {ForAll[x, Or[p[x], q[x]]], ForAll[x, Implies[p[x], r[x]]], ForAll[x, Implies[q[x], r[x]]]},
        satText = "fof(a1, axiom, p(a)).\nfof(g, conjecture, p(b))."
    },
        Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
            {
                SubsetQ[$AtpMethodPresets, expected],
                AllTrue[expected, AssociationQ[TAtpDescribeMethod[#]] &],
                AllTrue[expected, ListQ[TAtpSchedule[#]] &],
                TAtpDescribeMethod["Superposition"]["Strategy"],
                TAtpDescribeMethod["AVATAR"]["SplitAtActivation"],
                TAtpDescribeMethod[{"SInE", "SineTolerance" -> 3, "SineDepth" -> 2}]["AxiomRelevance"],
                TFindProof[conj, ax, "Status", Method -> "CASC", TimeConstraint -> 5],
                TFindProof[conj, ax, "Status", Method -> "Superposition", TimeConstraint -> 5],
                TFindProof[conj, ax, "Status", Method -> {"AVATAR", "Ordering" -> "LPO"}, TimeConstraint -> 5],
                TFindProof[conj, ax, "Status", Method -> "Resolution", TimeConstraint -> 5],
                TFindProof[conj, ax, "Status", Method -> {"SInE", "SineTolerance" -> 2}, TimeConstraint -> 5],
                TFindProof[conj, ax, "Status", Method -> {"MePo", "PremiseLimit" -> 10}, TimeConstraint -> 5],
                TFindProof[p[b], {p[a]}, "Status", Method -> "FiniteModel", TimeConstraint -> 5],
                TFindProof["TPTP" -> satText, "Status", Method -> "FiniteModel", TimeConstraint -> 5],
                TFindProof["TPTP" -> satText, "Status",
                    Method -> {"Clausal", "SearchSchedule" -> {{2, "FiniteModel"}, {All, "CASC"}}},
                    TimeConstraint -> 5]
            }
        ]
    ],
    {True, True, True, "Superposition", True, {"SInE", "SineTolerance" -> 3, "SineDepth" -> 2},
     "Proved", "Proved", "Proved", "Proved", "Proved", "Proved", "Refuted",
     "CounterSatisfiable", "CounterSatisfiable"},
    TestID -> "ATP/clausal/first-class-method-presets"
]

(* TFA $abs evaluation and theory axioms, plus THFComprehension option. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`atpFindProofBinary = Missing["NotFound"] &},
        With[{
            tfaAbsEval = "tff(g, conjecture, $abs(-5) = 5).",
            tfaAbsAx = "tff(g, conjecture, ! [X: $int] : ($less(X, 0) => $abs(X) = $uminus(X))).",
            thfSimple = "thf(a_t, type, a: $i).\nthf(p_t, type, p: $i > $o).\nthf(ax, axiom, p @ a).\nthf(g, conjecture, p @ a)."
        },
            {
                TFindProof["TPTP" -> tfaAbsEval, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> tfaAbsAx, "Status", TimeConstraint -> 5],
                TFindProof["TPTP" -> thfSimple, "Status",
                    Method -> {"Clausal", "THFComprehension" -> True}, TimeConstraint -> 5]
            }
        ]
    ],
    {"Theorem", "Theorem", "Theorem"},
    TestID -> "ATP/clausal/tfa-abs-and-thf-comprehension"
]
