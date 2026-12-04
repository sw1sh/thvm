(* atp_clausal.wlt: TFindProof's Method -> "Clausal", thvm's clausal prover FindProof run as a
   process on the problem written as TPTP fof.  Needs a FindProof binary: THVM_FINDPROOF, the
   paclet's LibraryResources, or the PATH. *)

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
        Replace[TFindProof["TPTP" -> $atpClausalTyped, "Status"], f_Failure :> {f[[1]], f[[2, "Tag"]]}]],
    {"TFindProof", "noclausal"},
    {TFindProof::noclausal},
    TestID -> "ATP/clausal/tptp-text-no-binary"
]
