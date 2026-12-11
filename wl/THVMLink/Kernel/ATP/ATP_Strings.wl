(* ::Package:: *)
(* ATP_Strings.wl: string rewriting over the equational engine.
   TFindStringProof (the WFR FindStringProof surface: words as
   CenterDot terms + the associativity bridge axiom) and
   TFindEquationalPath (the WFR FindEquationalPath surface: a proved
   goal's witnessing rewrite path, from the engine's goal chain or
   re-walked off a ProofObject's dataset).

   Sibling of ATP.wl in the WolframInstitute`THVMLink`ATP` context, sharing the
   WolframInstitute`THVMLink`ATP`Private` context, so it references ATP.wl's
   dispatches and helpers by bare name. *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

SetUsage[TFindStringProof, "TFindStringProof[thm$, axioms$] proves a string-rewriting theorem over the multiway/semi-Thue axioms and returns the ProofObject.
Words are encoded as right-nested CenterDot terms over one symbol per character ('ABC' encodes to A\[CenterDot](B\[CenterDot]C)), with the associativity bridge axiom appended so a rewrite applies at any position of a word; the encoding follows the Wolfram Function Repository FindStringProof.
An axiom written 'BA' -> 'AB' is installed as a PRE-ORIENTED rewrite rule (one-directional string rewriting); an axiom written {'BA', 'AB'}, 'BA' == 'AB', or 'BA' <-> 'AB' is an equation the engine orients itself.
A theorem is a pair in any of the same shapes; a theorem 'l' -> 'r' holds when the axioms rewrite l into r (rules forward, equations both ways), and is then stated as a rewrite rule; when l and r are only equal it gives a Failure and the status 'Refuted'; a list of theorems is a multi-goal conjunction returning ONE ProofObject with a Hypothesis/Conclusion row pair per conjunct.
An optional last argument picks the TFindProof return spec ('Status', 'Path', $$); options are TFindProof's (MaxSteps, TimeConstraint, Method, PortfolioFrontLoad)."];


(* TFindEquationalPath (the full replacement-path surface ported from the
   Wolfram Function Repository) lives in ATP_EquationalPath.wl.  Forward-
   declare it so TStringPath's fallback and the shared Private re-walk
   below resolve to the same public symbol regardless of load order. *)
TFindEquationalPath;

SetUsage[TStringPath, "TStringPath[thm$, axioms$] proves a string-rewriting theorem (TFindStringProof shapes) and returns the rewrite path decoded back to plain strings: the list of words from the theorem's source word to its target word.
Returns a Failure when the goal is not proved.  Intermediate CenterDot re-bracketings introduced by the associativity bridge decode to the same word; adjacent duplicates are deleted."];

(* Forward declarations: the Kernel loader's canonical string sort
   places this file BEFORE ATP.wl ("atp_strings" sorts ahead of
   "atp." once punctuation is canonically ranked), so the sibling's
   public symbols may not exist yet at parse time.  A bare mention
   here creates them in WolframInstitute`THVMLink`ATP` (the current context), and
   ATP.wl later attaches its definitions to the SAME symbols.
   Without this, the Private bodies below would mint shadow
   WolframInstitute`THVMLink`ATP`Private` copies and call an undefined function.
   TProofObject.wl, which also loads later, owns TProofObject. *)
TFindProof;
TProofObject;

Begin["`Private`"];

(* === Word encoding ================================================= *)

(* "ABC" -> A\[CenterDot](B\[CenterDot]C): one Global symbol per
   character, right-nested CenterDot, the WFR FindStringProof
   encoding (convertStringToOperator).  Symbols are constructed via
   Symbol["Global`" <> ch] rather than ToExpression so single capital
   letters that name System symbols (C, D, E, I, N, O) stay inert
   word letters instead of evaluating.  Letters only; anything else
   throws the TATPError shape TFindProof surfaces as $Failed. *)
atpStringToWord[s_String] := Block[{chars = Characters[s]},
    If[ chars === {} || ! AllTrue[chars, StringMatchQ[#, LetterCharacter] &],
        Throw[Failure["TATPParseError", <|"Word" -> s, "Reason" -> "expected a nonempty word of letters"|>], "TATPError"]
    ];
    (* Quiet the shdw chatter a fresh Global`C / Global`D / etc emits
       when it shadows the System symbol of the same name. *)
    Fold[CenterDot[#2, #1] &, Reverse[Quiet[Symbol["Global`" <> #], {General::shdw}] & /@ chars]]
]

(* Inverse: flatten ANY CenterDot bracketing back to the plain string.
   Path intermediates re-bracket through the associativity bridge, so
   the decode must not assume the right-comb shape. *)
atpWordToString[w_] := Block[{leaves = Flatten[w //. CenterDot[x_, y_] :> {x, y}]},
    If[AllTrue[leaves, MatchQ[#, _Symbol] &], StringJoin[SymbolName /@ leaves], $Failed]
]

(* One string-rewriting item (axiom or theorem) in engine shape.  A
   Rule of words stays a Rule (pre-oriented, one-directional); every
   other pair shape becomes an equation.  Inactive[Equal] output
   keeps a reflexive pair from collapsing to True. *)
atpStringItem[l_String -> r_String] := atpStringToWord[l] -> atpStringToWord[r]
atpStringItem[TwoWayRule[l_String, r_String]] :=
    Inactive[Equal][atpStringToWord[l], atpStringToWord[r]]
atpStringItem[l_String == r_String] :=
    Inactive[Equal][atpStringToWord[l], atpStringToWord[r]]
atpStringItem[{l_String, r_String}] :=
    Inactive[Equal][atpStringToWord[l], atpStringToWord[r]]
atpStringItem[bad_] := Throw[Failure["TATPParseError", <|"Item" -> bad, "Reason" -> "expected a word pair: \"l\" -> \"r\", \"l\" == \"r\", \"l\" <-> \"r\", or {\"l\", \"r\"}"|>], "TATPError"]

(* The engine proves a goal as an equation, so a Rule theorem goes in as
   one; atpStringDirect then checks that the axioms rewrite its left word
   into its right word.  Only AXIOMS keep Rule's pre-orientation in the
   engine. *)
atpStringGoal[l_String -> r_String] :=
    Inactive[Equal][atpStringToWord[l], atpStringToWord[r]]
atpStringGoal[item_] := atpStringItem[item]

(* The associativity bridge: a rewrite fires at any position of a word
   only because the word can re-bracket around it.  The bound
   variables must be GLOBAL symbols: the proof lifter round-trips
   variable NAMES through the C engine and reconstructs them in
   Global`, so a Private-context variable never compares equal on the
   way back and the ProofObject collapses to $Failed.  Multi-character
   names cannot collide with single-letter word symbols. *)
$atpStringAssoc = With[{x = Symbol["Global`x$w"], y = Symbol["Global`y$w"], z = Symbol["Global`z$w"]},
    ForAll[{x, y, z}, CenterDot[x, CenterDot[y, z]] == CenterDot[CenterDot[x, y], z]]]

(* === TFindStringProof ============================================== *)

(* A single-pair item at top level: {"l", "r"} means ONE pair (a bare
   word is never a theorem or axiom, so the 2-string list is
   unambiguous). *)
atpStringGoals[{l_String, r_String}] := {atpStringGoal[{l, r}]}
atpStringGoals[thms_List] := atpStringGoal /@ thms
atpStringGoals[thm_] := {atpStringGoal[thm]}

atpStringAxioms[{l_String, r_String}] := {atpStringItem[{l, r}]}
atpStringAxioms[axs_List] := atpStringItem /@ axs
atpStringAxioms[ax_] := {atpStringItem[ax]}

TFindStringProof[thms_, axioms_, opts : OptionsPattern[TFindProof]] := TFindStringProof[
    thms, axioms,
    If[ OptionValue[TFindProof, {opts}, "ProofForm"] === "TProofObject", "TProofObject", "ProofObject"],
    opts
]
TFindStringProof[thms_, axioms_, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[TFindProof]] := Catch[
    Block[{
        goals = Replace[atpStringGoals[thms], {g_} :> g],
        axs = Append[atpStringAxioms[axioms], $atpStringAssoc],
        (* Word letters and the bridge variables are forced into Global`
           (atpStringToWord / $atpStringAssoc).  decodeAtpTerm now restores
           the held originals, so the decoded statements / path are correct
           in any caller context -- but the built-in ProofObject verifier
           ([ProofFunction]) the goal-directed lift gates on is still
           context-fragile on a non-Global ambient context, so pin the proof
           to Global` until the native TProofObject verifier replaces it. *)
        $Context = "Global`",
        $ContextPath = Prepend[DeleteCases[$ContextPath, "Global`"], "Global`"]
    },
        atpStringDirect[TFindProof[goals, axs, returnSpec, opts], returnSpec, atpStringTheorems[thms], axioms]
    ],
    "TATPError"
]

(* Which theorems were written as rules "l" -> "r", as {l, r} in goal order; None for the others. *)
atpStringTheorems[{_String, _String}] := {None}
atpStringTheorems[thms_List] := Replace[thms, {(l_String -> r_String) :> {l, r}, _ -> None}, {1}]
atpStringTheorems[thm_] := atpStringTheorems[{thm}]

(* The axioms as directed word pairs {l, r}: a rule rewrites one way, an equation both ways. *)
atpStringPairs[{l_String, r_String}] := {{l, r}, {r, l}}
atpStringPairs[axs_List] := Join @@ (atpStringPair /@ axs)
atpStringPairs[ax_] := atpStringPair[ax]
atpStringPair[l_String -> r_String] := {{l, r}}
atpStringPair[HoldPattern[TwoWayRule[l_String, r_String] | Equal[l_String, r_String] | {l_String, r_String}]] := {{l, r}, {r, l}}
atpStringPair[_] := {}

(* A shortest rewrite path from word u to word v under the directed pairs, found by a breadth-first
   search: the list of words, Missing["NotReachable"] when every word the pairs reach from u is
   seen without v, or Missing["Bound"] after $atpStringRewriteCap words. *)
$atpStringRewriteCap = 20000;
atpStringRewrite[u_String, v_String, pairs_List] := Module[{parent = <|u -> None|>, frontier = {u}},
    While[ frontier =!= {} && ! KeyExistsQ[parent, v] && Length[parent] < $atpStringRewriteCap,
        frontier = Join @@ Last @ Reap @ Do[
            Scan[If[ ! KeyExistsQ[parent, #], parent[#] = x; Sow[#]] &,
                Flatten[StringReplaceList[x, #[[1]] -> #[[2]]] & /@ pairs]],
            {x, frontier}]];
    Which[
        KeyExistsQ[parent, v], Reverse @ NestWhileList[parent, v, parent[#] =!= None &],
        frontier === {}, Missing["NotReachable"],
        True, Missing["Bound"]]
]

(* The engine proves that the two words of a goal are equal: completion orients the lemmas it
   derives by its term ordering, not by the direction of the rules, so "AABB" -> "BBAA" under
   "BA" -> "AB" is equal (both words reduce to AABB) though the rule never rewrites AABB into
   BBAA.  A theorem written as a rule holds when the rules rewrite its left word into its right
   word, the equations applied both ways (atpStringRewrite).  The engine's proof of equality
   comes first, so the search runs only on words the axioms make equal, and with no one-way rule
   among the axioms equality is the rewrite.  A rewrite gives the theorem as a rule and its
   path; no rewrite gives a Failure, and the status "Refuted" when the search saw every word the
   rules reach. *)
TFindStringProof::norewrite = "`1` and `2` are equal when the rules are read as equations, but the rules do not rewrite `1` into `2`.";
TFindStringProof::rewritebound = "No rewrite of `1` into `2` was found among the first `3` words the rules reach from `1`.";

atpStringDirect[res_, spec_, thms_List, axioms_] /; ! FreeQ[thms, {_String, _String}] := Module[{
    pairs = atpStringPairs[axioms], dirsFn
},
    dirsFn[] := dirsFn[] = If[ AllTrue[pairs, MemberQ[pairs, Reverse[#]] &],
        Replace[thms, {_String, _String} -> True, {1}],
        Replace[thms, {l_String, r_String} :> atpStringRewrite[l, r, pairs], {1}]];
    Replace[res, {
        a_Association /; ListQ[spec] || spec === All :>
            Association @ KeyValueMap[#1 -> atpStringDirectValue[#1, #2, thms, dirsFn, pairs] &, a],
        v_ :> atpStringDirectValue[spec, v, thms, dirsFn, pairs]}]
]
atpStringDirect[res_, _, _, _] := res

(* dirsFn[] gives, per goal, None (not a rule), True (no one-way axiom, so equality is the
   rewrite), a list of words (a rewrite path), or a Missing (no rewrite). *)
atpStringDirectValue["ProofObject", po_ProofObject, thms_, dirsFn_, _] := With[{d = dirsFn[]},
    If[ MemberQ[d, _Missing],
        atpStringNoRewrite[thms, d],
        ReplacePart[po, 2 -> atpStringStateRules[po[[2]], d]]]]
atpStringDirectValue["TProofObject", TProofObject[a_Association], thms_, dirsFn_, _] := With[{d = dirsFn[]},
    If[ MemberQ[d, _Missing],
        atpStringNoRewrite[thms, d],
        TProofObject[Append[a, "Theorem" -> atpStringStateRules[a["Theorem"], d]]]]]
atpStringDirectValue["Status", "Proved", thms_, dirsFn_, _] := With[{d = dirsFn[]},
    Which[
        MemberQ[d, Missing["NotReachable"]], "Refuted",
        MemberQ[d, _Missing], "Failed",
        True, "Proved"]]
atpStringDirectValue["Path", path_List, thms_, dirsFn_, pairs_] := With[{d = dirsFn[]},
    Which[
        MemberQ[d, _Missing], atpStringNoRewrite[thms, d],
        Length[d] === 1, atpStringPathOf[First[d], path, pairs],
        True, MapThread[atpStringPathOf[#1, #2, pairs] &, {d, path}]]]
atpStringDirectValue["Statistics", a : KeyValuePattern["Status" -> "Proved"], thms_, dirsFn_, pairs_] :=
    Append[a, "Status" -> atpStringDirectValue["Status", "Proved", thms, dirsFn, pairs]]
atpStringDirectValue[_, v_, _, _, _] := v

(* The engine's path when each of its steps is a rewrite by the axioms, else the search's. *)
atpStringPathOf[words_List, enginePath_, pairs_] := With[{ws = atpWordToString /@ enginePath},
    If[ ListQ[enginePath] && FreeQ[ws, $Failed] &&
            AllTrue[Partition[atpSquashDups[ws], 2, 1], ListQ[atpStringRewrite[#[[1]], #[[2]], pairs]] &],
        enginePath,
        atpStringToWord /@ words]]
atpStringPathOf[_, enginePath_, _] := enginePath

atpStringStateRules[thm_, d_List] := Module[{thms = Replace[thm, {l_List :> l, a_And :> List @@ a, t_ :> {t}}], stated},
    stated = MapThread[If[ #2 === None, #1, Replace[#1, Equal[l_, r_] :> Rule[l, r]]] &, {thms, d}];
    Replace[thm, {_List :> stated, _And :> And @@ stated, _ :> First[stated]}]]

atpStringNoRewrite[thms_, d_List] := Replace[First @ Cases[Transpose[{thms, d}], {_, _Missing}],
    {{{l_, r_}, Missing["NotReachable"]} :> atpOutcome[TFindStringProof::norewrite, l, r],
     {{l_, r_}, _} :> atpOutcome[TFindStringProof::rewritebound, l, r, $atpStringRewriteCap]}]

(* === Dataset path re-walk (shared with ATP_EquationalPath.wl) ====== *)

(* Strip the HoldForm / Inactive wrappers of a dataset row's
   Statement down to the bare {lhs, rhs}. *)
atpRowEq[row_] := Replace[row["Statement"], {
    HoldForm[Inactive[Equal][l_, r_]] :> {l, r},
    HoldForm[l_ == r_] :> {l, r},
    Inactive[Equal][l_, r_] :> {l, r},
    (l_ == r_) :> {l, r},
    _ :> $Failed}]

(* Re-walk the dataset's per-goal linear chain
   {Hypothesis, g} -> SubstitutionLemma* -> {Conclusion, g}.  Each
   row's Statement is the running equation after its step; collapsing
   adjacent duplicates in the lhs column gives the lhs-side rewrite
   sequence (ditto rhs), and the two sequences meet at the shared
   normal form: the same join shape atpGoalPaths assembles from the
   live chain.  This is the robust fallback the ported FindEquationalPath
   walker (ATP_EquationalPath.wl) leans on for proofs whose steps its
   upstream unifier cannot reconstruct -- notably string-rewriting
   CriticalPairLemmas. *)
atpDatasetGoalSides[rows_Association, g_Integer] := Block[{hypKey = {"Hypothesis", g}, concKey = {"Conclusion", g}, walk, eqs, lSeq, rSeq},
    If[! KeyExistsQ[rows, hypKey] || ! KeyExistsQ[rows, concKey], Return[$Failed]];
    (* The per-goal chain is linear: walk backward from the Conclusion
       via Proof.Input until the Hypothesis (bounded by the row count,
       so a malformed cyclic Input chain cannot loop). *)
    walk = NestWhileList[rows[#]["Proof"]["Input"] &, concKey, # =!= hypKey && KeyExistsQ[rows, #] &, 1, Length[rows] + 1];
    If[Last[walk] =!= hypKey, Return[$Failed]];
    eqs = atpRowEq[rows[#]] & /@ Reverse[walk];
    If[MemberQ[eqs, $Failed], Return[$Failed]];
    lSeq = First /@ Split[eqs[[All, 1]]];
    rSeq = First /@ Split[eqs[[All, 2]]];
    If[Last[lSeq] === Last[rSeq], {lSeq, rSeq}, $Failed]
]

atpDatasetGoalPath[rows_Association, g_Integer] := Replace[atpDatasetGoalSides[rows, g],
    {l_List, r_List} :> Join[l, Rest @ Reverse @ r]]

(* The bare path off a ProofObject: one path per Hypothesis, the single
   path when there is one goal.  $Failed when no chain reconstructs. *)
atpDatasetEqPath[po_ProofObject] := Block[{rows = Association @ Normal @ po["ProofDataset"], goals},
    If[! AssociationQ[rows], Return[$Failed]];
    goals = Sort @ Cases[Keys[rows], {"Hypothesis", g_Integer} :> g];
    Replace[atpDatasetGoalPath[rows, #] & /@ goals, {{} -> $Failed, {single_} :> single}]
]

(* === TStringPath ==================================================== *)

atpSquashDups[l_List] := First /@ Split[l]

TStringPath[thms_, axioms_, opts : OptionsPattern[TFindProof]] := Block[{res = TFindStringProof[thms, axioms, {"Status", "Path"}, opts], path},
    If[ ! AssociationQ[res], Return[res]];
    path = res["Path"];
    (* The prove-time "Path" reads the engine's live goal chain, which is
       not always recorded for a multi-goal conjunction.  When the goal is
       proved, fall back to re-walking a ProofObject's proof dataset, which
       reconstructs the same per-goal chains at the cost of building the
       ProofObject. *)
    If[ FailureQ[path] && res["Status"] === "Proved",
        With[{po = TFindStringProof[thms, axioms, "ProofObject", opts]},
            If[MatchQ[po, _ProofObject], path = Replace[atpDatasetEqPath[po], $Failed -> path]]]
    ];
    Which[
        ! ListQ[path], path,
        path =!= {} && ListQ[First[path]],
            atpSquashDups[atpWordToString /@ #] & /@ path,
        True, atpSquashDups[atpWordToString /@ path]
    ]
]

End[];

EndPackage[];
