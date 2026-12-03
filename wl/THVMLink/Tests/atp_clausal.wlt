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
