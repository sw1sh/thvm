(* ::Package:: *)
(* ATP_ProofGraph.wl -- proof reconstruction: ProofDataset key conventions, axiom / hypothesis
   preprocessing, the rewrite-rule list, the ProofDataset builder, the
   C-engine proof decoder, and the critical-pair-lemma DAG that TFindProof
   decodes a completion trace into a verifier-shaped ProofObject through.

   Sibling of ATP.wl in the WolframInstitute`THVMLink`ATP` context; the recursive Kernel
   loader Gets it after ATP.wl (files sorted by {depth, lowercased path}),
   and it shares the WolframInstitute`THVMLink`ATP`Private` context, so it references
   ATP.wl's loaders, encoder, and helpers by bare name. *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"WolframInstitute`THVMLink`"}];

Begin["`Private`"];

(* === ProofDataset key conventions ================================ *)

(* Use the same keys WL's ProofObject expects so our dataset matches
   the FindEquationalProof shape exactly. *)
$AxiomSym = "Axiom"
$HypothesisSym = "Hypothesis"
$SubstitutionLemmaSym = "SubstitutionLemma"
$ConclusionSym = "Conclusion"

(* Convert an `Inactive[Equal][lhs, rhs]` value to the
   `HoldForm[Equal[lhs, rhs]]` shape WL's verifier expects.
   HoldForm[ie] holds ie's value, then /. swaps the held
   Inactive[Equal] head for plain Equal -- Equal stays held by
   HoldForm, so tautologies like Equal[x, x] do NOT collapse to
   True.  Verifier path: With-binds Statement, Inactivate restores
   Inactive[Equal], ReleaseHold strips HoldForm.  A pattern x_ becomes
   the symbol x: FindEquationalProof's statements name variables plainly
   (its Rule fields carry the patterns), and a statement with x_ in it
   reads as a foreign term to a consumer that replays the dataset, such
   as TypeTheory's FindEquationalProof tactic. *)
toHoldEq[expr_] := HoldForm[expr] /. {Inactive[Equal] -> Equal, Verbatim[Pattern][s_Symbol, _] :> s}

(* === axiom / hypothesis preprocessing ============================= *)

(* Ported from the UnfailingKnuthBendixCompletion resource-function
   notebook: quantifier elimination (ForAll -> Pattern,
   Exists -> Skolem) and canonical pattern-variable naming.  Used by
   the string form of TFindProof to normalize the
   AxiomaticTheory-resolved formulas. *)

wrap[expr_, head_ : List] := Replace[expr, x : Except[_head] :> head[x]]

(* Rename every Pattern variable in `expr` to a canonical short name
   (a, b, c, ..., then a1, b1, ... if more are needed).
   IMPORTANT: the short names live in the user-visible Global` context,
   so if a user has e.g. `c = "x"` set globally and an axiom binds three
   variables (renamed a/b/c), the third pattern variable Pattern[c, _]
   gets caught by the global binding when downstream code touches its
   bare-c reference -- the encoder later sees "x" where it expected a
   matched value, Folds over the String head, and SIGSEGVs the kernel.
   Guard against this by escaping the canonical names if the global
   binding already exists.  Without the guard, any of c / m / x / a /
   b / d / f / g / h would be a footgun. *)
