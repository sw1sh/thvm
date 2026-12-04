(* ::Package:: *)

(* Clausal.wl: TFindProof's Method -> "Clausal", which proves a first-order problem with FindProof,
   thvm's clausal prover, instead of equationalizing it.  The goal and axioms are written as TPTP
   fof formulas, FindProof runs on them as a process (crashes and time limits stay outside the
   kernel), and its TSTP proof's leaves, which cite the input's records by name, give the axioms
   the proof used.  A hammer that re-proves with its own tactics needs exactly those.
   TFindProof["TPTP" -> text, spec] hands FindProof a TPTP problem as it stands (typed tff with
   arithmetic, thf, fof or cnf), and its results stay in TPTP's terms: the SZS status word and the
   names of the formulas the proof cites. *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

TFindProof;

SetUsage[$AtpClausalProver, "$AtpClausalProver gives the path of the FindProof program that TFindProof's Method -> \"Clausal\" runs, or None when there is none. Finding it starts no process."];

Begin["`Private`"];

TFindProof::noclausal = "The clausal prover FindProof was not found: set THVM_FINDPROOF to its path, or put FindProof in the paclet's LibraryResources or on the PATH.";
TFindProof::clausalspec = "Method -> \"Clausal\" gives the specs \"Status\", \"UsedAxioms\" and \"TPTP\", not `1`.";
TFindProof::clausalterm = "`1` cannot be written as a first-order TPTP formula.";

$atpClausalSpecs = {"Status", "UsedAxioms", "TPTP"};

(* The FindProof executable: THVM_FINDPROOF, then the paclet's LibraryResources, then the PATH,
   scanned here rather than by a shell, so the lookup starts no process. *)
atpFindProofBinary[] := SelectFirst[
    Join[
        {Environment["THVM_FINDPROOF"], FileNameJoin[{WolframInstitute`THVMLink`Private`$libDir, "FindProof"}]},
        FileNameJoin[{#, "FindProof"}] & /@ StringSplit[Replace[Environment["PATH"], Except[_String] -> ""], ":"]],
    StringQ[#] && # =!= "" && FileExistsQ[#] && ! DirectoryQ[#] &,
    Missing["NotFound"]]

$AtpClausalProver := Replace[atpFindProofBinary[], _Missing -> None]

(* --- TPTP fof rendering ---
   Symbols get the names s1, s2, ... and variables X1, X2, ..., so any Wolfram name is a valid TPTP
   word.  A pattern x_ in an axiom or the goal is a variable universally quantified over the whole
   formula, as FindEquationalProof reads it; every other free symbol is a constant.  ForAll and
   Exists and the connectives match under HoldPattern: ForAll[v_, body_] itself evaluates to body_,
   since the body pattern does not mention v_, and Or[ps__] to ps__. *)
atpFofRender[exprs_List] := Module[{names = <||>, nVar = 0, sym, term, form, quant, top},
    sym[e_] := Lookup[names, Key[e], names[e] = "s" <> ToString[Length[names] + 1]];
    term[Verbatim[Pattern][x_Symbol, _], b_] := term[x, b];
    term[x_Symbol, b_] /; KeyExistsQ[b, x] := b[x];
    term[f_[args___], b_] := sym[f] <> "(" <> StringRiffle[term[#, b] & /@ {args}, ","] <> ")";
    term[e_, _] := sym[e];
    quant[q_, v_, body_, b_] := With[{vs = Cases[Flatten[{v}], _Symbol]},
        With[{b2 = Join[b, AssociationMap[("X" <> ToString[++nVar]) &, vs]]},
            "(" <> q <> " [" <> StringRiffle[b2 /@ vs, ","] <> "] : " <> form[body, b2] <> ")"]];
    form[HoldPattern[ForAll[v_, body_]], b_] := quant["!", v, body, b];
    form[HoldPattern[ForAll[v_, c_, body_]], b_] := quant["!", v, Implies[c, body], b];
    form[HoldPattern[Exists[v_, body_]], b_] := quant["?", v, body, b];
    form[HoldPattern[Exists[v_, c_, body_]], b_] := quant["?", v, And[c, body], b];
    form[HoldPattern[Implies[p_, q_]], b_] := "(" <> form[p, b] <> " => " <> form[q, b] <> ")";
    form[HoldPattern[Equivalent[p_, q_]], b_] := "(" <> form[p, b] <> " <=> " <> form[q, b] <> ")";
    form[HoldPattern[Equivalent[p_, q_, r__]], b_] := form[And @@ (Equivalent @@@ Partition[{p, q, r}, 2, 1]), b];
    form[HoldPattern[Xor[p_, q_]], b_] := "(" <> form[p, b] <> " <~> " <> form[q, b] <> ")";
    form[HoldPattern[And[ps__]], b_] := "(" <> StringRiffle[form[#, b] & /@ {ps}, " & "] <> ")";
    form[HoldPattern[Or[ps__]], b_] := "(" <> StringRiffle[form[#, b] & /@ {ps}, " | "] <> ")";
    form[HoldPattern[Nand[ps__]], b_] := form[Not[And[ps]], b];
    form[HoldPattern[Nor[ps__]], b_] := form[Not[Or[ps]], b];
    form[HoldPattern[Not[p_]], b_] := "~ " <> form[p, b];
    form[True, _] := "$true";
    form[False, _] := "$false";
    form[(Equal | Inactive[Equal])[l_, r_], b_] := "(" <> term[l, b] <> " = " <> term[r, b] <> ")";
    form[(Equal | Inactive[Equal])[l_, m_, r__], b_] := form[And @@ (Equal @@@ Partition[{l, m, r}, 2, 1]), b];
    form[(Unequal | Inactive[Unequal])[l_, r_], b_] := "(" <> term[l, b] <> " != " <> term[r, b] <> ")";
    form[(Rule | TwoWayRule)[l_, r_], b_] := form[Equal[l, r], b];
    form[p_[args___], b_] := term[p[args], b];
    form[p_Symbol, b_] := term[p, b];
    form[other_, _] := Throw[atpFailure[TFindProof::clausalterm, other], "TATPError"];
    top[e_] := With[{free = DeleteDuplicates @ Cases[e, Verbatim[Pattern][x_Symbol, _] :> x, {0, Infinity}, Heads -> True]},
        If[ free === {}, form[e, <||>], quant["!", free, e /. Verbatim[Pattern][x_Symbol, _] :> x, <||>]]];
    top /@ exprs
]

atpClausalProblem[conjecture_, axioms_List] := With[{fs = atpFofRender[Append[axioms, conjecture]]},
    StringJoin[
        MapIndexed["fof(ax" <> ToString[First[#2]] <> ",axiom," <> #1 <> ").\n" &, Most[fs]],
        "fof(goal,conjecture," <> Last[fs] <> ").\n"]]

atpClausalStatus[szs_String] := Switch[szs,
    "Theorem" | "Unsatisfiable" | "ContradictoryAxioms", "Proved",
    "CounterSatisfiable" | "Satisfiable", "Refuted",
    "Timeout" | "ResourceOut", "TimedOut",
    _, "Failed"]

atpClausalReason[szs_String] := Switch[szs,
    "CounterSatisfiable" | "Satisfiable", "FindProof found that the conjecture does not follow",
    "Timeout" | "ResourceOut", "the time limit was reached",
    "NoStatus", "FindProof gave no status",
    _, "FindProof gave up (SZS status " <> szs <> ")"]

(* One FindProof run on TPTP problem text: <|"SZS", "Proof"|>. *)
atpClausalRunText[problem_String, tc_] := Module[{bin = atpFindProofBinary[], file, run, out},
    If[ MissingQ[bin], Throw[atpFailure[TFindProof::noclausal], "TATPError"]];
    file = FileNameJoin[{$TemporaryDirectory, "thvm_clausal_" <> CreateUUID[] <> ".p"}];
    Export[file, problem, "Text"];
    run = WithCleanup[
        atpRunLimited[bin <> " --schedule --szs --proof --wall=" <> ToString[Max[1, Ceiling[tc]]] <> " " <> file, tc + 10],
        Quiet[DeleteFile[file]]];
    out = run["Output"];
    <|"SZS" -> First[StringCases[out, "SZS status " ~~ s : WordCharacter .. :> s], If[TrueQ[run["TimedOut"]], "Timeout", "NoStatus"]],
      "Proof" -> First[StringCases[out, Shortest["% SZS output start" ~~ __ ~~ "% SZS output end" ~~ Except["\n"] ...]], ""]|>
]

(* A TPTP formula name: a single-quoted word or an alphanumeric one.  A proof's leaves cite the
   input's formulas as file(Path, Name). *)
$atpTptpName = "'(?:[^'\\\\]|\\\\.)*'|[A-Za-z0-9_]+";
atpTptpUnquote[n_String] := If[ StringStartsQ[n, "'"], StringReplace[StringTake[n, {2, -2}], "\\" ~~ c_ :> c], n]
atpClausalCited[proof_String] := DeleteDuplicates[atpTptpUnquote /@ StringCases[proof,
    RegularExpression["file\\(\\s*(?:" <> $atpTptpName <> ")\\s*,\\s*(" <> $atpTptpName <> ")\\s*\\)"] -> "$1"]]

(* The problem's formulas as {name, role}, in the order written. *)
atpClausalRecords[text_String] := {atpTptpUnquote[#1], #2} & @@@ StringCases[text,
    RegularExpression["(?m)^\\s*(?:fof|cnf|tff|thf|tcf)\\(\\s*(" <> $atpTptpName <> ")\\s*,\\s*([a-z_]+)"] -> {"$1", "$2"}]

(* The premises a proof of the problem cites, by name: the problem's own in the order written,
   then those of included files in the order cited. *)
atpClausalUsedNames[text_String, proof_String] := Module[{cited = atpClausalCited[proof], recs, own, goals},
    recs = atpClausalRecords[text];
    goals = Cases[recs, {n_, "conjecture" | "negated_conjecture"} :> n];
    own = DeleteDuplicates[Cases[recs, {n_, Except["conjecture" | "negated_conjecture" | "type"]} :> n]];
    Join[Select[own, MemberQ[cited, #] &], Select[cited, ! MemberQ[own, #] && ! MemberQ[goals, #] &]]
]

(* One FindProof run on the problem: <|"SZS", "Proof", "Cited"|>, Cited being the axiom numbers the
   proof's leaves cite. *)
atpClausalRun[conjecture_, axioms_List, tc_] := With[{r = atpClausalRunText[atpClausalProblem[conjecture, axioms], tc]},
    Append[r, "Cited" -> Union[ToExpression /@ StringCases[r["Proof"], RegularExpression["file\\([^,()]*,\\s*ax(\\d+)\\s*\\)"] -> "$1"]]]
]

atpClausalValue[r_, axioms_List, "Status"] := atpClausalStatus[r["SZS"]];
atpClausalValue[r_, axioms_List, "UsedAxioms"] := If[ atpClausalStatus[r["SZS"]] === "Proved",
    axioms[[Select[r["Cited"], 1 <= # <= Length[axioms] &]]],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalValue[r_, axioms_List, "TPTP"] := If[ r["Proof"] =!= "", r["Proof"],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];

(* TPTP input answers in TPTP's terms: "Status" is the SZS word (Error when FindProof gave none),
   "UsedAxioms" the cited formulas' names. *)
atpClausalTextValue[r_, text_, "Status"] := Replace[r["SZS"], "NoStatus" -> "Error"];
atpClausalTextValue[r_, text_, "UsedAxioms"] := If[ atpClausalStatus[r["SZS"]] === "Proved",
    atpClausalUsedNames[text, r["Proof"]],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalTextValue[r_, text_, "TPTP"] := atpClausalValue[r, {}, "TPTP"];

(* run[tc] is the FindProof run, value[r, spec] one spec's value from it. *)
atpClausalAnswer[run_, value_, spec_, opts___] := Catch[
    Module[{specs = Replace[spec, {All -> $atpClausalSpecs, s_String :> {s}}], tc, r},
        If[ ! SubsetQ[$atpClausalSpecs, specs], Throw[atpFailure[TFindProof::clausalspec, spec], "TATPError"]];
        tc = Replace[OptionValue[TFindProof, {opts}, TimeConstraint], Except[_?NumericQ] -> 60];
        r = run[tc];
        If[ StringQ[spec], value[r, spec], AssociationMap[value[r, #] &, specs]]
    ],
    "TATPError"
]

atpClausal[conjecture_, axioms_List, spec_, opts___] := With[{ax = Flatten[{axioms}]},
    atpClausalAnswer[atpClausalRun[conjecture, ax, #] &, atpClausalValue[#1, ax, #2] &, spec, opts]]

atpClausalText[text_String, spec_, opts___] :=
    atpClausalAnswer[atpClausalRunText[text, #] &, atpClausalTextValue[#1, text, #2] &, spec, opts]

End[];

EndPackage[];