(* avoid lists names the canonical names must skip: a goal's constants, so a theory's variable
   a_ never shares a name with the goal's constant a. *)
CanonicalizePatterns[expr_, avoid_List : {}] := Module[{
    chars = CharacterRange["a", "z"],
    patts = DeleteDuplicates[Cases[expr, _Pattern, All, Heads -> True]]
},
    chars = Select[First @ NestWhile[
        Apply[{cs, k} |-> {Join[cs, (StringJoin[#, ToString[k]] &) /@ cs], k + 1}],
        {chars, 1}, Length[Complement[First[#], avoid]] < Length[patts] &], ! MemberQ[avoid, #] &];
    expr /. MapIndexed[
        With[{canonical = Pattern @@ {
                atpFreshGlobalSymbol[Extract[chars, #2]], Last[#1]}},
            Verbatim[#1] :> canonical] &,
        patts]
]

(* Return the Symbol for `name` if its OwnValues + DownValues are empty;
   otherwise suffix with `$Atp<k>` (k bumped per probe) until a fresh
   Symbol is found.  Keeps the canonical-pattern naming free of
   user-globals collisions.  OwnValues/DownValues are HoldFirst, so the
   freshness check threads the candidate name through `With` to force
   substitution of the actual System symbol before introspection. *)
atpFreshGlobalSymbol[name_String] := Module[{n = name, k = 0},
    While[
        Quiet @ Check[
            With[{sym = Symbol[n]},
                OwnValues[sym] =!= {} || DownValues[sym] =!= {}],
            True (* introspection errored -- treat name as taken *)],
        k++; n = name <> "$Atp" <> ToString[k]];
    Symbol[n]
]

(* Forward ref: skolemPatterns calls universalPatterns. *)
skolemPatterns[expr_ /; ! FreeQ[expr, _Exists], bound_ : {}] :=
    expr //. HoldPattern[Exists[var_, cond___, sub_]] :> With[{vars = wrap[var]},
        With[{repl = Thread[vars -> (If[Length[bound] > 0, Unique[#] @@ bound, Unique[#]] &) /@ vars]},
            If[ Length[{cond}] > 0,
                universalPatterns[sub, bound] && cond /. repl,
                universalPatterns[sub, bound] /. repl]]]
skolemPatterns[expr_, ___] := expr

universalPatterns[expr_ /; ! FreeQ[expr, _ForAll], bound_ : {}] :=
    expr //. HoldPattern[ForAll[var_, cond___, ForAll[var2_, cond2___, sub_]]] :>
        ForAll[Join[wrap[var], wrap[var2]], cond && cond2, sub] //.
    HoldPattern[ForAll[var_, cond___, sub_]] :> With[{vars = wrap[var]},
        With[{repl = Thread[vars -> Unique /@ vars]},
            With[{patternRepl = MapAt[Pattern[#, _] &, repl, {All, 2}]},
                With[{res = skolemPatterns[sub, Join[vars, bound]] /. patternRepl},
                    If[ Length[{cond}] > 0,
                        With[{newCond = cond /. repl}, res /; newCond],
                        res]]]]]
universalPatterns[expr_, ___] := expr

unquantifyFormula[expr_] := expr /. {
    Inactive[Equal][a_, b_] :> a == b,
    Inactive[Unequal][a_, b_] :> Unequal[a, b],
    universal_ForAll :> universalPatterns[universal],
    existential_Exists :> skolemPatterns[existential]}

(* === rewrite-rule list ============================================ *)

(* Strip Pattern[s, Blank[]] wrappers down to the bare symbol s.
   Used to convert an axiom rhs (which has Pattern[s, _] in the same
   shape as the lhs) into a Rule rhs that substitutes the bound
   value back instead of leaking the pattern variable. *)
stripPatterns[expr_] := expr /.
    Verbatim[Pattern][s_Symbol, _Blank] :> s

(* Forward + backward Rule entries for one axiom -- two-element
   list, used by buildRuleList's Table+Flatten.  RHS has Pattern
   wrappers stripped so substitution binds and re-emits bare
   symbols instead of literal `x_`s. *)
oneAxiomRules[axioms_, axiomKeys_, i_] := Block[{ax = axioms[[i]], key = axiomKeys[[i]]},
    {
        <|
            "Rule" -> ax[[1]] -> stripPatterns[ax[[2]]],
            "AxiomKey" -> key,
            "Direction" -> 1,
            "OrientedStmt" -> ax
        |>,
        <|
            "Rule" -> ax[[2]] -> stripPatterns[ax[[1]]],
            "AxiomKey" -> key,
            "Direction" -> 2,
            "OrientedStmt" -> Reverse[ax]
        |>
    }
]

buildRuleList[axioms_, axiomKeys_] := Flatten[Table[oneAxiomRules[axioms, axiomKeys, i], {i, Length[axioms]}], 1]

(* === ProofDataset builder ========================================= *)

(* Build one chain-step entry for the dataset.  Splits the absolute
   FirstPosition into {Side, RelativePos}.  Returns a Rule
   key -> assoc.

   Orientation carries the chain's use direction for the construct
   axiom: Direction 1 (forward) -> Orientation 1, Direction 2
   (backward) -> Orientation -1.  ConstructSide stays 1.  WL's
   verifier computes orientation = Replace[CS, {2->-1}] * Orientation
   then reverses the construct's Statement iff orientation === -1, so
   a Direction-2 step makes the verifier read the axiom's `lhs ==
   rhs` Statement as the rule `rhs -> lhs` -- exactly the backward
   rewrite the chain applied. *)
chainEntry[stepRec_, isLast_, lemmaIdx_, prevKey_, ruleEntry_, concIdx_] := Block[{stepKey, absPos, side, relPos, statement},
    stepKey = If[isLast, {$ConclusionSym, concIdx}, {$SubstitutionLemmaSym, lemmaIdx}];
    absPos = stepRec["Position"];
    side = If[Length[absPos] >= 1, absPos[[1]], 1];
    relPos = If[Length[absPos] >= 1, Drop[absPos, 1], {}];
    statement = toHoldEq[stepRec["NewExpr"]];
    stepKey -> <|
        "Statement" -> statement,
        "Proof" -> <|
            "Input" -> prevKey,
            "Construct" -> ruleEntry["AxiomKey"],
            "Position" -> relPos,
            "Rule" -> stepRec["Rule"],
            "Orientation" -> If[ruleEntry["Direction"] === 2, -1, 1],
            "ConstructSide" -> 1,
            "InputOrientation" -> 1,
            "Side" -> side,
            "OutputExpression" -> statement,
            "Source" -> "synth"
        |>
    |>
]

(* Degenerate "Conclusion" entry for the trivial-tautology case
   (the conjecture was already x == x).  Points back to the
   Hypothesis with no rule applied.  `concIdx` is the goal index --
   conjunct g of a multi-goal conjunction closes {Hypothesis, g}
   into {Conclusion, g}; a single goal is g == 1. *)
trivialConclusionEntry[hypInactive_, concIdx_] := {$ConclusionSym, concIdx} -> <|
    "Statement" -> toHoldEq[hypInactive],
    "Proof" -> <|
        "Input" -> {$HypothesisSym, concIdx},
        "Construct" -> {$HypothesisSym, concIdx},
        "Position" -> {},
        "Rule" -> Rule @@ {hypInactive[[1]], hypInactive[[1]]},
        "Orientation" -> 1,
        "ConstructSide" -> 1,
        "InputOrientation" -> 1,
        "Side" -> 1,
        "OutputExpression" -> toHoldEq[hypInactive],
        "Source" -> "trivial"
    |>
|>

(* Assemble the sorted ProofDataset from finished rewrite chains, one
   per goal (FindEquationalProof multi-goal parity: one {Hypothesis, g}
   and one {Conclusion, g} row per conjunct, SubstitutionLemma rows
   numbered globally across the goals).  `conjPairs` and `chains` are
   parallel lists; each chain is a list of step records (<|NewExpr,
   Position, RuleIdx, Rule|>); `ruleList` is the forward+backward rule
   table the RuleIdx fields index into.  An empty chain is the
   trivial-tautology case for that conjunct. *)
assembleGoalsDataset[axioms_, conjPairs_, chains_, ruleList_] := Block[{axCount = Length[axioms], hypsInactive, axiomEntries, hypEntries, slN = 0, chainEntries, allEntries},
    hypsInactive = Inactive[Equal] @@ # & /@ conjPairs;
    axiomEntries = Table[
        {$AxiomSym, k} -> <|
            "Statement" -> toHoldEq[Inactive[Equal] @@ axioms[[k]]],
            "Proof" -> <||>
        |>,
        {k, axCount}
    ];
    hypEntries = Table[
        {$HypothesisSym, g} -> <|
            "Statement" -> toHoldEq[hypsInactive[[g]]],
            "Proof" -> <||>
        |>,
        {g, Length[conjPairs]}
    ];
    chainEntries = Join @@ Table[
        Block[{chain = chains[[g]], base = slN},
            If[ chain === {},
                {trivialConclusionEntry[hypsInactive[[g]], g]},
                slN += Length[chain] - 1;
                Table[
                    chainEntry[
                        chain[[s]],
                        s === Length[chain],
                        base + s,
                        If[s === 1, {$HypothesisSym, g}, {$SubstitutionLemmaSym, base + s - 1}],
                        ruleList[[chain[[s, "RuleIdx"]]]],
                        g
                    ],
                    {s, Length[chain]}
                ]
            ]
        ],
        {g, Length[conjPairs]}
    ];
    allEntries = Join[axiomEntries, hypEntries, chainEntries];
    pruneUnusedAxioms @ SortBy[allEntries, $ProofKeyOrder[First[#]] &]
]

(* Single-goal surface kept for the existing call sites. *)
assembleDataset[axioms_, conjPair_, chain_, ruleList_] := assembleGoalsDataset[axioms, {conjPair}, {chain}, ruleList]

$ProofKeyOrder[{"Axiom", k_}] := {1, k}
$ProofKeyOrder[{"Hypothesis", k_}] := {2, k}
$ProofKeyOrder[{"CriticalPairLemma", k_}] := {3, k}
$ProofKeyOrder[{"SubstitutionLemma", k_}] := {4, k}
$ProofKeyOrder[{"Conclusion", k_}] := {5, k}
$ProofKeyOrder[_] := {6, 0}

(* FindEquationalProof parity: FEP's ProofDataset lists only the axioms
   its proof actually cites (as an Input / Construct / MatchingConstruct
   of some later entry), not the whole input axiom set -- a 1-axiom
   commutativity rewrite over a 6-axiom Boolean theory is a 3-row proof
   (one Axiom, the Hypothesis, the Conclusion), not an 8-row one.

   Drop every {"Axiom", k} row no other entry's Proof references, then
   renumber the survivors 1..m in their original order and rewrite every
   citation through that map.  The proof body is structurally unchanged:
   it only ever cited the kept axioms, and the renumber is a bijection on
   the keys it cites, so the verifier replays identically.  Hypothesis /
   CriticalPairLemma / SubstitutionLemma / Conclusion keys are untouched
   (only Axiom indices move).  Applied as the final step of both the
   axiom-cited EXT dataset and the completion-trace CPL dataset. *)
pruneUnusedAxioms[entries_List] := Block[{cited, axKeys, keptAx, axRule},
    (* Axiom indices any entry's Proof cites (Input / Construct /
       MatchingConstruct); the {0, Infinity} scan also catches a
       citation nested in a list field, should one ever appear. *)
    cited = DeleteDuplicates @ Cases[Lookup[#, "Proof", <||>] & /@ Values[Association[entries]], {"Axiom", k_} :> k, {0, Infinity}];
    axKeys = Cases[Keys[entries], {"Axiom", k_} :> k];
    keptAx = Select[axKeys, MemberQ[cited, #] &];
    (* No axiom dropped -> identity (keeps the common path byte-identical). *)
    If[Length[keptAx] === Length[axKeys], Return[entries]];
    (* Concrete `{"Axiom", old} -> {"Axiom", new}` rewrite rules, one per
       kept axiom -- built with the renumber substituted in so the
       ReplaceAll below carries no unresolved lookup (a held axRemap[k]
       on a delayed rhs would leak). *)
    axRule = MapIndexed[{"Axiom", #1} -> {"Axiom", First[#2]} &, keptAx];
    (Function[rule,
        With[{key = First[rule] /. axRule, val = Last[rule]},
            If[ MatchQ[First[rule], {"Axiom", _}] && ! MemberQ[keptAx, First[rule][[2]]],
                Nothing,
                key -> (val /. axRule)]]
    ] /@ entries) // DeleteCases[Nothing]
]

(* Waldmeister protocol-order presentation: stable-sort the completion
   lemma block (the entries tagged in entryTi) by the trace index that
   emitted each entry -- the C trace is stamped in formation order, so
   this reproduces WM's PCL chronology (= FindEquationalProof's step
   sequence) instead of the goal-backwards discovery order the
   depth-first resolveTrace emits in.  CriticalPairLemma /
   SubstitutionLemma keys are renumbered 1..k in the new order and
   every citation rewritten through the bijection (goal-chain entries
   keep their positions AND their numbers: the chain shares the slN
   counter, so its keys sit above the renumbered range).

   Depth-first emission guarantees a citee's trace index never exceeds
   its citer's, so the sorted block stays verifier-replayable; the
   fold below re-checks that invariant on the final list and falls
   back to the untouched input on any violation (never trade a valid
   proof for presentation parity). *)
wmSelectionOrderEntries[allEntries_List, entryTi_Association] := Block[
    {taggedPos, block, sorted, cplOld, slOld, renum, out, defined, ok},
    If[ Environment["THVM_ATP_NO_WMORDER"] =!= $Failed, Return[allEntries]];
    If[ Length[entryTi] === 0, Return[allEntries]];
    taggedPos = Select[Range[Length[allEntries]],
        KeyExistsQ[entryTi, allEntries[[#, 1]]] &];
    If[ taggedPos === {}, Return[allEntries]];
    block = allEntries[[taggedPos]];
    (* NOT Lookup (the keys are lists, which Lookup threads over) and
       NOT SortBy (whose canonical-element tiebreak is not stable):
       bracket access takes the key literally, Ordering keeps equal
       keys in emission order. *)
    sorted = block[[Ordering[
        Replace[entryTi[First[#]], _Missing -> {Infinity, 0}] & /@ block]]];
    If[ sorted === block, Return[allEntries]];
    (* Renumber over the FULL per-kind keyspace: the goal-chain
       entries share the slN counter with the lemma block, so their
       (untagged) numbers interleave with the tagged ones -- a
       tagged-only renumber would collide keys.  New order: tagged
       keys in sorted (chronology) order, then untagged keys in their
       existing list order (the goal chain stays at the tail, where
       FEQ puts it). *)
    cplOld = Join[
        Cases[First /@ sorted, {"CriticalPairLemma", k_} :> k],
        Cases[First /@ Delete[allEntries, List /@ taggedPos], {"CriticalPairLemma", k_} :> k]];
    slOld = Join[
        Cases[First /@ sorted, {"SubstitutionLemma", k_} :> k],
        Cases[First /@ Delete[allEntries, List /@ taggedPos], {"SubstitutionLemma", k_} :> k]];
    renum = DeleteCases[
        Join[
            MapIndexed[{"CriticalPairLemma", #1} -> {"CriticalPairLemma", First[#2]} &, cplOld],
            MapIndexed[{"SubstitutionLemma", #1} -> {"SubstitutionLemma", First[#2]} &, slOld]],
        r_ /; First[r] === Last[r]];
    (* Dispatch hashes the (potentially hundreds of) renumber rules so
       the citation rewrite is one hashed lookup per subexpression
       instead of a linear rule scan -- same replacement semantics. *)
    out = ReplacePart[allEntries, Thread[taggedPos -> sorted]] /. Dispatch[renum];
    If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
        WriteString["stderr", "[wmorder] tagged=", ToString[Length[taggedPos]],
            " renumbered=", ToString[Length[renum]], "\n"]];
    (* Replay-order safety net: every citation must precede its citer. *)
    defined = <||>; ok = True;
    Do[ Block[{cites = DeleteDuplicates @ Cases[Last[e],
                {kind_String, _Integer} /; MemberQ[
                    {"Axiom", "Hypothesis", "CriticalPairLemma", "SubstitutionLemma"},
                    kind], {0, Infinity}]},
        If[ ! AllTrue[cites, KeyExistsQ[defined, #] &],
            If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
                WriteString["stderr", "[wmorder] FALLBACK at ", ToString[First[e], InputForm],
                    " missing=", ToString[Select[cites, ! KeyExistsQ[defined, #] &], InputForm], "\n"]];
            ok = False; Break[]];
        defined[First[e]] = True],
        {e, out}];
    If[ ok, out, allEntries]
]

(* === C-engine proof decoder ======================================= *)

(* ATP terms use two tags: TAG_CTR (20) for labelled constructors
   (a function head or, nullary, a constant symbol) and TAG_FVR (22)
   for first-order variables. *)
$AtpTagCTR = 20
$AtpTagFVR = 22
$AtpTagNUM = 10

(* Original-symbol tables, dynamically scoped by the decode drivers from
   the encoder state (label -> Hold[symbol], varId -> Hold[symbol]).  When
   a label / id is present, decodeAtpTerm restores the caller's actual
   held symbol rather than re-interning Symbol[name] in the ambient
   $Context: identity-preserving and context-free.  Default <||> keeps
   the name-based fallback (and any caller that does not set them)
   byte-identical to the prior behaviour. *)
$atpSymObj = <||>;
$atpVarObj = <||>;

(* Resolve one bare constant: the held original if the encoder captured
   it, else a numeric literal back to its value, else a fresh symbol of
   that name. *)
atpHeadFor[label_, name_] := If[ KeyExistsQ[$atpSymObj, label],
    ReleaseHold @ $atpSymObj[label],
    If[ StringMatchQ[name, NumberString], Interpreter["Number"][name], Symbol[name]]]

(* A proof dataset is well-founded when no lemma rests on a goal
   hypothesis: each Conclusion g is reached by the Input chain from
   Hypothesis g, and every Construct / MatchingConstruct any row cites
   derives from the axioms alone.  A row derived from a hypothesis is an
   instance of that goal, not a general lemma; citing one lets a
   conclusion rest on itself, directly or through another conjunct.  The
   ProofObject verifier replays every step but does not check this, so
   TFindProof does before it returns a proof. *)
atpProofWellFoundedQ[ds_] := Module[{rows, deps, onGoal, busy = <||>}, WithCleanup[
    rows = Association[ds];
    deps[k_] := With[{p = Lookup[Lookup[rows, Key[k], <||>], "Proof", <||>]},
        DeleteMissing[{Lookup[p, "Input", Missing[]], Lookup[p, "Construct", Missing[]],
            Lookup[p, "MatchingConstruct", Missing[]]}]];
    (* a citation cycle counts as resting on a goal: such a dataset is
       not a derivation at all.  A hypothesis whose two sides are one
       term holds by reflexivity, so citing it rests on no goal: the
       proof of a goal a == a rewrites with it as the identity a -> a
       (trivialConclusionEntry). *)
    onGoal[k_] := onGoal[k] = Which[
        MatchQ[k, {"Hypothesis", _}],
            ! MatchQ[Lookup[Lookup[rows, Key[k], <||>], "Statement"], HoldForm[Equal[l_, l_]]],
        KeyExistsQ[busy, k], True,
        True, busy[k] = True; AnyTrue[deps[k], onGoal]];
    NoneTrue[Values[rows],
        Function[r, With[{p = Lookup[r, "Proof", <||>]},
            AnyTrue[DeleteMissing[{Lookup[p, "Construct", Missing[]],
                Lookup[p, "MatchingConstruct", Missing[]]}], onGoal]]]],
    (* the memo onGoal reaches deps, which would keep both and the dataset
       alive after the Module returns (see buildCplDataset) *)
    Clear[onGoal, deps]
]]

(* The encoder skolemizes a universal goal by stripping its Pattern
   wrappers, so the goal's constants are the user's own symbols.  A goal
   that reuses the axioms' variable names then holds one symbol both as a
   constant label and as a variable: ImpliesShefferAxioms' c is label 6
   and the WolframAxioms axiom's variable c.  The proof lift decodes each
   such constant to a symbol of its own, the formal letter
   FindEquationalProof writes for a goal symbol, so no lemma row reads a
   constant as a variable.  <|label -> symbol|>, empty when no name is
   shared. *)
atpSkolemSymbols[enc_Association] := Block[{st = enc["State"], vars, held},
    vars = Values[Lookup[st, "varObj", <||>]];
    held = Join[vars, Values[Lookup[st, "symObj", <||>]]];
    Association @ KeyValueMap[
        If[ MemberQ[vars, #2], #1 -> atpGoalSymbol[#2, held], Nothing] &,
        Lookup[st, "symObj", <||>]]]

atpGoalSymbol[Hold[s_Symbol], held_List] := With[{name = SymbolName[Unevaluated[s]]},
    With[{formal = Which[
            StringMatchQ[name, RegularExpression["[a-z]"]], ToExpression["\\[Formal" <> ToUpperCase[name] <> "]"],
            StringMatchQ[name, RegularExpression["[A-Z]"]], ToExpression["\\[FormalCapital" <> name <> "]"],
            True, None]},
        If[ formal =!= None && ! MemberQ[held, Hold[formal]],
            formal,
            Symbol["WolframInstitute`THVMLink`ATP`Private`" <> name <> "Goal"]]]]

(* Decode a raw packed ATP Term back to a WL expression.  CTR ->
   head[children...] (arity 0 -> bare symbol); FVR -> the bound
   variable's bare symbol.  labelToName / idToName invert the
   encoder state's `sym` / `var` maps; $atpSymObj / $atpVarObj carry the
   held originals when available. *)
decodeAtpTerm[raw_Integer, labelToName_, idToName_] := Block[{tag = $termTagFn[raw]},
    Which[
        tag === $AtpTagFVR,
            With[{id = $termExtFn[raw]},
                If[ KeyExistsQ[$atpVarObj, id],
                    ReleaseHold @ $atpVarObj[id],
                    Symbol @ Lookup[idToName, id, "x" <> ToString[id]]]],
        tag === $AtpTagCTR,
            Block[{label = $termExtFn[raw], loc = $termValFn[raw], hdr, arity, head},
                hdr = $heapReadFn[loc];
                If[ $termTagFn[hdr] =!= $AtpTagNUM,
                    (* The arity header must be a NUM cell (mirrors the C
                       side's term_ctr_n guard, term/new_ctr.c).  Anything
                       else is a corrupted or GC-forwarded cell (tag 0x7E
                       stub); reading its val as an arity yields ~2^27 and
                       the child Table kills the kernel.  Degrade to
                       Missing like any undecodable term. *)
                    Missing["UndecodableTerm", {tag, $termTagFn[hdr]}],
                    arity = $termValFn[hdr];
                    head = atpHeadFor[label, Lookup[labelToName, label, "C" <> ToString[label]]];
                    If[ arity === 0,
                        head,
                        head @@ Table[decodeAtpTerm[$heapReadFn[loc + k], labelToName, idToName], {k, arity}]
                    ]
                ]
            ],
        True, Missing["UndecodableTerm", tag]
    ]
]

(* Decode one variable-width steps block starting at cursor `c0`
   (1-based, points one BEFORE the first int of the block).  Reads
   `n` step records; returns {records, cursorAfter}.  Each step is
   side, rule, fwd, pos_len, pos[0..pos_len), before, after. *)
decodeStepsBlock[raw_, c0_, n_, labelToName_, idToName_] := Block[{cur = c0, recs},
    recs = Table[
        Block[{side, ruleIx, fwd, posLen, posPath, beforeRaw, afterRaw},
            side = raw[[cur + 1]];
            ruleIx = raw[[cur + 2]];
            fwd = raw[[cur + 3]];
            posLen = raw[[cur + 4]];
            posPath = If[posLen === 0, {}, raw[[cur + 5 ;; cur + 4 + posLen]]];
            beforeRaw = raw[[cur + 5 + posLen]];
            afterRaw = raw[[cur + 6 + posLen]];
            cur = cur + 6 + posLen;
            <|
                "Side" -> side,
                "RuleC" -> ruleIx,
                (* C engine's proof_extract records 1 for an lhs->rhs
                   rewrite, 0 for an unorientable equation fired
                   rhs->lhs by ordered rewriting.  The goal chain emit
                   reads this to flip the SubstitutionLemma's
                   Orientation when a step used the rule reversed. *)
                "Fwd" -> fwd,
                (* C child indices are 0-based; WL part positions
                   are 1-based. *)
                "PosPath" -> (posPath + 1),
                "Before" -> decodeAtpTerm[beforeRaw, labelToName, idToName],
                "After" -> decodeAtpTerm[afterRaw, labelToName, idToName]
            |>
        ],
        {n}
    ];
    {recs, cur}
]

(* Method "Precedence" / "SkolemHighest": resolve a precedence spec to
   the label-indexed Int64 array thvm_wl_atp_run_proof's args[17]
   expects.  prec[label] is the LPO/KBO precedence rank of that label
   (higher = greater; mirrors Waldmeister's `p > q > nand` ORDERING).
   None -> an empty array (the C side leaves identity / auto-precedence
   in place, so the engine is byte-identical unless precedence is set).

   The spec is one of:
     None
         inactive (empty array).
     {sym1, sym2, ...}  (Strings or Symbols, highest-to-lowest)
         sym1 gets the largest rank, the last the smallest; any symbol
         the goal/axioms use but the list omits keeps rank 0 (lowest).
     "SkolemHighest"
         the structural rule WM's `p > q > nand` precedence encodes:
         rank every ground (0-arity) constant the goal skolemized into
         ABOVE every other symbol (the operators).  Among the skolem
         constants, order is by label (stable, matches encode order). *)
atpSymName[s_String] := s
atpSymName[s_Symbol] := SymbolName[Unevaluated[s]]
SetAttributes[atpSymName, HoldFirst];
atpSymName[s_] := ToString[s]

(* The 0-arity (ground constant) symbol names occurring in a held
   conjecture pair -- these are the goal's skolem constants. *)
atpGroundConstNames[enc_] := Block[{names},
    names = Cases[
        Hold @@ {enc["ConjPair"]},
        s_Symbol /; AtomQ[Unevaluated[s]] :> SymbolName[Unevaluated[s]],
        {0, Infinity}, Heads -> False];
    DeleteDuplicates[names]
]

(* The result is a plain Int64 List the FFI reads label-indexed
   (element i = precedence rank of label i; element 0 is the unused
   label-0 placeholder).  An empty List leaves the C default in place. *)
atpPrecedenceArray[None, enc_] := {}
atpPrecedenceArray[order_List, enc_] := Block[{sym = enc["State"]["sym"], maxLab = enc["MaxLab"], names, ranks, arr},
    names = atpSymName /@ order;
    (* Highest-to-lowest: first name gets the largest rank.  Unlisted
       symbols stay 0. *)
    ranks = AssociationThread[names -> Range[Length[names], 1, -1]];
    arr = ConstantArray[0, maxLab + 1];
    KeyValueMap[
        {nm, lab} |-> If[KeyExistsQ[ranks, nm] && lab >= 1 && lab <= maxLab, arr[[lab + 1]] = ranks[nm]],
        sym];
    arr
]
atpPrecedenceArray["SkolemHighest", enc_] := Block[{sym = enc["State"]["sym"], maxLab = enc["MaxLab"], skNames, arr, nNonSk, skRankOf, reservedNames = {"cAtp1", "cAtp2"}},
    (* Skolem constants get strict order above every operator, matching
       Waldmeister's `p > q > r > nand` ORDERING block: first-occurring
       skolem name (k of them) ranks highest, second next, etc.  Equal-
       ranking the skolems leaves LPO with several incomparable ground
       constants which prevents many Sheffer-style orientation choices;
       the strict order is what real WM's andassoc.pr uses.
       The engine-reserved constants cAtp1 / cAtp2 (used by the FVI rule
       emission in `thvm_atp_orient_and_add`) get rank 0 = LOWEST so a
       grounded equation `lhs > cAtp1` actually orients KBO_GT (mirrors
       Waldmeister's `SO_minimaleKonstante` at the bottom of the
       precedence chain). *)
    skNames = atpGroundConstNames[enc];
    arr = ConstantArray[0, maxLab + 1];
    nNonSk = Count[Keys[sym], nm_ /; ! MemberQ[skNames, nm] && ! MemberQ[reservedNames, nm]];
    skRankOf = AssociationThread[skNames, Range[nNonSk + Length[skNames], nNonSk + 1, -1]];
    Block[{nonSkRank = 0},
        KeyValueMap[
            {nm, lab} |-> If[ lab >= 1 && lab <= maxLab,
                arr[[lab + 1]] = Which[
                    MemberQ[reservedNames, nm], 0,
                    MemberQ[skNames, nm], skRankOf[nm],
                    True, nonSkRank = nonSkRank + 1; nonSkRank]],
            sym]];
    arr
]
atpPrecedenceArray[_, enc_] := {}

(* Method "SymbolWeights" -> {sym -> w, ...}: an explicit per-symbol
   KBO weight map.  Returns a label-indexed Int64 list (element i = the
   weight to assign to label i; -1 = leave at default 1, since 0 is a
   real KBO weight).  An empty list
   short-circuits to the engine default (uniform 1).  Waldmeister
   SymbolGewichte port (CLAS/SymbolGewichte.c::SG_SymbGewichteEintragen,
   -w DEF=2:VAR=5:f=5:g=0). *)
atpSymbolWeightsArray[None, enc_] := {}
atpSymbolWeightsArray[map_Association, enc_] := Block[{sym = enc["State"]["sym"], maxLab = enc["MaxLab"], arr, nameMap = KeyMap[atpSymName, map]},
    arr = ConstantArray[-1, maxLab + 1];
    KeyValueMap[
        {nm, lab} |-> If[KeyExistsQ[nameMap, nm] && lab >= 1 && lab <= maxLab, arr[[lab + 1]] = nameMap[nm]],
        sym];
    arr
]
atpSymbolWeightsArray[rules_List, enc_] := atpSymbolWeightsArray[Association[rules], enc]
atpSymbolWeightsArray[_, enc_] := {}

(* Run the C ATP completion engine + proof extraction.  The C glue
   ships two derivations: the completion-saturated MAIN state's full
   trace DAG, and a no-completion EXT state whose chain (when it
   exists) is over the input axioms directly.  Returns an
   Association
     <|"Status", "ExtSteps", "MainSteps", "MainRules", "RTrace",
       "Trace"|>
   where ExtSteps is the axiom-cited chain (preferred by the simple
   path) and the Main* fields carry the completion DAG for the
   critical-pair lemma path.  ExtSteps / MainSteps are $Failed when
   the corresponding extraction produced nothing. *)
(* All Method-knob arguments are passed positionally by atpProveBundle
   via `Sequence @@ atpMethodCfg`, which always supplies the full set of
   values, so the pattern uses no default-bearing Optional patterns: that
   keeps it under WL's 13-optional threshold and avoids the Pattern::patm
   message. *)
cEngineProof[enc_, maxSteps_, wallSeconds_,
    cpWeight_, ordering_, autoPrec_, useMnf_,
    maxCpWeight_, goalInterleave_, groundJoin_,
    selRatio_, autoMaxWeight_, rhsInterreduce_, unfailingCP_,
    cpSetInterreduce_, connectedness_, precedenceSpec_,
    recordNorm_, useLRS_, useSOS_,
    useFwdSub_, useBwdSub_, useBwdDemod_, symbolWeightsSpec_,
    varWeight_, randomRatio_, randomSeed_, kwsMode_,
    lazyNormalize_, coopWeight_, coopRatio_, useFvi_,
    useImplicitCp_, useWmDemote_, useOrphanMurder_, usePopSubsume_,
    useESetSubsume_, useBwdGroundJoin_, useQueueSubsume_,
    useWmEmissionOrder_, useWmIntakeOrder_, useWmMixmostNf_,
    useEinsstern_, useNoOverlapBelowSkolem_, useReclassify_,
    useReversedCompletion_, useSueManagement_,
    useCriticalGoalInterreduce_, useCriticalGoalWeight_,
    useBackwardGoalArgue_, useCpWmSide_, useWmFlatSubsume_,
    useWmCommSubsume_, useWmFormationFifo_,
    useWmEsetDistdir_, useTracePack_, useForceCombinatorOrient_,
    useSimplerJoin_, useEncompassDemod_, useGoalNarrow_,
    cpSetIrBudget_, usePopRulesOnly_, useGjDeleteRule_,
    useFullInterreduce_] := Block[{
    raw, status, nRules, nTrace, nSteps, nCps, extNRules, extNSteps,
    mnfNSteps, cur, labelToName, idToName, mainSteps, extSteps,
    mnfSteps, mainRules, goalNfs, ruleKinds, rTrace, traceEntries, traceOffsets, precArray, symbolWeightsArr,
    flattenLabels,
    (* restore the caller's held originals during this build's decoding *)
    $atpSymObj = Lookup[enc["State"], "symObj", <||>],
    $atpVarObj = Lookup[enc["State"], "varObj", <||>]
},
    precArray = atpPrecedenceArray[precedenceSpec, enc];
    symbolWeightsArr = atpSymbolWeightsArray[symbolWeightsSpec, enc];
    (* "FlattenGoal" fresh-constant labels (inner-first) for the C
       bridge's minimal precedence band (args[65]); the problem
       transform (atpFlattenGoalTransform) stamps them on the enc.
       Empty = inert. *)
    flattenLabels = Replace[Lookup[enc, "FlattenFreshLabels", {}],
        Except[{___Integer}] -> {}];
    {$atpSplitT, raw} = AbsoluteTiming @ $atpRunProofFn[enc["Packed"], maxSteps, enc["MaxLab"],
        N[wallSeconds], cpWeight, ordering, autoPrec, useMnf, maxCpWeight,
        goalInterleave, groundJoin, selRatio, autoMaxWeight, rhsInterreduce,
        unfailingCP, cpSetInterreduce, connectedness, precArray,
        recordNorm, useLRS, useSOS, useFwdSub, useBwdSub, useBwdDemod,
        symbolWeightsArr, varWeight, randomRatio, randomSeed, kwsMode,
        lazyNormalize, coopWeight, coopRatio, useFvi, useImplicitCp,
        useWmDemote, useOrphanMurder, usePopSubsume, useESetSubsume,
        useBwdGroundJoin, useQueueSubsume, useWmEmissionOrder,
        useWmIntakeOrder, useWmMixmostNf, useEinsstern,
        useNoOverlapBelowSkolem, useReclassify, useReversedCompletion,
        useSueManagement, useCriticalGoalInterreduce,
        useCriticalGoalWeight, useBackwardGoalArgue, useCpWmSide,
        useWmFlatSubsume, useWmCommSubsume, useWmFormationFifo,
        useWmEsetDistdir, useTracePack, useForceCombinatorOrient,
        useSimplerJoin, useEncompassDemod, useGoalNarrow,
        cpSetIrBudget, usePopRulesOnly, useGjDeleteRule,
        useFullInterreduce, flattenLabels];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[split] C solve + trace-gen = ", $atpSplitT,
              " s  (WL reconstruction = total wall - this)"]];
    (* C engine returns LibraryFunctionError on memory-guard abort
       (THVM_ATP_RSS_ABORT_MB / THVM_ATP_HEAP_ABORT_FRAC) or other
       hard-stop conditions.  Bail BEFORE the structural part extraction
       so an aborted run returns a clean Failure association instead of
       crashing the kernel via Part[][[k]] on a Failure expression. *)
    If[MatchQ[raw, _LibraryFunctionError], Return[<|"Status" -> "Aborted", "Reason" -> raw|>]];
    {$decT, raw} = AbsoluteTiming[Normal @ raw];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] normal-raw = ", ToString[$decT, InputForm], " s"]];
    status = raw[[1]];
    nRules = raw[[2]]; nTrace = raw[[3]]; nSteps = raw[[5]]; nCps = raw[[4]];
    extNRules = raw[[6]]; extNSteps = raw[[7]]; mnfNSteps = raw[[8]];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] header: status=", status, " nRules=", nRules,
            " nTrace=", nTrace, " nSteps=", nSteps, " extNRules=",
            extNRules, " extNSteps=", extNSteps, " mnfNSteps=", mnfNSteps,
            " rawLen=", Length[raw]]];
    labelToName = Association[Reverse /@ Normal[enc["State"]["sym"]]];
    idToName = Association[Reverse /@ Normal[enc["State"]["var"]]];
    (* The C runner emits the full output (MAIN rules + trace + steps,
       EXT/MNF blocks) for ANY terminal status, so completion mode
       (TIMEOUT / QUEUE_EMPTY -- there is no goal to PROVE) still decodes
       the derived rule set as "MainRules".  Only the goal-chain EXT /
       MNF steps are meaningless without a PROVED goal, so they are left
       $Failed below for the non-PROVED case. *)
    (* MAIN rules block: 2*nRules packed Terms. *)
    cur = 8;
    {$decT, mainRules} = AbsoluteTiming @ Table[
        Block[{l = raw[[cur + 1]], r = raw[[cur + 2]]},
            cur = cur + 2;
            {decodeAtpTerm[l, labelToName, idToName], decodeAtpTerm[r, labelToName, idToName]}
        ],
        {nRules}
    ];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] main-rules decode = ", ToString[$decT, InputForm],
            " s  (nRules = ", nRules, ")"]];
    (* MAIN r_trace block: nRules ints. *)
    rTrace = raw[[cur + 1 ;; cur + nRules]];
    cur = cur + nRules;
    (* MAIN trace block: variable width reason, pa, pb, lhs, rhs,
       pos_len, pos[..].  TRACE_NORM_STEP carries two extra NUMs
       (side, fwd) after pos[] so the WL extractor can re-emit the
       SubstitutionLemma directly from the C engine's recorded chain
       instead of re-deriving the rewrite path by search. *)
    (* Lazy trace decode: a cheap single pass records each entry's start
       offset; the full per-entry Association is built on demand
       (decodeTraceEntry in buildCplDataset, memoized) only for the
       ~few-hundred proof-path entries the reconstruction reaches -- avoids
       eagerly building ~nTrace (e.g. 35k) Associations of which ~99% are
       non-proof record_norm steps. *)
    {$decT, traceOffsets} = AbsoluteTiming @ Module[{res = atpTraceOffsets[raw, nTrace, cur, $TraceNormStep]},
        cur = Last[res];      (* resume the post-trace block read *)
        Most[res]
    ];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] trace-offset-pass = ", $decT, " s  (nTrace = ", nTrace, ")"]];
    (* MAIN steps block. *)
    {$decT, {mainSteps, cur}} = AbsoluteTiming @
        decodeStepsBlock[raw, cur, nSteps, labelToName, idToName];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] main-steps decode = ", $decT, " s  (nSteps = ",
            nSteps, ")"]];
    (* EXT rules block (2*extNRules) -- skipped, the simple path
       re-derives rules from the axiom list. *)
    cur = cur + 2 extNRules;
    (* EXT steps block. *)
    {$decT, {extSteps, cur}} = AbsoluteTiming @
        decodeStepsBlock[raw, cur, extNSteps, labelToName, idToName];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        (* InputForm keeps a tiny AbsoluteTiming value (a*10^-b) on ONE
           line; OutputForm renders the power stacked across two. *)
        Print["[recon] ext-steps decode = ", ToString[$decT, InputForm],
            " s  (extNSteps = ", extNSteps, ")"]];
    (* MNF steps block: the GREEN/RED front chains for a goal closed
       by the MNF bidirectional search.  Same per-step layout. *)
    {mnfSteps, cur} = decodeStepsBlock[raw, cur, mnfNSteps, labelToName, idToName];
    (* Goal normal forms block: each goal side normalized under the final
       rules, {lhs, rhs} per goal. *)
    goalNfs = If[ raw[[cur + 1]] > 0,
        Partition[decodeAtpTerm[#, labelToName, idToName] & /@
            raw[[cur + 2 ;; cur + 1 + raw[[cur + 1]]]], 2],
        {}];
    cur = cur + 1 + raw[[cur + 1]];
    (* Rule kinds block: per MainRule, 1 oriented, 0 an unorientable
       equation, -1 an empty slot. *)
    ruleKinds = raw[[cur + 1 ;; cur + nRules]];
    {$decT, $atpVarSymsTmp} = AbsoluteTiming @ Quiet[Block[{
                Global`a, Global`b, Global`c, Global`d, Global`e,
                Global`f, Global`g, Global`h, Global`i, Global`j,
                Global`k, Global`l, Global`m, Global`n, Global`o,
                Global`p, Global`q, Global`r, Global`s, Global`t,
                Global`u, Global`v, Global`w, Global`x, Global`y, Global`z,
                Global`x1, Global`x2, Global`x3, Global`x4, Global`x5,
                Global`x6, Global`x7, Global`x8, Global`x9, Global`x10,
                Global`x11, Global`x12,
                Global`y1, Global`y2, Global`y3,
                Global`z1, Global`z2, Global`z3},
            Union[
                (* Held originals (decodeAtpTerm's $atpVarObj) so the
                   verifier patterns the SAME symbols the decoded statements
                   carry; only engine-introduced ids without a capture fall
                   back to Symbol[name] in this Global` block. *)
                (If[ KeyExistsQ[$atpVarObj, #],
                    ReleaseHold @ $atpVarObj[#],
                    Symbol @ idToName[#]] &) /@ Keys[idToName],
                Cases[{mainRules, mainSteps, extSteps, mnfSteps},
                    s_Symbol /; StringMatchQ[SymbolName[s],
                        "x" ~~ DigitCharacter ..],
                    {0, Infinity}]
            ]], {General::shdw}];
    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        Print["[recon] var-syms = ", ToString[$decT, InputForm], " s"]];
    <|
        "Status" -> status,
        "ExtSteps" -> If[extNSteps === 0, {}, extSteps],
        "MainSteps" -> If[nSteps === 0, {}, mainSteps],
        "MnfSteps" -> If[mnfNSteps === 0, {}, mnfSteps],
        "MainRules" -> mainRules,
        "GoalNormalForms" -> goalNfs,
        "RuleKinds" -> ruleKinds,
        "RTrace" -> rTrace,
        "TraceRaw" -> raw, "TraceOffsets" -> traceOffsets, "NTrace" -> nTrace,
        "NCps" -> nCps,
        "RecordNorm" -> recordNorm,
        "L2N" -> labelToName, "I2N" -> idToName,
        (* every variable symbol the decode produced: the named
           encoder vars plus any "x<id>" fallbacks for FVR ids
           completion introduced past the original signature.  Both
           the dataset builder and the ProofObject "Variables" list
           need the complete set, or the verifier reads a stray
           completion variable as a constant.

           Block-localize the common short alphabet names around the
           Symbol[name] construction: Symbol["c"] returns the symbol
           Global`c, and any List that contains it eagerly evaluates --
           so a caller with `Do[..., {c, ...}]` would otherwise see the
           Do iter's value land in "VarSyms" instead of the bare symbol.
           CanonicalizePatterns escapes axiom-side names upstream
           (atpFreshGlobalSymbol -> c$Atp1), but the encoder's idToName
           still carries the original short labels, so a Block here is
           the right boundary.  (Computed above so the TIME_SPLIT
           [recon] var-syms mark brackets it.) *)
        "VarSyms" -> $atpVarSymsTmp
    |>
]

(* Identify which buildRuleList entry reproduces one rewrite step:
   rewriting `before` at `relPos` with the entry's Rule must yield
   `after`.  Returns the 1-based ruleList index, or Missing[] for a
   step that used a derived (completion) rule no axiom reproduces. *)
identifyRule[before_, relPos_, after_, ruleList_] := Block[{idx},
    idx = FirstPosition[ruleList,
        re_ /; Quiet[ReplaceAt[before, re["Rule"], relPos]] === after,
        Missing[], {1}, Heads -> False];
    If[MissingQ[idx], Missing[], First[idx] ]
]

identifyRule[before_, pos_, after_, rules_, Automatic] :=
    identifyRule[before, pos, after, rules]

identifyRule[before_, pos_, after_, rules_, indices_List] := Module[{i},
    i = identifyRule[before, pos, after, rules[[indices]]];
    If[MissingQ[i], i, indices[[i]]]
]

(* Turn the C engine's decoded step list into assembleDataset's
   `chain` shape: reconstruct the running Inactive[Equal][L, R],
   the absolute rewrite position, and the citing rule.  Returns
   $Failed if any step used a rule no axiom reproduces (a
   completion-derived rule -- not expressible in the axiom-citing
   dataset; that proof needs the critical-pair lemma DAG). *)
buildCEngineChain[steps_, conjPair_, ruleList_] := Catch[
    Block[{lhs, rhs, chain = {}},
        {lhs, rhs} = conjPair;
        Do[
            Block[{s = step["Side"], relPos = step["PosPath"], before = step["Before"], after = step["After"], ruleIx, newL, newR},
                ruleIx = identifyRule[before, relPos, after, ruleList,
                    Lookup[step, "RuleIndices", Automatic]];
                If[ MissingQ[ruleIx],
                    atpDbgFail["buildCEngineChain.identifyRule"]; Throw[$Failed]];
                If[ s === 0,
                    newL = after; newR = rhs,
                    newL = lhs; newR = after
                ];
                AppendTo[chain, <|
                    "NewExpr" -> Inactive[Equal][newL, newR],
                    "Position" -> Prepend[relPos, s + 1],
                    "RuleIdx" -> ruleIx,
                    "Rule" -> ruleList[[ruleIx]]["Rule"]
                |>];
                lhs = newL; rhs = newR;
            ],
            {step, steps}
        ];
        chain
    ]
]

(* Split a flat multi-goal steps block into one chain per conjunct.
   The C bridge tags each step's Side as 2*g + side (goal-major
   order, atp_extract_goal_chains in thvmlink_atp.c), so goal g's
   steps are the Quotient[Side, 2] == g slice with Side reduced back
   to the 0/1 lhs/rhs encoding.  An empty slice is legitimate only
   for a reflexive conjunct -- a non-reflexive conjunct with no steps
   means its chain was not single-NF extractable (an MNF-only join),
   so the whole extraction fails and the caller degrades to the
   completion-lemma dataset.  Returns the list of per-goal chains, or
   $Failed. *)
buildCEngineChains[steps_, conjPairs_, ruleList_] := Catch[
    Table[
        Block[{gSteps, chain},
            gSteps = Select[steps, Quotient[#["Side"], 2] === g - 1 &];
            gSteps = Append[#, "Side" -> Mod[#["Side"], 2]] & /@ gSteps;
            If[ gSteps === {} && conjPairs[[g, 1]] =!= conjPairs[[g, 2]],
                atpDbgFail["buildCEngineChains.unjoined-goal"];
                Throw[$Failed]];
            chain = buildCEngineChain[gSteps, conjPairs[[g]], ruleList];
            If[chain === $Failed, Throw[$Failed]];
            chain
        ],
        {g, Length[conjPairs]}
    ]
]

(* === critical-pair lemma DAG ====================================== *)

(* Trace-entry reasons (src/thvm.h): an input / re-queued equation,
   a CP oriented into a rule, a critical pair, an interreduce
   re-queue carrying the dropped rule's lineage. *)
$TraceAxiom = 1
$TraceOrient = 2
$TraceCp = 3
$TraceSimplify = 4
$TraceNormStep = 5
(* TRACE_FVI: a Waldmeister `RechtsUnfreiErzeugen` (FVI) sibling rule
   pushed alongside an unorientable KBO_UN equation; the rule grounds
   every free variable on one side that does not appear on the other
   against `s->min_const` (the precedence-minimum reserved label).  See
   `atp_emit_fvi_pair` in src/atp/_.c.  Same `(lhs, rhs)` cell layout
   as TRACE_ORIENT; the lifter walks the parent KBO_UN equation's
   chain to recover provenance. *)
$TraceFvi = 6
$AtpTraceNone = 4294967295

(* Compiled trace offset pass.  The C trace is a flat, variable-width
   block (6 ints + posLen, plus 2 more for a NORM_STEP) per entry, so
   the per-entry start offsets are inherently sequential -- each width
   depends on its own posLen/reason.  This tight accumulate loop runs
   ~10x faster compiled to the WVM than the interpreted Table it
   replaces (e.g. ~42ms -> ~4ms on a 35876-entry Meredith trace), the
   last WL-interpreter cost in the proof reconstruction.  Returns nt+1
   ints: the nt entry start offsets followed by the final cursor (so
   the caller resumes the post-trace block read).  Falls back to the
   interpreted evaluator transparently if raw is not a packed int
   array, so correctness never depends on the compile succeeding. *)
atpTraceOffsets := atpTraceOffsets = Compile[
    {{raw, _Integer, 1}, {nt, _Integer}, {startCur, _Integer}, {nsReason, _Integer}},
    Module[{cur = startCur, offs = Table[0, {nt + 1}], reason = 0, posLen = 0},
        Do[
            offs[[i]] = cur;
            reason = raw[[cur + 1]];
            posLen = raw[[cur + 6]];
            cur = cur + 6 + posLen + If[reason == nsReason, 2, 0 ];
        , {i, nt}];
        offs[[nt + 1]] = cur;
        offs
    ],
    RuntimeOptions -> "Speed"
];

(* Assemble a verifier-shaped ProofObject dataset for a
   completion-derived proof, walking the MAIN-state trace DAG the C
   glue ships (cEngineProof's MainSteps / MainRules / RTrace /
   Trace fields).

   The trace DAG is fully connected: TRACE_SIMPLIFY keeps every
   re-queued rule parented on the rule it descended from, so a
   closing rule traces back through CP / ORIENT / SIMPLIFY nodes to
   the single input axiom.

   Each trace reason maps to one dataset entry:
     - TRACE_AXIOM   -> an "Axiom" entry.
     - TRACE_CP      -> a "CriticalPairLemma" entry: Construct /
                        MatchingConstruct are the two parent rules'
                        dataset keys, Position is the recorded
                        superposition path, Subpattern is the
                        Construct rule's lhs at that position,
                        Statement is the raw CP.
     - TRACE_ORIENT / TRACE_SIMPLIFY -> the parent equation
                        normalized to the rule: a "SubstitutionLemma"
                        chain, each step's rewrite re-derived by
                        replaying the rule set (the trace does not
                        store the normalization steps themselves).
     - the goal chain (MainSteps) -> "SubstitutionLemma" / final
                        "Conclusion" entries.
   Each Construct / MatchingConstruct / Input cites another entry's
   key; thvm rules map to keys via RTrace.  Variable-bearing rules
   need their FVRs rendered as Pattern[v, Blank[]] on rule lhs's. *)

(* True iff `v` is a completion variable: a named rule variable (member
   of varSyms), an "x<id>" symbol decodeAtpTerm minted for a fresh FVR,
   or a "cplU<n>" symbol cplFreshen introduced when re-deriving a CP's
   superposition.  The single variable predicate every cpl-* helper
   shares so canonicalization, unification, and patternization agree on
   what is a variable. *)
cplVarQ[v_, varSyms_] := MatchQ[v, _Symbol] && (MemberQ[varSyms, v] || atpXVarQ[v] || StringMatchQ[SymbolName[v], "cplU" ~~ DigitCharacter ..])

(* Rename the first-order variables (members of varSyms) of `expr`
   to canonical names in first-occurrence order, so two alpha-
   equivalent terms compare equal under SameQ.  Trace entries decode
   FVRs to per-entry symbol names, so equations from different rules
   are alpha-variants that must be compared up to renaming.
   Memoized: a large completion trace (Meredith ~28k) calls cplEqSetQ
   thousands of times on the same equation shapes; the unmemoized
   Cases scan plus ReplaceAll per call was the dominant cost.  The memo
   lives for one buildCplDataset, which blocks $cplCanonMemo: its keys
   are that run's terms, and a memo kept for the session grew with every
   proof. *)
$cplCanonMemo = <||>;
cplCanonVars[expr_, varSyms_] := With[{key = {expr, varSyms}},
    If[ KeyExistsQ[$cplCanonMemo, key],
        $cplCanonMemo[key],
        $cplCanonMemo[key] = Block[{occ},
            occ = DeleteDuplicates @ Cases[expr, v_Symbol /; cplVarQ[v, varSyms], {0, Infinity}, Heads -> True];
            expr /. MapThread[Rule, {occ, Table[Symbol["WolframInstitute`THVMLink`ATP`Private`cplV" <> ToString[i]], {i, Length[occ]}]}]
        ]
    ]
]

(* True iff the two equation lists are equal up to a side swap and
   variable renaming. *)
cplEqSetQ[a_List, b_List, varSyms_] := With[{ca = cplCanonVars[a, varSyms]},
    ca === cplCanonVars[b, varSyms] || ca === cplCanonVars[Reverse[b], varSyms]
]

(* The set of first-order variables (members of varSyms) occurring in
   `expr`.  Used to gate reverse-direction rewriting on whether the
   rule's lhs vars are a subset of its rhs vars -- the same
   atp_vars_contained guard ordered rewriting uses in the C engine. *)
cplVarsIn[expr_, varSyms_] := DeleteDuplicates @ Cases[expr, v_Symbol /; cplVarQ[v, varSyms], {0, Infinity}, Heads -> True]

(* True iff overlapping ParentB's rule `ruleBEq` onto ParentA's rule
   `ruleAEq` at superposition position `pos` is DEGENERATE for the WL
   verifier: ParentB's rule actually MATCHES the subterm of ParentA's
   lhs at `pos` (so the verifier's unification fires there) yet
   rewriting it is a NO-OP -- the subterm is invariant under ParentB's
   permutation (e.g. commutativity x.y -> y.x applied to a square b.b
   yields b.b unchanged).  A matching no-op is exactly the case where
   the verifier's unification of ParentB into ParentA forces two
   distinct ParentB variables together, collapsing ParentB's
   instantiated Statement to a trivial t == t, which the verifier
   auto-evaluates to True and then crashes folding the next step over
   (MapAt[..., True]).  Such an overlap is really a single ParentB
   rewrite of ParentA's equation, so it is bridged with emitNorm
   instead.  When ParentB does NOT match the subterm the recorded
   superposition unifies elsewhere -- an ordinary CP the verifier
   reconstructs fine -- so it keeps its CriticalPairLemma entry and
   proofs that never hit a permutative self-overlap are untouched. *)
cplDegenerateOverlapQ[ruleAEq_List, ruleBEq_List, pos_, varSyms_] :=
    Block[{sub, rl, res},
        sub = Quiet @ Extract[ruleAEq[[1]], pos];
        If[MatchQ[sub, _Extract] || MissingQ[sub], Return[False]];
        rl = cplAsRule[ruleBEq, varSyms];
        MatchQ[sub, First[rl]] && (res = Quiet @ Replace[sub, rl]; res === sub)
    ]

(* Rewrite each first-order variable occurrence (members of
   varSyms) in `term` as Pattern[v, Blank[]].  The var -> var_ rules
   are built with MapThread so no Pattern lands on a RuleDelayed
   rhs.  The verifier computes a step's expected result from the
   cited rules' patterned lhs's, so every dataset Statement that
   carries variables must be patternized to match. *)
atpXVarQ[s_Symbol] := StringMatchQ[SymbolName[s], "x" ~~ DigitCharacter ..]
atpXVarQ[_] := False

(* Patternize the completion variables in `term`: the named vars in
   varSyms plus any "x<id>" symbol decodeAtpTerm minted for a fresh
   FVR completion introduced past the signature.  Recognizing the
   x-pattern here means varSyms need only carry the named vars, so the
   trace need not be eagerly scanned for completion vars.

   The replacement is a list of concrete `sym -> sym_` Rules (one per
   occurring variable), NOT a single `(v_Symbol /; ...) :> Pattern[v, _]`
   rule.  The conditional form re-binds `v` as a Pattern on a RuleDelayed
   rhs, which the kernel flags with RuleDelayed::rhs; building the rules per
   concrete symbol keeps every Pattern off a rule rhs and is silent. *)
cplPatternize[term_, varSyms_] := Module[{vars},
    vars = DeleteDuplicates @ Cases[term, v_Symbol /; (MemberQ[varSyms, v] || atpXVarQ[v]), {0, Infinity}];
    term /. (Rule[#, Pattern[#, Blank[]]] & /@ vars)]

(* A completion rule {lhs, rhs} as a WL rewrite rule, with the lhs
   variables patternized so the rule actually fires. *)
cplAsRule[eq_List, varSyms_] := cplPatternize[eq[[1]], varSyms] -> eq[[2]]

(* Compare an entry's Statement equation to a rule's {lhs, rhs}
   (up to variable renaming): +1 when they agree, -1 when reversed.
   This is the Orientation the verifier needs to read a cited
   entry's Statement as the rule the step actually applied. *)
cplOrient[entryEq_, ruleEq_, varSyms_] := With[{ce = cplCanonVars[entryEq, varSyms]},
    Which[
        ce === cplCanonVars[ruleEq, varSyms], 1,
        ce === cplCanonVars[Reverse[ruleEq], varSyms], -1,
        True, atpDbgFail["cplOrient.no-match"]; Throw[$Failed]
    ]
]

(* Rename every variable of `expr` (members of varSyms / x-FVR vars) to a
   batch of fresh "cplU<n>" symbols, so two rules superposed together do
   not share variable names.  Returns {renamedExpr, freshVars}. *)
cplFreshen[expr_, varSyms_] := Block[{occ, ren},
    occ = cplVarsIn[expr, varSyms];
    ren = AssociationThread[occ, Table[Unique["WolframInstitute`THVMLink`ATP`Private`cplU", {Temporary}], {Length[occ]}]];
    {expr /. ren, Values[ren]}
]

(* Robinson syntactic unification over the head/argument tree.  `vars`
   is the set of unifiable variable symbols; every other symbol is a
   constant.  Returns an Association substitution, or $Failed when the
   two terms do not unify.  Used to reconstruct a CriticalPairLemma's
   superposition the way WL's verifier does: unify the matching rule's
   lhs into the construct rule's lhs at the recorded position. *)
cplUnify[s_, t_, vars_] := cplUnifyLoop[{{s, t}}, <||>, vars]
cplUnifyLoop[$Failed, _, _] := $Failed
cplUnifyLoop[{}, sub_, _] := sub
cplUnifyLoop[lst_List, sub_, vars_] := Block[{s, t, ss, tt, rest},
    {s, t} = First[lst];
    rest = Rest[lst];
    ss = s //. Normal[sub];
    tt = t //. Normal[sub];
    Which[
        ss === tt, cplUnifyLoop[rest, sub, vars],
        cplVarQ[ss, vars], If[! FreeQ[tt, ss], $Failed, cplUnifyLoop[rest, Append[sub, ss -> tt], vars]],
        cplVarQ[tt, vars], If[! FreeQ[ss, tt], $Failed, cplUnifyLoop[rest, Append[sub, tt -> ss], vars]],
        AtomQ[ss] || AtomQ[tt], $Failed,
        Head[ss] =!= Head[tt] || Length[ss] =!= Length[tt], $Failed,
        True, cplUnifyLoop[Join[Thread[{List @@ ss, List @@ tt}], rest], sub, vars]
    ]
]

(* Reconstruct the equation WL's verifier computes for a CriticalPairLemma
   whose Construct rule is `cEq` ({lhs, rhs}), MatchingConstruct rule is
   `mEq` ({lhs, rhs}), and superposition position is `pos`.  Convention
   (reverse-engineered from FindEquationalProof output): the PEAK is the
   Construct rule's lhs; the subterm at `pos` is unified with the Matching
   rule's lhs; the CP's LHS is the Construct rule's rhs and its RHS is the
   peak with the subterm at `pos` rewritten to the Matching rule's rhs,
   both under the unifier.  Returns {lhs, rhs}, or $Failed when the
   geometry does not unify (a wrong face / truncated position). *)
cplReconCp[cEq_, mEq_, pos_, varSyms_] := Block[{cf, cv, mf, mv, peak, subt, sub},
    {cf, cv} = cplFreshen[cEq, varSyms];
    {mf, mv} = cplFreshen[mEq, varSyms];
    peak = cf[[1]];
    subt = If[pos === {}, peak, Quiet @ Extract[peak, pos]];
    If[MatchQ[subt, _Extract] || MissingQ[subt], Return[$Failed]];
    sub = cplUnify[subt, mf[[1]], Join[cv, mv]];
    If[sub === $Failed, Return[$Failed]];
    {
        cf[[2]] //. Normal[sub],
        (If[pos === {}, mf[[2]], ReplacePart[peak, pos -> mf[[2]]]]) //. Normal[sub]
    }
]

(* Assemble a verifier-shaped ProofObject dataset from the MAIN
   completion trace DAG.  Resolution is keyed on trace index: every
   TRACE_AXIOM becomes an Axiom entry, every TRACE_CP a Critical-
   PairLemma (Construct / MatchingConstruct = the two parent rules'
   entries, Position / Subpattern = the recorded superposition), and
   every TRACE_ORIENT / TRACE_SIMPLIFY whose rule differs from its
   parent equation a chain of SubstitutionLemma entries that replays
   the normalization.  The goal chain (MainSteps) becomes the closing
   SubstitutionLemma / Conclusion entries.  Returns $Failed if any
   lineage cannot be assembled -- callers degrade to $Failed, never
   to an unsound proof. *)
buildCplDataset[enc_, conjPair_, cRes_] := Catch[
    Block[{$RecursionLimit = 100000, $IterationLimit = 1000000,
        (* the caller's held originals for decodeAtpTerm, which reads them
           dynamically, so a Module variable would not reach it; a goal
           constant named like a variable decodes to its own symbol *)
        $atpSymObj = Join[Lookup[enc["State"], "symObj", <||>], Hold /@ atpSkolemSymbols[enc]],
        $atpVarObj = Lookup[enc["State"], "varObj", <||>],
        $cplCanonMemo = <||>},
    Module[{
        goalRules, goalTerm, goalSteps,
        trace, traceRaw, traceOffsets, decodeTraceEntry, traceReasons,
        orientFviIdx, deathOf, mainRules = cRes["MainRules"],
        rTrace = cRes["RTrace"],
        (* Goal chain: the MNF front chain when the goal was closed by
           the bidirectional MNF search (GREEN side-0 + RED side-1
           rewrites driving the conjecture to meet == meet), else the
           completion single-NF MainSteps.  Both are decodeStepsBlock
           output (same {Side, RuleC, Fwd, PosPath, Before, After}
           shape).  RuleC carries a live-rule index for a completion
           step (resolved via resolveRule -> rTrace) and a TRACE index
           for an MNF step (resolved via resolveTrace directly, see the
           chain build below); either way the cited rule -- axiom or
           completion-derived -- resolves through the trace DAG into an
           Axiom / CriticalPairLemma entry, so an MNF front-collision
           proof verifies the same way a completion proof does. *)
        (* A multi-goal run's MnfSteps belong to one conjunct (goal-tagged
           like MainSteps); the per-conjunct chain build below takes them
           for that conjunct alone. *)
        usingMnf = (Environment["THVM_ATP_PREFER_MAINSTEPS"] === $Failed) && ListQ[cRes["MnfSteps"]] && cRes["MnfSteps"] =!= {} &&
            Length[enc["ConjPairs"]] <= 1,
        mainSteps = If[(Environment["THVM_ATP_PREFER_MAINSTEPS"] === $Failed) && ListQ[cRes["MnfSteps"]] && cRes["MnfSteps"] =!= {} &&
            Length[enc["ConjPairs"]] <= 1, cRes["MnfSteps"], cRes["MainSteps"]],
        axPairs = enc["AxPairs"], varSyms, entries, traceInfo,
        inProgress, aliveRulesAt, slN, cpN, entryTi, entryTag, axiomKeyFor, rewriteOnce,
        prepareRules, runBfs, reverseBfsPath, emitNorm, resolveCp,
        resolveTrace, resolveRule, axiomEntries, canonInfo, canonKeyOf,
        cjp, nGoals, cjps, chainEntries, allEntries,
        stmt, l2n, i2n, dterm, tL, tR,
        (* THVM_ATP_TIME_SPLIT sub-phase marks: cplMark[label] prints the
           wall since the previous mark as a "[recon] cpl-<label>" line,
           attributing the buildCplDataset tile the same way the C
           bridge's [atp-phase] marks attribute the post-run tail. *)
        cplSplitQ = Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
        cplT0, cplMark, runBfsMeet, chooseCpGeometry
    }, WithCleanup[
        cplT0 = AbsoluteTime[];
        cplMark[label_] := If[ cplSplitQ,
            Print["[recon] cpl-", label, " = ", AbsoluteTime[] - cplT0, " s"];
            cplT0 = AbsoluteTime[]];
        varSyms = cRes["VarSyms"];
        (* The goal pair and the goal-chain terms were decoded with the
           user's symbols; they are ground, so every goal-constant symbol
           in them is a constant and takes its own symbol here too. *)
        goalRules = KeyValueMap[
            With[{sk = #2}, Lookup[enc["State"]["symObj"], #1] /. Hold[s_] :> (HoldPattern[s] :> sk)] &,
            atpSkolemSymbols[enc]];
        goalTerm[t_] := t /. goalRules;
        goalSteps[st_] := If[ ListQ[st],
            Join[#, <|"Before" -> goalTerm[#["Before"]], "After" -> goalTerm[#["After"]]|>] & /@ st,
            st];
        mainSteps = goalSteps[mainSteps];
        (* Lazy, memoized trace-term decode: trace entries ship raw Term
           ints (LhsRaw/RhsRaw); decodeAtpTerm walks the C heap per cell,
           so eagerly decoding all ~15k saturation entries cost seconds.
           Decode on demand -- only the few hundred entries the proof
           actually reaches (resolveTrace DAG + aliveRulesAt ORIENTs)
           get decoded, each once. *)
        l2n = cRes["L2N"]; i2n = cRes["I2N"];
        Clear[dterm];
        dterm[ri_] := dterm[ri] = decodeAtpTerm[ri, l2n, i2n];
        tL[e_] := dterm[e["LhsRaw"]];
        tR[e_] := dterm[e["RhsRaw"]];
        (* Lazy per-entry trace decode: build the 8-key Association on demand
           (memoized) from the raw block at the precomputed offset.  An UpValue
           on Part makes trace[[ti+1]] decode entry ti transparently, so the
           reconstruction's ~14 trace[[..]] sites are unchanged but only the
           proof-path entries (a few hundred of ~nTrace) are ever built. *)
        traceRaw = cRes["TraceRaw"]; traceOffsets = cRes["TraceOffsets"];
        Clear[decodeTraceEntry];
        decodeTraceEntry[k_] := decodeTraceEntry[k] = Block[{c = traceOffsets[[k]], reason, posLen, pos},
            reason = traceRaw[[c + 1]]; posLen = traceRaw[[c + 6]];
            pos = If[posLen === 0, {}, traceRaw[[c + 7 ;; c + 6 + posLen]]];
            <|
                "Reason" -> reason,
                "ParentA" -> traceRaw[[c + 2]],
                "ParentB" -> traceRaw[[c + 3]],
                "LhsRaw" -> traceRaw[[c + 4]],
                "RhsRaw" -> traceRaw[[c + 5]],
                "Pos" -> (pos + 1),
                "Side" -> If[reason === $TraceNormStep, traceRaw[[c + 6 + posLen + 1]], 0],
                "Fwd" -> If[reason === $TraceNormStep, traceRaw[[c + 6 + posLen + 2]], 1]
            |>];
        trace /: Part[trace, k_Integer] := decodeTraceEntry[k];
        (* Vectorized reason column (packed Part) + a one-pass alive-rule
           index, so aliveRulesAt[ti] is O(rules) not O(ti) and never
           forces the per-entry Association decode over the prefix.
           deathOf[r] = first SIMPLIFY trace index that retired rule r:
           parentA is gathered only at the SIMPLIFY offsets (not as a
           full nTrace column), and the first-per-rule semantics come
           from AssociationThread keeping the LAST binding of a
           duplicated key -- feed it reversed.  All packed-array ops;
           the interpreted per-entry Scan this replaces was ~40% of the
           buildCplDataset tile on a 1.98M-entry OrAssociativity trace. *)
        traceReasons = traceRaw[[traceOffsets + 1]];
        (* 0-based indices of the mask's zeros, via SparseArray: on this
           kernel Pick's FIRST above-threshold call pays a ~0.19s
           one-time initialization (measured: a fresh kernel's first
           2M-element Pick costs 0.19s, the second 0.004s, while the
           SparseArray gather is ~0.01s cold AND warm), and the bare
           TFindProof call lands that first call right here.  The
           NonzeroPositions of (1 - mask) are exactly the Pick[idx,
           mask, 0] selections, 1-based. *)
        Block[{maskZeros, simIdx, simPas},
            maskZeros = Function[mask, If[ mask === {}, {},
                Flatten[SparseArray[1 - mask]["NonzeroPositions"]] - 1]];
            orientFviIdx = maskZeros[Unitize[(traceReasons - $TraceOrient) (traceReasons - $TraceFvi)]];
            simIdx = maskZeros[Unitize[traceReasons - $TraceSimplify]];
            simPas = If[simIdx === {}, {}, traceRaw[[traceOffsets[[simIdx + 1]] + 2]]];
            deathOf = AssociationThread[Reverse[simPas], Reverse[simIdx]]];
        cplMark["cols"];
        (* the trace-decoded terms carry bare variable symbols;
           atpEncodeProblem's AxPairs / ConjPair carry Pattern[v, _]
           wrappers -- strip them so every comparison is bare-to-bare
           (cplAsRule re-patternizes when building rewrite rules). *)
        axPairs = axPairs /. Verbatim[Pattern][s_Symbol, _] :> s;
        cjp = goalTerm[conjPair /. Verbatim[Pattern][s_Symbol, _] :> s];
        entries = {};         (* lemma key -> assoc, accumulated *)
        (* per-entry chronology tag (key -> {major, minor}): the sort
           key wmSelectionOrderEntries orders the lemma block by, so
           the emitted CriticalPairLemma / SubstitutionLemma sequence
           matches Waldmeister's PCL protocol order (= FEQ's step
           order) instead of the goal-backwards discovery order the
           depth-first resolveTrace produces.  major = the trace index
           of the event; minor sequences the SubstitutionLemmas WM
           records adjacent to it: WM normalizes a fresh CP at PUSH,
           so a red whose rule PREDATES the CP gets a formation-
           adjacent PCL id -- entryTag places such an SL right after
           its parent ({parent major, parent minor + 1}); a red whose
           rule arrived later really happened at pop and keeps the pop
           chronology ({own ti, 0}). *)
        entryTi = <||>;
        entryTag[parentKey_, ownTi_, ruleTi_] := Block[{pt = entryTi[parentKey]},
            If[ ListQ[pt] && IntegerQ[ruleTi] && ruleTi < pt[[1]],
                {pt[[1]], pt[[2]] + 1},
                {ownTi, 0}]
        ];
        (* traceInfo / inProgress use DownValues on the Module-renamed
           symbols (not Associations): single-arg DownValues are hashed,
           so cache lookup stays O(1) on large traces.  A Module-renamed
           symbol's DownValues vanish when the Module exits, so the next
           buildCplDataset call starts with a clean slate. *)
        Clear[traceInfo, inProgress, canonInfo];
        slN = 0; cpN = 0;
        (* a dataset Statement: the equation in the verifier's
           HoldForm[Equal[...]] shape, variables left bare (only the
           Proof Rule fields are patternized). *)
        stmt[eq_] := toHoldEq[Inactive[Equal] @@ eq];

        (* Canonical statement key: the equation alpha-renamed to
           canonical variables, side-order-insensitive (the Sort-first
           of the two orders).  canonInfo memoizes canon key ->
           <|Key, Eq|> of the FIRST emitted CriticalPairLemma /
           SubstitutionLemma carrying that statement: completion often
           re-derives the same equation through a different CP /
           normalization lineage, and the verifier reads a citation
           purely off the cited entry's Statement (Orientation absorbs
           a side swap, its exprSub unification absorbs the renaming),
           so re-pointing every later citation at the first row is
           verifier-legal and folds the duplicate rows -- along with
           any lineage only the duplicates needed, since the dedup
           check runs BEFORE the parents are resolved. *)
        canonKeyOf[eq_] := First @ Sort[{cplCanonVars[eq, varSyms], cplCanonVars[Reverse[eq], varSyms]}];

        (* The rules alive when the rule at trace index `ti` was
           oriented: every TRACE_ORIENT born before ti, minus the
           ones interreduction dropped before ti (a TRACE_SIMPLIFY's
           ParentA names the rule it dropped).  A CP -> rule
           normalization must replay against THIS set, not the final
           rule set -- completion interreduces rules away, so the
           final set may lack a rule the normalization needed.
           Returns {{traceIdx, ruleEq}, ...}. *)
        (* Alive ORIENT/FVI rules at trace point ti, from the precomputed
           orientFviIdx + deathOf -- O(rules), no prefix scan.  Terms are
           decoded (tL/tR) only for the survivors. *)
        aliveRulesAt[ti_] := Table[
            {t, {tL[trace[[t + 1]]], tR[trace[[t + 1]]]}},
            {t, Select[orientFviIdx, # < ti && (! KeyExistsQ[deathOf, #] || deathOf[#] >= ti) &]}
        ];

        (* axiom key whose {lhs,rhs} matches eq up to a side swap *)
        axiomKeyFor[eq_] := Block[{i = FirstPosition[axPairs, p_ /; cplEqSetQ[p, eq, varSyms], Missing[], {1}, Heads -> False]},
            If[ MissingQ[i],
                atpDbgFail["axiomKeyFor.missing"]; Throw[$Failed],
                {$AxiomSym, First[i]}]
        ];

        (* one-step rewrites of equation `eq` by the alive rules
           (each {traceIdx, ruleEq}); returns {newEq, traceIdx,
           side, relPos, dir} tuples where dir is +1 for an lhs->rhs
           application of the rule and -1 for rhs->lhs.  Reverse
           directions are tried only when tryReverse is True (the
           phase-2/3 BFS).  A direction whose replacement side
           introduces variables ALSO fires as the engine's grounded
           WM free-variable instance -- every extension variable goes
           to cAtp1, the reserved minimal constant -- mirroring
           `atp_unorient_template` in the C ordered rewriter
           (Waldmeister `TP_RechteSeiteUnfrei`), so the BFS can bridge
           normalizations that stepped through a grounded instance. *)
        (* Precompute the rule data once per emitNorm call: cplAsRule
           is O(term-size), so building it here instead of per BFS node
           keeps it off the inner loop on large alive sets.  Returns a
           list of {traceIdx, fwdRules, revRules} where each slot is a
           (possibly empty) rule list. *)
        prepareRules[aliveList_] := Table[
            Block[{eqA = ar[[2]], lv, rv, fwd, rev, minC = Symbol["cAtp1"]},
                lv = cplVarsIn[eqA[[1]], varSyms];
                rv = cplVarsIn[eqA[[2]], varSyms];
                fwd = {cplAsRule[eqA, varSyms]};
                rev = If[SubsetQ[rv, lv], {cplAsRule[Reverse[eqA], varSyms]}, {}];
                If[ ! SubsetQ[lv, rv],
                    AppendTo[fwd, cplAsRule[{eqA[[1]], eqA[[2]] /. Thread[Complement[rv, lv] -> minC]}, varSyms]]];
                If[ ! SubsetQ[rv, lv],
                    AppendTo[rev, cplAsRule[{eqA[[2]], eqA[[1]] /. Thread[Complement[lv, rv] -> minC]}, varSyms]]];
                {ar[[1]], fwd, rev}],
            {ar, aliveList}
        ];

        rewriteOnce[eq_, preRules_, tryReverse_] := Block[{out = {}},
            Do[
                Block[{traceIdx = pr[[1]], fwdRules = pr[[2]], revRules = pr[[3]], sub, new},
                    Do[
                        sub = eq[[side + 1]];
                        Do[
                            Do[
                                new = Quiet @ ReplaceAt[sub, rl, pos];
                                If[ new =!= sub && FreeQ[new, ReplaceAt],
                                    AppendTo[out, {ReplacePart[eq, side + 1 -> new], traceIdx, side, pos, 1}]
                                ],
                                {pos, Position[sub, rl[[1]], {0, Infinity}, Heads -> False]}
                            ],
                            {rl, fwdRules}
                        ];
                        If[ tryReverse,
                            Do[
                                Do[
                                    new = Quiet @ ReplaceAt[sub, rl, pos];
                                    If[ new =!= sub && FreeQ[new, ReplaceAt],
                                        AppendTo[out, {ReplacePart[eq, side + 1 -> new], traceIdx, side, pos, -1}]
                                    ],
                                    {pos, Position[sub, rl[[1]], {0, Infinity}, Heads -> False]}
                                ],
                                {rl, revRules}
                            ]
                        ],
                        {side, 0, 1}
                    ]
                ],
                {pr, preRules}
            ];
            out
        ];

        (* BFS one phase: explore from `start` looking for a rewrite
           path to anything cplEqSetQ-equal to `target`.  Returns the
           hist on success, Missing[] on cap / wall exhaustion or
           queue emptiness.  Uses a CreateDataStructure["Queue"] for
           O(1) push/pop on long BFS runs.  `wallSec` bounds the
           single-BFS wall time (Infinity == no bound). *)
        runBfs[start_, target_, preRules_, tryReverse_, cap_, wallSec_ : Infinity] :=
            Block[{queue, seenA, found = Missing[], explored = 0, nbrs, t0 = AbsoluteTime[]},
                queue = CreateDataStructure["Queue"];
                queue["Push", {start, {}}];
                seenA = <|start -> True|>;
                While[ queue["Length"] > 0 && MissingQ[found] && explored < cap && (wallSec === Infinity || AbsoluteTime[] - t0 < wallSec),
                    Block[{node = queue["Pop"], eq, hist},
                        explored++;
                        {eq, hist} = node;
                        If[ cplEqSetQ[eq, target, varSyms],
                            found = hist,
                            nbrs = rewriteOnce[eq, preRules, tryReverse];
                            Do[
                                If[ ! KeyExistsQ[seenA, nb[[1]]],
                                    AssociateTo[seenA, nb[[1]] -> True];
                                    queue["Push",
                                        {nb[[1]], Append[hist, nb]}]
                                ],
                                {nb, nbrs}
                            ]
                        ]
                    ]
                ];
                found
            ];

        (* Meet-in-the-middle: two FORWARD-only BFS frontiers, one from
           `start` and one from `target`, meeting at a common
           (set-canonical) equation.  A bridge whose two endpoints both
           reduce to a shared join -- e.g. the OrAssociativity
           ti=356685 goal-side normalize, where BOTH eq sides rewrite
           toward each other -- is unreachable by any single-direction
           phase but trivial for the meet: each frontier only ever
           rewrites DOWNHILL.  The spliced result is start ->* meet
           (side-1 hist verbatim) followed by meet ->* target
           (side-2 hist flipped via reverseBfsPath, which shares rule /
           side / position and negates direction).  Keys canonicalize
           the unordered eq pair with Sort so the two frontiers meet
           regardless of side order. *)
        runBfsMeet[start_, target_, preRules_, cap_, wallSec_] :=
            Block[{ck = Function[e, Sort[e]], q1, q2, s1, s2,
                   found = Missing[], explored = 0, t0 = AbsoluteTime[]},
                q1 = CreateDataStructure["Queue"];
                q2 = CreateDataStructure["Queue"];
                q1["Push", {start, {}}]; q2["Push", {target, {}}];
                s1 = <|ck[start] -> {}|>; s2 = <|ck[target] -> {}|>;
                While[ (q1["Length"] > 0 || q2["Length"] > 0) &&
                       MissingQ[found] && explored < cap &&
                       AbsoluteTime[] - t0 < wallSec,
                    Do[
                        If[ MissingQ[found],
                            Block[{q = If[dirSide == 1, q1, q2], node, eq, hist, key, oth, nbrs},
                                If[ q["Length"] > 0,
                                    node = q["Pop"]; explored++;
                                    {eq, hist} = node;
                                    key = ck[eq];
                                    oth = If[dirSide == 1, s2, s1];
                                    If[ KeyExistsQ[oth, key],
                                        found = If[ dirSide == 1,
                                            Join[hist, reverseBfsPath[oth[key], target]],
                                            Join[oth[key], reverseBfsPath[hist, target]]],
                                        nbrs = rewriteOnce[eq, preRules, False];
                                        Do[
                                            Block[{nk = ck[nb[[1]]],
                                                   own = If[dirSide == 1, s1, s2]},
                                                If[ ! KeyExistsQ[own, nk],
                                                    If[ dirSide == 1,
                                                        AssociateTo[s1, nk -> Append[hist, nb]];
                                                        q1["Push", {nb[[1]], Append[hist, nb]}],
                                                        AssociateTo[s2, nk -> Append[hist, nb]];
                                                        q2["Push", {nb[[1]], Append[hist, nb]}]]
                                                ]],
                                            {nb, nbrs}
                                        ]
                                    ]
                                ]
                            ]
                        ],
                        {dirSide, {1, 2}}
                    ]
                ];
                found
            ];

        (* Turn a target ->* start BFS path `rev` (each step
           {resultEq, traceIdx, side, relPos, dir}, the eq sequence
           being target, rev[1].eq, ..., start) into the equivalent
           start ->* target forward path: the forward eq sequence is
           that list reversed, and each forward step rewrites one eq
           into the next using the SAME rule / side / position as the
           reverse step that produced the boundary, with its direction
           FLIPPED (a rewrite and its inverse share rule, side and
           position; only the orientation differs).  Each emitted
           forward step carries the forward RESULT eq in slot 1 so the
           emitNorm loop emits the right intermediate Statements. *)
        reverseBfsPath[rev_List, targetEq_] := Block[{eqs, k = Length[rev]},
            (* The reverse search visits target, rev[1].eq, ...,
               rev[k].eq == start.  Prepending target and reversing
               gives the forward sequence eqs with eqs[[1]] == start
               and eqs[[k+1]] == target.  Forward step j rewrites
               eqs[[j]] into eqs[[j+1]] using the reverse step that
               crossed that same boundary (rev[[k-j+1]]) with its
               direction flipped; relPos / side are shared by a
               rewrite and its inverse (same redex location). *)
            eqs = Reverse @ Prepend[rev[[All, 1]], targetEq];
            Table[
                With[{rstep = rev[[k - j + 1]]},
                    {eqs[[j + 1]], rstep[[2]], rstep[[3]], rstep[[4]], -rstep[[5]]}],
                {j, k}
            ]
        ];

        (* re-derive startEq ->* targetEq, replaying with the rules
           alive when the rule at trace `ti` was oriented; emit a
           SubstitutionLemma per step; return the final entry's
           {key, eq}.  inKey is the dataset key of startEq. *)
        emitNorm[inKey_, startEq_, targetEq_, ti_] :=
            Block[{aliveList, preRules, found, curKey, curEq, st, cInfo, rEq, hit},
                aliveList = aliveRulesAt[ti];
                (* Precompute rule data once, shared across both BFS
                   phases; cplAsRule is the dominant per-node cost. *)
                preRules = prepareRules[aliveList];
                (* Two-phase BFS.  Phase 1 is forward-only with a large
                   cap.  Phase 2 only runs when Phase 1 exhausts: it
                   re-explores with reverse direction enabled (variable-
                   safe rules only) and a tight cap, which unlocks
                   ordered-rewriting paths the forward-only BFS could not
                   reach.  A per-BFS wall budget (2 seconds) keeps a
                   single pathological normalization from monopolizing the
                   wrapper's time budget; we throw $Failed and let the
                   outer two-phase retry / FindEquationalProof fall
                   through. *)
                found = runBfs[startEq, targetEq, preRules, False, 50000, 2];
                (* Deep-proof retry: OrAssociativity's ti=356685 bridge
                   exhausts the 50k/2s forward phase (440 alive rules,
                   large redexes); a single wider forward pass resolves
                   it.  Only FAILING entries pay this cost. *)
                If[MissingQ[found],
                    found = runBfsMeet[startEq, targetEq, preRules, 200000, 20]];
                (* ti-context retry: goal-side normalizes (the
                   reconstructed goal chains) run against END-of-run R,
                   not the R alive at the entry's trace index -- retry
                   the forward search with every rule in the trace when
                   the ti-scoped set cannot bridge (OrAssociativity
                   ti=356685: alive-at-ti=440 but the rewrite used a
                   later rule). *)
                If[MissingQ[found],
                    Block[{allRules = prepareRules[Table[
                            {t, {tL[trace[[t + 1]]], tR[trace[[t + 1]]]}},
                            {t, orientFviIdx}]]},
                        found = runBfs[startEq, targetEq, allRules, False, 200000, 15];
                        If[MissingQ[found],
                            found = runBfsMeet[startEq, targetEq, allRules, 200000, 20]]]];
                (* Wide REVERSE phase: an orient-time pop-normalize under
                   the WM preset runs doR+doE -- ordered EQUATION steps
                   whose net direction can oppose every oriented rule, so
                   the forward-only phases (and the tight 600-node reverse
                   probe) cannot replay them.  One wide variable-safe
                   reverse pass over the ti-scoped rules bridges these
                   (OrAssociativity ti=356685). *)
                If[MissingQ[found],
                    found = runBfs[startEq, targetEq, preRules, True, 100000, 20]];
                (* Ultimate rung: wide REVERSE over the full no-death
                   population.  The ti=356685 probe showed pEq IRREDUCIBLE
                   forward by every rule ever born -- the bridge's first
                   step must be a reverse / grounded-FVI equation instance,
                   possibly of a rule dead by ti. *)
                If[MissingQ[found],
                    Block[{allRules = prepareRules[Table[
                            {t, {tL[trace[[t + 1]]], tR[trace[[t + 1]]]}},
                            {t, orientFviIdx}]]},
                        found = runBfs[startEq, targetEq, allRules, True, 150000, 30]]];
                If[MissingQ[found], found = runBfs[startEq, targetEq, preRules, True, 600, 2]];
                (* Phase 3: bidirectional fallback.  A start ->* target
                   bridge whose net direction INCREASES term size (a CP
                   that expands the equation, or a derivation that must
                   apply a contracting rule in its variable-introducing
                   reverse) is unreachable by the forward / variable-safe
                   reverse BFS above.  Search the REVERSE problem
                   target ->* start instead -- which runs in the
                   size-DECREASING (normalizing) direction the forward
                   BFS handles -- then flip the found path into a
                   start -> target emission: walk it forwards, emitting
                   each rewrite with its direction reversed.  Sound: a
                   rewrite t1 -> t2 by a rule at a position is exactly an
                   inverse rewrite t2 -> t1 by the same rule at the same
                   position with the opposite orientation, which the
                   verifier replays via the step's emitted dir / the
                   cited rule's Statement orientation. *)
                If[ MissingQ[found],
                    Block[{rev = runBfs[targetEq, startEq, preRules, True, 50000, 3]},
                        If[! MissingQ[rev], found = reverseBfsPath[rev, targetEq]]]];
                If[ MissingQ[found],
                    atpDbgFail["emitNorm.no-rewrite-path ti=" <>
                        ToString[ti] <> " start=" <>
                        ToString[startEq, InputForm] <> " target=" <>
                        ToString[targetEq, InputForm] <> " alive=" <>
                        ToString[Length[aliveList]]];
                    Throw[$Failed]];
                curKey = inKey;
                curEq = startEq;
                Do[
                    (* Same-order canonical dedup: re-point the chain
                       at an existing row carrying this step's
                       statement.  Swap hits are NOT taken here: the
                       step's Side / Position are emitted over the
                       BFS-native order with InputOrientation fixed at
                       1, so a side-swapped input would replay on the
                       wrong side. *)
                    hit = canonInfo[canonKeyOf[step[[1]]]];
                    If[ AssociationQ[hit] && cplCanonVars[step[[1]], varSyms] === cplCanonVars[hit["Eq"], varSyms],
                        curKey = hit["Key"];
                        curEq = hit["Eq"];
                        Continue[]];
                    cInfo = resolveTrace[step[[2]]];
                    rEq = {tL[trace[[step[[2]] + 1]]], tR[trace[[step[[2]] + 1]]]};
                    slN++;
                    entryTi[{$SubstitutionLemmaSym, slN}] = entryTag[curKey, ti, step[[2]]];
                    st = stmt[step[[1]]];
                    AppendTo[entries, {$SubstitutionLemmaSym, slN} -> <|
                        "Statement" -> st,
                        "Proof" -> <|
                            "Input" -> curKey,
                            "Construct" -> cInfo["Key"],
                            "Position" -> step[[4]],
                            (* step[[5]] is +1 for an lhs->rhs rewrite,
                               -1 for the reverse direction taken by an
                               unorientable equation; combined with the
                               entry-vs-rule alignment, this is the
                               Orientation the verifier needs to read
                               the cited Statement the same way. *)
                            "Rule" -> cplAsRule[If[step[[5]] === -1, Reverse[rEq], rEq], varSyms],
                            "Orientation" -> step[[5]] * cplOrient[cInfo["Eq"], rEq, varSyms],
                            "ConstructSide" -> 1,
                            "InputOrientation" -> 1,
                            "Side" -> step[[3]] + 1,
                            "OutputExpression" -> st,
                            "Source" -> "cpl"
                        |>
                    |>];
                    curKey = {$SubstitutionLemmaSym, slN};
                    curEq = step[[1]];
                    canonInfo[canonKeyOf[curEq]] = <|"Key" -> curKey, "Eq" -> curEq|>;
                    ,
                    {step, found}
                ];
                (* emitNorm's bridging chain inherits the source CP's
                   Swapped convention (the BFS is structural, not
                   convention-aware), so subsequent NORM_STEPs that
                   descend from this chain pick up the right side. *)
                <|"Key" -> curKey, "Eq" -> curEq, "Swapped" -> True|>
            ];

        (* Pick the (construct rule face, matching rule face, role
           assignment) whose superposition reproduces the stored CP under
           the verifier's convention (cplReconCp).  The C saturator may
           have overlapped EITHER face of an unorientable parent (unfailing
           completion superposes both faces of an incomparable equation),
           so the peak the verifier reconstructs is not always ParentA's
           stored lhs.  The recorded position `pos` is exact and the stored
           CP `cpEq` is exact, so trying the (up to) two-by-two-by-two face
           and role combinations and keeping the one whose reconstruction
           equals `cpEq` recovers the real overlap geometry for ANY CP.
           Returns <|Construct, ConstructEq, Matching, MatchingEq|> (each
           *Eq the chosen oriented {lhs, rhs} face), or Missing[] when no
           combination reproduces `cpEq` (e.g. a position truncated past
           CP_MAX_DEPTH), in which case the caller bridges with emitNorm. *)
        chooseCpGeometry[aInfo_, ruleAEq_, bInfo_, ruleBEq_, pos_, cpEq_] :=
            Block[{cands, hit = Missing[], hitRev = Missing[], stRev},
                cands = Flatten[
                    Table[
                        {role[[1]], role[[2]], role[[3]], role[[4]], cFace, mFace},
                        {role, {{aInfo, ruleAEq, bInfo, ruleBEq}, {bInfo, ruleBEq, aInfo, ruleAEq}}},
                        {cFace, {Identity, Reverse}},
                        {mFace, {Identity, Reverse}}],
                    2];
                (* The verifier replays the geometry into cplReconCp's
                   ORDERED (construct-rhs, rewritten-peak) pair and
                   compares === against the Statement, so an ordered
                   match wins outright; a candidate reproducing only the
                   SWAPPED order is kept as fallback -- the caller then
                   emits the Statement in the reconstruction's order
                   (StatementReversed), or the verifier would replay a
                   side-swapped equation and reject the row.  (The
                   definitional-constant CPs of "FlattenGoal" hit the
                   swapped case: the engine's stored pair order follows
                   which parent rewrote the peak.) *)
                Do[ With[{r = cplReconCp[cand[[5]][cand[[2]]], cand[[6]][cand[[4]]], pos, varSyms]},
                        If[ ListQ[r],
                            Which[
                                cplCanonVars[r, varSyms] === cplCanonVars[cpEq, varSyms],
                                    hit = cand; Break[],
                                MissingQ[hitRev] && cplCanonVars[r, varSyms] === cplCanonVars[Reverse[cpEq], varSyms],
                                    hitRev = cand]]],
                    {cand, cands}];
                stRev = MissingQ[hit];
                If[ stRev, hit = hitRev];
                If[MissingQ[hit], Return[Missing[]]];
                <|"Construct" -> hit[[1]]["Key"],
                  "ConstructInfo" -> hit[[1]],
                  "ConstructEq" -> hit[[5]][hit[[2]]],
                  "Matching" -> hit[[3]]["Key"],
                  "MatchingInfo" -> hit[[3]],
                  "MatchingEq" -> hit[[6]][hit[[4]]],
                  "StatementReversed" -> stRev|>
            ];

        (* emit a CriticalPairLemma for the TRACE_CP at trace index
           ti; return its <|Key, Eq|>. *)
        resolveCp[ti_] := Block[{cte, cpEq, pos, aTe, bTe, ruleAEq, ruleBEq, aInfo, bInfo, geom, key, st, cEq, mEq, hit, c0},
            cte = trace[[ti + 1]];
            (* WL's verifier builds the CP as
               (Construct's non-overlap side, overlap side rewritten)
               -- the reverse of thvm's recorded (rewritten-lhs, rhs)
               critical pair -- so the CriticalPairLemma Statement
               takes the sides swapped. *)
            cpEq = {tR[cte], tL[cte]};
            (* Canonical dedup, checked before the parents resolve:
               a re-derived alpha / side variant cites the first row.
               CSide0WlPos maps this trace node's C side 0 (= tL, at
               cpEq position 2) through the hit entry's stored order
               so descendant NORM_STEPs keep the side mapping. *)
            hit = canonInfo[canonKeyOf[cpEq]];
            If[ AssociationQ[hit],
                c0 = If[cplCanonVars[cpEq, varSyms] === cplCanonVars[hit["Eq"], varSyms], 2, 1];
                Return[<|"Key" -> hit["Key"], "Eq" -> hit["Eq"], "Swapped" -> (c0 === 2), "CSide0WlPos" -> c0|>]];
            pos = cte["Pos"];
            (* Single-parent re-derivation (WM ue(-X,0)): a TRACE_CP with one
               parent absent (ATP_TRACE_NONE) re-derives an EXISTING fact by
               rewriting the present parent's equation -- there is no second
               rule to superpose, so it is NOT a two-parent CriticalPairLemma,
               and indexing the absent parent (trace[[NONE+1]] = part 2^32)
               crashes.  (Meredith OrAssociativity hits this; see
               atp_wmo_eq_dist_rhs_base in src/atp/_.c.)  Bridge it with the
               sound emitNorm real-rewrite path from the present parent, exactly
               as the degenerate-overlap / no-geometry fallbacks below do. *)
            If[ cte["ParentA"] === $AtpTraceNone || cte["ParentB"] === $AtpTraceNone,
                With[{realP = If[cte["ParentA"] === $AtpTraceNone, cte["ParentB"], cte["ParentA"]]},
                    aInfo = resolveTrace[realP];
                    Return[emitNorm[aInfo["Key"], aInfo["Eq"], cpEq, ti]]]];
            aTe = trace[[cte["ParentA"] + 1]];
            bTe = trace[[cte["ParentB"] + 1]];
            ruleAEq = {tL[aTe], tR[aTe]};
            ruleBEq = {tL[bTe], tR[bTe]};
            aInfo = resolveTrace[cte["ParentA"]];
            bInfo = resolveTrace[cte["ParentB"]];
            (* The WL verifier reconstructs a CriticalPairLemma by
               unifying the MatchingRule (Matching parent) lhs into the
               Construct rule (Construct parent) lhs at the recorded
               superposition position and instantiating the matching
               Statement under that unifier.  A permutative self-overlap --
               a commutativity-style (x.y -> y.x) face superposed onto a
               square subterm b.b -- forces two of the matching face's
               variables together, so the instantiated Statement collapses
               to a trivial t == t, which the verifier auto-evaluates to
               True and then crashes folding the next step over
               (MapAt[..., True]).  Such an overlap is really a single
               rewrite of the construct parent's equation, so bridge it
               with emitNorm (a real rewrite path over the rules alive at
               ti) instead of emitting a CriticalPairLemma the verifier
               crashes on.  Sound: emitNorm only emits real oriented /
               ordered rewrites that the verifier replays. *)
            If[ cplDegenerateOverlapQ[ruleAEq, ruleBEq, pos, varSyms],
                Return[emitNorm[aInfo["Key"], aInfo["Eq"], cpEq, ti]]];
            (* Goal critical pair: one parent's resolved equation IS a
               conjecture conjunct (the skolemized goal fed as an ordinary
               TRACE_AXIOM, whose lineage bottoms out at the skolem-bearing
               input equation).  Such a CP is a superposition of the OTHER
               parent's rule ONTO the Hypothesis, not a rule-vs-rule
               overlap: chooseCpGeometry / cplReconCp only reconstruct
               rule-vs-rule peaks, so they return Missing[], and the
               emitNorm bridge from a parent RULE's equation cannot reach
               cpEq (cpEq is the goal side rewritten, not the rule side).
               But cpEq IS a single ordered rewrite of the goal conjunct by
               the other parent's rule, so bridge it with emitNorm rooted at
               the {Hypothesis, g} entry and the conjunct equation: emitNorm
               then finds that one rewrite (against the rules alive at ti,
               which include the other parent) and emits a verifier-legal
               SubstitutionLemma chain whose Input is the Hypothesis --
               exactly the goal-chain shape FindEquationalProof replays.
               Detected by content (the trace carries no goal tag), the
               direct dual of axiomKeyFor: match a parent's Eq against the
               conjunct pairs.  Only fires for a genuine goal parent, so the
               two-rule path below is untouched. *)
            Block[{gA = FirstPosition[cjps, p_ /; cplEqSetQ[p, aInfo["Eq"], varSyms], Missing[], {1}, Heads -> False],
                   gB = FirstPosition[cjps, p_ /; cplEqSetQ[p, bInfo["Eq"], varSyms], Missing[], {1}, Heads -> False],
                   goalOneStep},
                (* A conjunct of a multi-goal conjunction can DUPLICATE a
                   real axiom up to alpha (BooleanAxioms or-commutativity
                   == conjunct 1 of the Implies*Axioms families): the
                   content match alone then hijacks an ordinary
                   axiom-parent CP into this goal bridge, whose emitNorm
                   cannot reach cpEq and burns the full BFS wall-budget
                   ladder (~75 s) before failing the whole lift.  This
                   bridge's own invariant is that cpEq is ONE ordered
                   rewrite of the conjunct -- probe exactly that against
                   the rules alive at ti before committing; on a failed
                   probe fall through to the ordinary rule-vs-rule
                   geometry (sound: the parent's equation is
                   alpha-identical to the axiom, so the geometry
                   reconstructs identically). *)
                goalOneStep[conjEq_] := AnyTrue[
                    rewriteOnce[conjEq, prepareRules[aliveRulesAt[ti]], True],
                    cplEqSetQ[#[[1]], cpEq, varSyms] &];
                If[ ! MissingQ[gA] && goalOneStep[cjps[[First[gA]]]],
                    Return[emitNorm[{$HypothesisSym, First[gA]}, cjps[[First[gA]]], cpEq, ti]]];
                If[ ! MissingQ[gB] && goalOneStep[cjps[[First[gB]]]],
                    Return[emitNorm[{$HypothesisSym, First[gB]}, cjps[[First[gB]]], cpEq, ti]]]];
            (* Re-derivation: the stored CP equation IS one of its own
               parents' (up to side swap / alpha) -- a two-parent overlap
               that reproduces an existing fact rather than a new peak.
               chooseCpGeometry/cplReconCp can't rebuild it as a fresh
               CriticalPairLemma (the "peak" would collapse), so cite the
               parent directly: the proof step that needed this node just
               reuses that already-emitted fact.  Sound (identical Eq). *)
            If[ cplEqSetQ[aInfo["Eq"], cpEq, varSyms], Return[aInfo]];
            If[ cplEqSetQ[bInfo["Eq"], cpEq, varSyms], Return[bInfo]];
            (* Select the face/role geometry that reproduces the stored CP
               under the verifier's convention.  The trace stores the raw
               overlap of the two parents (cp_push.c), so one combination
               reproduces it unless the recorded position was truncated at
               CP_MAX_DEPTH (64), where the sound emitNorm bridge takes
               over.  A miss at a shorter position means the decode no
               longer matches the engine, which the lift reports and stops
               on rather than searching. *)
            geom = chooseCpGeometry[aInfo, ruleAEq, bInfo, ruleBEq, pos, cpEq];
            If[ MissingQ[geom],
                atpDbgFail["resolveCp.no-geometry@" <> ToString[ti]];
                If[ Length[pos] < 64,
                    Message[TFindProof::cpgeom, ti];
                    Throw[$Failed]];
                If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
                    WriteString["stderr", "CP25 pA=", ToString[cte["ParentA"]],
                        " rA=", ToString[trace[[cte["ParentA"]+1]]["Reason"]],
                        " pB=", ToString[cte["ParentB"]],
                        " rB=", ToString[trace[[cte["ParentB"]+1]]["Reason"]],
                        " pos=", ToString[pos, InputForm],
                        " ruleAEq=", ToString[ruleAEq, InputForm],
                        " ruleBEq=", ToString[ruleBEq, InputForm],
                        " aEq=", ToString[aInfo["Eq"], InputForm],
                        " bEq=", ToString[bInfo["Eq"], InputForm],
                        " cpEq=", ToString[cpEq, InputForm], "\n"]];
                (* Bridge the CP with a sound emitNorm rewrite path.  A goal /
                   two-parent overlap's stored CP is reachable from ONE of the
                   two parents (the other is the matching side), so try parent
                   A, and on failure fall back to parent B before giving up.
                   emitNorm throws BEFORE emitting any step, so the retry is
                   side-effect-free. *)
                Return[With[{resA = Catch[emitNorm[aInfo["Key"], aInfo["Eq"], cpEq, ti]]},
                    If[ resA === $Failed,
                        emitNorm[bInfo["Key"], bInfo["Eq"], cpEq, ti],
                        resA]]]];
            cEq = geom["ConstructEq"];
            mEq = geom["MatchingEq"];
            (* The chosen geometry replays into cplReconCp's ordered
               pair; when only the SWAPPED order reproduces the stored
               CP (StatementReversed), emit the Statement -- and this
               entry's Eq, which drives descendant NORM_STEP side
               mapping -- in the reconstruction's order, i.e. the C
               engine's native (lhs, rhs); Swapped flips accordingly. *)
            If[ TrueQ[geom["StatementReversed"]], cpEq = Reverse[cpEq]];
            cpN++;
            key = {"CriticalPairLemma", cpN};
            entryTi[key] = {ti, 0};
            st = stmt[cpEq];
            AppendTo[entries, key -> <|
                "Statement" -> st,
                "Proof" -> <|
                    "Construct" -> geom["Construct"],
                    "Orientation" -> cplOrient[geom["ConstructInfo"]["Eq"], cEq, varSyms],
                    "Rule" -> cplAsRule[cEq, varSyms],
                    "Side" -> 1,
                    "Subpattern" -> Extract[cplAsRule[cEq, varSyms][[1]], pos],
                    "MatchingConstruct" -> geom["Matching"],
                    "MatchingOrientation" -> cplOrient[geom["MatchingInfo"]["Eq"], mEq, varSyms],
                    "MatchingRule" -> cplAsRule[mEq, varSyms],
                    "MatchingSide" -> 1,
                    "Position" -> pos
                |>
            |>];
            canonInfo[canonKeyOf[cpEq]] = <|"Key" -> key, "Eq" -> cpEq|>;
            <|"Key" -> key, "Eq" -> cpEq,
              "Swapped" -> ! TrueQ[geom["StatementReversed"]]|>
        ];

        (* resolve trace index ti to <|Key, Eq, Swapped|>, emitting
           the lemma entries its derivation needs; memoized, cycle-
           guarded.  `Swapped` tracks whether the entry's Eq is in
           the verifier's (non-overlap, overlap-rewritten) CP order
           (True) or the C engine's native (lhs, rhs) order (False).
           NORM_STEP propagates this through the chain so its Side /
           equation order match the chain root's convention. *)
        resolveTrace[ti_] := Block[{te, ruleEq, pInfo, pEq, info},
            If[ ti === $AtpTraceNone,
                (* A cited parent was never traced -- almost always the
                   proof-trace buffer overflowed (a CP formed past t_max gets
                   trace = ATP_TRACE_NONE, so its NORM_STEP chain is rootless).
                   Abort the lift cleanly instead of indexing part 2^32; the
                   default trace cap (THVM_ATP_TRACE_MAX) is set high enough in
                   ATP.wl that real completions don't reach here. *)
                atpDbgFail["resolveTrace.noParent (raise THVM_ATP_TRACE_MAX)"];
                Throw[$Failed]];
            (* Cache check: an unset DownValue leaves traceInfo[ti]
               unevaluated (Head == the symbol traceInfo itself).
               A set DownValue evaluates to its stored Association,
               whose Head is Association, not traceInfo. *)
            If[Head[traceInfo[ti]] =!= traceInfo, Return[traceInfo[ti]] ];
            If[ TrueQ[inProgress[ti]],
                atpDbgFail["resolveTrace.cycle@" <> ToString[ti]];
                Throw[$Failed]];
            inProgress[ti] = True;
            te = trace[[ti + 1]];
            ruleEq = {tL[te], tR[te]};
            info = Which[
                te["Reason"] === $TraceCp,
                    resolveCp[ti],
                te["Reason"] === $TraceAxiom,
                    <|"Key" -> axiomKeyFor[ruleEq], "Eq" -> ruleEq, "Swapped" -> False|>,
                te["Reason"] === $TraceNormStep && ! TrueQ[$AtpUseChain],
                    (* Chain-off retry path: NORM_STEP entries pass
                       through transparently so ORIENT/SIMPLIFY land
                       on the CP via the chain and emitNorm bridges
                       via BFS, recovering the pre-chain extraction
                       behavior verbatim. *)
                    resolveTrace[te["ParentA"]],
                te["Reason"] === $TraceNormStep,
                    (* The C engine recorded this rewrite step
                       directly: emit one SubstitutionLemma citing the
                       rule the engine used, no search.  ParentA is
                       the previous chain link (NORM_STEP, CP, or
                       AXIOM); ParentB is the rule's TRACE_ORIENT
                       trace index (interreduction-stable).
                       The C engine records te.Lhs / te.Rhs and side
                       in its own (lhs / rhs) convention.  resolveCp
                       swaps a CP so CriticalPairLemma's Statement
                       matches the verifier's (non-overlap, overlap-
                       rewritten) order; an AXIOM is in C-engine
                       order unchanged.  Detect the parent's
                       convention by comparing pInfo's Eq to its
                       trace entry's stored Lhs / Rhs, and mirror the
                       swap (or not) on this NORM_STEP so the chain
                       stays in ONE convention end-to-end.
                       Canonical dedup first, before the parents
                       resolve: when an earlier row already carries
                       this step's statement (ruleEq, an alpha / side
                       variant), cite it instead of emitting a
                       duplicate; CSide0WlPos maps this node's C side
                       0 (= tL, ruleEq position 1) through the hit
                       entry's stored order. *)
                    Block[{hit = canonInfo[canonKeyOf[ruleEq]], c0},
                    If[ AssociationQ[hit],
                        c0 = If[cplCanonVars[ruleEq, varSyms] === cplCanonVars[hit["Eq"], varSyms], 1, 2];
                        <|"Key" -> hit["Key"], "Eq" -> hit["Eq"], "Swapped" -> (c0 === 2), "CSide0WlPos" -> c0|>,
                    Module[{pInfo, rInfo, rTe, rEq, swapped, parentTe, parentReason, cSide0WlPos, wlEq, wlSide, newCSide0WlPos, sl, st, dir, dirEq, extras},
                        (* The rewrite rule has no traced TRACE_ORIENT entry
                           (atp_rewrite_normalize_record stores rule_trace =
                           r_trace[rule], which is ATP_TRACE_NONE when that rule
                           slot carries no trace id): ParentB is then NONE, so
                           the rule cannot be cited as a direct Substitution-
                           Lemma, and resolveTrace[ParentB] / trace[[ParentB+1]]
                           would index part 2^32.  Bridge the step with emitNorm
                           (the sound BFS rewrite path) from the previous chain
                           link, exactly as the chain-off retry path does. *)
                        If[ te["ParentB"] === $AtpTraceNone,
                            pInfo = resolveTrace[te["ParentA"]];
                            Return[emitNorm[pInfo["Key"], pInfo["Eq"], ruleEq, ti]]];
                        pInfo = resolveTrace[te["ParentA"]];
                        rInfo = resolveTrace[te["ParentB"]];
                        rTe = trace[[te["ParentB"] + 1]];
                        rEq = {tL[rTe], tR[rTe]};
                        swapped = TrueQ[pInfo["Swapped"]];
                        (* cSide0WlPos: WL position (1 or 2) that
                           corresponds to C engine's side=0.  Tracks
                           the swap convention through the chain.
                           CP-normalize NORM_STEPs (parent is CP or
                           inherited from CP): C side 0 maps to WL
                           position 2 if swapped (CP storage swap),
                           else WL position 1.  Interreduce NORM_STEPs
                           (parent is ORIENT/SIMPLIFY = the dropped
                           rule's trace entry): the rule's Lhs may be
                           at WL pos 1 or 2 depending on whether
                           atp_orient_and_add swapped the CP's sides
                           (KBO_LT case).  Subsequent NORM_STEPs
                           descending from a NORM_STEP/SIMPLIFY
                           inherit the parent's stored mapping
                           verbatim -- the rewrite preserves which
                           side is "side 0". *)
                        parentTe = trace[[te["ParentA"] + 1]];
                        parentReason = parentTe["Reason"];
                        cSide0WlPos = Which[
                            (* fresh interreduce NORM_STEP: parent is the
                               dropped rule's ORIENT/SIMPLIFY entry.  The
                               rule's Lhs (C side 0) sits at the WL
                               position where it appears in pInfo.Eq --
                               compute it fresh.  This MUST take
                               precedence over the inherited-mapping
                               branch below: the parent ORIENT carries a
                               CSide0WlPos inherited from its source CP,
                               but that mapping is for the CP's sides,
                               not the rule's post-orient sides, so
                               inheriting it flips the mapping when
                               atp_orient_and_add swapped the CP. *)
                            parentReason === $TraceOrient || parentReason === $TraceFvi || parentReason === $TraceSimplify,
                                If[tL[parentTe] === pInfo["Eq"][[1]], 1, 2],
                            (* chained NORM_STEP: parent is itself a
                               NORM_STEP that already computed its
                               mapping -- the rewrite preserves which
                               side is 'side 0', so inherit verbatim. *)
                            KeyExistsQ[pInfo, "CSide0WlPos"],
                                pInfo["CSide0WlPos"],
                            (* fresh CP child: WL stores cpEq =
                               {cte.Rhs, cte.Lhs}, so cte.Lhs (C side
                               0) sits at WL pos 2. *)
                            True,
                                If[swapped, 2, 1]
                        ];
                        wlSide = If[te["Side"] === 0, cSide0WlPos, 3 - cSide0WlPos];
                        (* Data-driven correction: the C recorder
                           threads the step's UNCHANGED side through
                           verbatim (eq_other in atp_rewrite_normalize_
                           record), so the parent equation must carry an
                           alpha-variant of it on the corresponding WL
                           side.  Queue-time renormalization (CP-set
                           interreduce + VAR_NORM requeue) can rename
                           and side-swap a CP between its trace entry
                           and the popped form the chain records; the
                           inherited Swapped flag does not see that, so
                           when the convention disagrees with the data
                           -- and the data matches the OTHER side --
                           trust the data and flip the mapping. *)
                        Block[{cUnch = If[te["Side"] === 0, tR[te], tL[te]], cu},
                            cu = cplCanonVars[cUnch, varSyms];
                            If[ cu =!= cplCanonVars[pInfo["Eq"][[3 - wlSide]], varSyms] && cu === cplCanonVars[pInfo["Eq"][[wlSide]], varSyms],
                                cSide0WlPos = 3 - cSide0WlPos;
                                wlSide = 3 - wlSide]];
                        (* te records BOTH post-step sides (te.Lhs =
                           C-lhs, te.Rhs = C-rhs), so build the full
                           Statement directly from them mapped through
                           the swap convention -- don't splice
                           pInfo.Eq's unchanged side, which can diverge
                           from C's actual other side once the chain
                           switches which C side it rewrites. *)
                        wlEq = If[cSide0WlPos === 1, {tL[te], tR[te]}, {tR[te], tL[te]}];
                        newCSide0WlPos = cSide0WlPos;
                        slN++;
                        sl = {$SubstitutionLemmaSym, slN};
                        entryTi[sl] = entryTag[pInfo["Key"], ti, te["ParentB"]];
                        st = stmt[wlEq];
                        dir = If[te["Fwd"] === 1, 1, -1];
                        (* The replay rule for the direction the engine
                           fired.  When the replacement side introduces
                           variables, the engine fired the grounded WM
                           free-variable instance (extras -> cAtp1, the
                           reserved minimal constant; atp_unorient_
                           template in src/atp/_.c) -- cite that
                           instance so the verifier's ReplaceAt replay
                           reproduces the recorded Statement. *)
                        dirEq = If[dir === -1, Reverse[rEq], rEq];
                        extras = Complement[cplVarsIn[dirEq[[2]], varSyms], cplVarsIn[dirEq[[1]], varSyms]];
                        If[ extras =!= {},
                            dirEq = {dirEq[[1]], dirEq[[2]] /. Thread[extras -> Symbol["cAtp1"]]}];
                        AppendTo[entries, sl -> <|
                            "Statement" -> st,
                            "Proof" -> <|
                                "Input" -> pInfo["Key"],
                                "Construct" -> rInfo["Key"],
                                "Position" -> te["Pos"],
                                "Rule" -> cplAsRule[dirEq, varSyms],
                                "Orientation" -> dir * cplOrient[rInfo["Eq"], rEq, varSyms],
                                "ConstructSide" -> 1,
                                "InputOrientation" -> 1,
                                "Side" -> wlSide,
                                "OutputExpression" -> st,
                                "Source" -> "norm"
                            |>
                        |>];
                        canonInfo[canonKeyOf[wlEq]] = <|"Key" -> sl, "Eq" -> wlEq|>;
                        <|"Key" -> sl, "Eq" -> wlEq, "Swapped" -> swapped, "CSide0WlPos" -> newCSide0WlPos|>
                    ]]],
                te["Reason"] === $TraceFvi,
                    (* Waldmeister RechtsUnfreiErzeugen (FVI) sibling.
                       The parent KBO_UN equation is unorientable; the
                       engine emitted a grounded substitution instance
                       (every free variable on one side that does not
                       appear on the other goes to cAtp1, the engine's
                       reserved minimal constant).  There is no rewrite
                       path from pEq to ruleEq, so the merged
                       orient/simplify arm's emitNorm BFS would
                       exhaust and abort the lift.

                       Verifier teaching for FVI is out of scope here;
                       emit a flat axiom-shape entry whose Statement is
                       the grounded equation.  Sound: the C engine's
                       KBO_GT(lhs, g_rhs) post-grounding gate
                       (src/atp/_.c:12547) already validated the
                       instance.  Downstream NORM_STEP / CP entries
                       that cite this rule treat it as a leaf, the
                       same way they treat an Axiom entry; the
                       Substitution / Source fields are introspection
                       only and not consumed by the verifier. *)
                    (* Canonical dedup: an earlier row already carrying
                       the grounded statement absorbs this leaf. *)
                    Block[{hit = canonInfo[canonKeyOf[ruleEq]], c0},
                    If[ AssociationQ[hit],
                        c0 = If[cplCanonVars[ruleEq, varSyms] === cplCanonVars[hit["Eq"], varSyms], 1, 2];
                        <|"Key" -> hit["Key"], "Eq" -> hit["Eq"], "Swapped" -> (c0 === 2), "CSide0WlPos" -> c0|>,
                    Module[{pInfo, pEq, lhsP, rhsP, lvP, rvP, freeVars, minConstSym, key},
                        pInfo = resolveTrace[te["ParentA"]];
                        pEq = pInfo["Eq"];
                        {lhsP, rhsP} = pEq;
                        lvP = DeleteDuplicates @ Cases[lhsP, v_Symbol /; cplVarQ[v, varSyms], {0, Infinity}, Heads -> True];
                        rvP = DeleteDuplicates @ Cases[rhsP, v_Symbol /; cplVarQ[v, varSyms], {0, Infinity}, Heads -> True];
                        freeVars = Union[Complement[rvP, lvP], Complement[lvP, rvP]];
                        minConstSym = Symbol["cAtp1"];
                        slN++;
                        key = {$SubstitutionLemmaSym, slN};
                        entryTi[key] = {ti, 0};
                        AppendTo[entries, key -> <|
                            "Statement" -> stmt[ruleEq],
                            "Proof" -> <||>,
                            "Substitution" -> Thread[freeVars -> minConstSym],
                            "Source" -> "fvi",
                            "Input" -> pInfo["Key"]
                        |>];
                        canonInfo[canonKeyOf[ruleEq]] = <|"Key" -> key, "Eq" -> ruleEq|>;
                        <|"Key" -> key, "Eq" -> ruleEq, "Swapped" -> False|>
                    ]]],
                te["Reason"] === $TraceOrient || te["Reason"] === $TraceSimplify,
                    pInfo = resolveTrace[te["ParentA"]];
                    pEq = pInfo["Eq"];
                    (* When chain extraction is on AND the parent is a
                       NORM_STEP, the chain already terminates at the
                       equation that gets oriented -- the cplEqSetQ
                       check is redundant and dominates cost on large
                       traces.  Inherit directly.  When chain is off,
                       fall through to cplEqSetQ / emitNorm so the
                       BFS bridges the rule's normalization. *)
                    If[ (TrueQ[$AtpUseChain] && trace[[te["ParentA"] + 1]]["Reason"] === $TraceNormStep) || cplEqSetQ[ruleEq, pEq, varSyms],
                        Join[
                            <|"Key" -> pInfo["Key"], "Eq" -> pEq, "Swapped" -> TrueQ[pInfo["Swapped"]]|>,
                            (* propagate CSide0WlPos when inherited
                               from a NORM_STEP (chained interreduce
                               etc.) so downstream NORM_STEPs find the
                               right side-to-position mapping. *)
                            If[KeyExistsQ[pInfo, "CSide0WlPos"], <|"CSide0WlPos" -> pInfo["CSide0WlPos"]|>, <||>]
                        ],
                        emitNorm[pInfo["Key"], pEq, ruleEq, ti]
                    ],
                True, atpDbgFail["resolveTrace.unknown-reason@" <> ToString[ti]];
                Throw[$Failed]
            ];
            inProgress[ti] = False;
            traceInfo[ti] = info;
            info
        ];

        (* resolve C rule index k via the trace index it was born at *)
        resolveRule[k_] := resolveTrace[rTrace[[k + 1]]];

        (* axiom entries *)
        axiomEntries = Table[
            {$AxiomSym, n} -> <|
                "Statement" -> stmt[axPairs[[n]]],
                "Proof" -> <||>
            |>,
            {n, Length[axPairs]}
        ];
        (* No-goal saturation: the conjPair is (0, 0) and mainSteps is
           empty.  Drive resolveTrace over each surviving main-rule
           (resolveRule maps live-rule index -> trace index), so the
           dataset surfaces ONLY the saturated rule set (the
           "compatible lemmas") as CriticalPairLemma entries with full
           Construct / Position / Rule / Orientation provenance the
           goal-directed buildCplDataset would emit. *)
        If[ conjPair === {0, 0} && mainSteps === {},
            Do[
                Quiet @ Check[resolveRule[k - 1], Null, {General::stop}],
                {k, Length[mainRules]}];
            Throw[Join[axiomEntries, entries]]];

        (* The per-conjunct goal pairs: cjp is the single {lhs, rhs}
           when there is one goal, and already the list of pairs for a
           multi-goal conjunction (atpEncodeProblem's "ConjPair"
           shape). *)
        nGoals = Length[enc["ConjPairs"]];
        cjps = If[nGoals > 1, cjp, {cjp}];

        If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
            Print["[buildCpl] mainSteps=", Length[mainSteps],
                " MainSteps=", Length[cRes["MainSteps"]],
                " usingMnf=", usingMnf, " conjPair=", conjPair];
            Do[Print["  step ", si, ": ", mainSteps[[si]]], {si, Length[mainSteps]}];
            If[ ! usingMnf && ListQ[cRes["MnfSteps"]],
                Do[Print["  mnf step ", si, ": ", cRes["MnfSteps"][[si]]], {si, Length[cRes["MnfSteps"]]}]]];

        (* the goal chains: conjunct g's MainSteps slice rewrites one
           side of that conjunct's running equation, citing its
           (resolved) rule, and closes into {Conclusion, g}.  A
           multi-goal step's Side is tagged 2*g + side by the C bridge
           (atp_extract_goal_chains); nGoals == 1 keeps the historical
           0/1 values, where the Quotient/Mod split is the identity.
           An empty slice is legitimate only for a reflexive conjunct
           -- a non-reflexive conjunct with no steps (an MNF-only join
           inside a conjunction) is not single-NF expressible, so the
           lift fails. *)
        chainEntries = Join @@ Table[
            Block[{gSteps, runEq, prevChainKey, gMnf = usingMnf},
                gSteps = Select[mainSteps, Quotient[#["Side"], 2] === g - 1 &];
                (* a conjunct the MNF search closed inside a conjunction:
                   its chain is its MnfSteps slice, citing by trace index *)
                If[ gSteps === {} && nGoals > 1 && ListQ[cRes["MnfSteps"]],
                    gSteps = goalSteps @ Select[cRes["MnfSteps"], Quotient[#["Side"], 2] === g - 1 &];
                    gMnf = gSteps =!= {}];
                gSteps = Append[#, "Side" -> Mod[#["Side"], 2]] & /@ gSteps;
                runEq = cjps[[g]];
                prevChainKey = {$HypothesisSym, g};
                If[ gSteps === {},
                    If[ runEq[[1]] === runEq[[2]],
                        {trivialConclusionEntry[Inactive[Equal] @@ runEq, g]},
                        atpDbgFail["buildCplDataset.empty-goal-chain"];
                        Throw[$Failed]],
                    (* FindEquationalProof parity: the final goal-chain
                       rewrite IS the Conclusion, carrying its real
                       Construct / Rule / Orientation / Side -- even when
                       it lands on a trivial `lhs == lhs` (the closing
                       rewrite to the meet).  FEP does NOT split that into
                       a normalize SubstitutionLemma plus a degenerate
                       `lhs -> lhs` Conclusion, so neither do we. *)
                    Table[
                            Block[{step = gSteps[[s]], cInfo, cKey, mr, dir, ori, ruleEq, newEq, st, isLast, key, inKey},
                                (* MNF cites its rule by TRACE index
                                   (resolveTrace), completion cites by
                                   live-rule index (resolveRule ->
                                   rTrace -> resolveTrace).  Both land
                                   on the same Axiom /
                                   CriticalPairLemma key; mr is the
                                   rule's oriented equation, decoded like
                                   the trace (goal constants apart from
                                   variables): the live rule's terms in
                                   the wire's MAIN rules block, or the
                                   trace node for an MNF citation. *)
                                cInfo = If[gMnf, resolveTrace[step["RuleC"]], resolveRule[step["RuleC"]]];
                                cKey = cInfo["Key"];
                                mr = If[ gMnf,
                                    With[{te = trace[[step["RuleC"] + 1]]},
                                        {tL[te], tR[te]}],
                                    {dterm[traceRaw[[9 + 2 step["RuleC"]]]], dterm[traceRaw[[10 + 2 step["RuleC"]]]]}];
                                (* Ordered rewriting in the C engine
                                   fires whichever direction strictly
                                   decreases the redex.  Fwd = 1 for an
                                   lhs->rhs application, 0 for
                                   rhs->lhs.  The verifier reads the
                                   Construct's Statement direction
                                   determined by Orientation =
                                   step-direction * entry-vs-rule
                                   alignment, so the SubstitutionLemma
                                   replays the same rewrite. *)
                                dir = If[step["Fwd"] === 1, 1, -1];
                                ori = dir * cplOrient[cInfo["Eq"], mr, varSyms];
                                ruleEq = If[dir === -1, Reverse[mr], mr];
                                newEq = ReplacePart[runEq, step["Side"] + 1 -> step["After"]];
                                runEq = newEq;
                                isLast = s === Length[gSteps];
                                key = If[isLast, {$ConclusionSym, g}, {$SubstitutionLemmaSym, ++slN}];
                                inKey = prevChainKey;
                                prevChainKey = key;
                                st = stmt[newEq];
                                key -> <|
                                    "Statement" -> st,
                                    "Proof" -> <|
                                        "Input" -> inKey,
                                        "Construct" -> cKey,
                                        "Position" -> step["PosPath"],
                                        "Rule" -> cplAsRule[ruleEq, varSyms],
                                        "Orientation" -> ori,
                                        "ConstructSide" -> 1,
                                        "InputOrientation" -> 1,
                                        "Side" -> step["Side"] + 1,
                                        "OutputExpression" -> st,
                                        "Source" -> "cpl"
                                    |>
                                |>
                            ],
                            {s, Length[gSteps]}
                        ]
                ]
            ],
            {g, Length[cjps]}
        ];
        cplMark["chains"];

        (* Order is axioms, hypotheses, then `entries` in emission
           order -- resolveTrace is depth-first, so a lemma is
           always emitted after the entries it cites -- then the
           goal chains.  The verifier replays entries in order and
           needs every Construct / Input already defined; the lemma
           block is re-sorted ONLY by wmSelectionOrderEntries, whose
           trace-chronology order preserves that invariant (and which
           self-checks + falls back if it ever would not). *)
        allEntries = Join[
            axiomEntries,
            Table[
                {$HypothesisSym, g} -> <|
                    "Statement" -> stmt[cjps[[g]]],
                    "Proof" -> <||>
                |>,
                {g, Length[cjps]}],
            entries,
            chainEntries
        ];
        allEntries = wmSelectionOrderEntries[allEntries, entryTi];
        cplMark["order"];
        allEntries = pruneUnusedAxioms[allEntries];
        cplMark["prune"];
        allEntries,
        (* The kernel frees a Module's locals when it returns only if no
           definition among them reaches another: a memo that calls another
           local function (decodeTraceEntry), an UpValue over a memo (trace)
           or two functions that call each other (resolveTrace, resolveCp)
           keep every local alive, the raw trace with them (130 MB for
           WolframAxioms OrAssociativity), run after run.  Clear (not
           ClearAll, which drops the Temporary attribute Module relies on)
           every local that holds definitions; a new local function belongs
           in this list. *)
        Clear[cplMark, goalTerm, goalSteps, dterm, tL, tR, decodeTraceEntry, trace,
            entryTag, stmt, canonKeyOf, aliveRulesAt, axiomKeyFor, prepareRules,
            rewriteOnce, runBfs, runBfsMeet, reverseBfsPath, emitNorm, chooseCpGeometry,
            resolveCp, resolveTrace, resolveRule, inProgress, traceInfo]
    ]]]
]

End[];
EndPackage[];
