(* ::Package:: *)

(* Clausal.wl: TFindProof's Method -> "Clausal", which proves a first-order problem with FindProof,
   thvm's clausal prover, instead of equationalizing it.  The goal and axioms are written as TPTP
   fof formulas, FindProof runs on them as a process (crashes and time limits stay outside the
   kernel), and its TSTP proof's leaves, which cite the input's records by name, give the axioms
   the proof used.  A hammer that re-proves with its own tactics needs exactly those.
   TFindProof["TPTP" -> text, spec] solves a TPTP problem inside the Wolfram Kernel
   (typed tff with arithmetic, thf, fof or cnf). Its results stay in TPTP's terms: the SZS status word, the
   names of the formulas the proof cites, and the proof itself as text or as a list of steps
   ("ProofSteps"). *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

TFindProof;

SetUsage[$AtpClausalProver, "$AtpClausalProver gives the path of the FindProof program that TFindProof's Method -> \"Clausal\" runs, or None when there is none. Finding it starts no process."];

SetUsage[$TPTPInProcess, "$TPTPInProcess is True when TFindProof can solve a TPTP text problem in the Wolfram Kernel."];

Begin["`Private`"];

TFindProof::notptplink = "The loaded THVMLink library does not provide in-process TPTP proof search.";
TFindProof::noclausal = "The clausal prover FindProof was not found: set THVM_FINDPROOF to its path, or put FindProof in the paclet's LibraryResources or on the PATH.";
TFindProof::clausalspec = "This proof search gives the specs \"Status\", \"UsedAxioms\", \"TPTP\", \"ProofSteps\" and \"TProofObject\", not `1`.";
TFindProof::clausalterm = "`1` cannot be written as a first-order TPTP formula.";
TFindProof::clausalfsr = "\"ForwardSubsumptionResolution\" must be Automatic, True, False or \"Discount\".";
TFindProof::clausalsos = "\"SetOfSupport\" must be Automatic, True, False, \"All\" or \"Passive\" for the \"Clausal\" method.";
TFindProof::rawprocess = "Method `1` does not accept a TPTP text problem.";
TFindProof::rawprocessfile = "Could not write a temporary TPTP problem at `1`.";
TFindProof::rawprocessrun = "Method `1` did not return process output.";
TFindProof::clausalfsrlink = "The loaded THVMLink library does not provide in-process forward subsumption resolution.";
TFindProof::clausalmepolink = "The loaded THVMLink library does not provide in-process MePo premise selection.";
TFindProof::clausalsinelink = "The loaded THVMLink library does not provide in-process clausal SInE premise selection.";
TFindProof::clausalsoslink = "The loaded THVMLink library does not provide the in-process set-of-support option.";
TFindProof::clausalorder = "Value `2` for `1` is invalid for the \"Clausal\" method.";
TFindProof::clausalorderlink = "The loaded THVMLink library does not provide these in-process clausal options.";
TFindProof::clausalstrategyrelevance = "The \"GoalPredicates\" strategy supplies its own relevance filter. Use Automatic or None for \"AxiomRelevance\".";
TFindProof::clausalschedule = "The Clausal search schedule must be a nonempty list of {positive seconds or All, Clausal method} pairs. Set search options inside each stage.";
TFindProof::clausalscheduletime = "The Clausal search schedule requires a nonnegative real time constraint, Automatic or Infinity.";
TFindProof::completionlink = "The loaded THVMLink library does not provide in-process goal-weighted completion.";
TFindProof::completionopts = "The goal-weighted completion strategy does not accept the options `1`.";
TFindProof::completiontime = "Goal-weighted completion requires a nonnegative real time constraint, Automatic or Infinity.";
TFindProof::clausalpremiselimit = "\"PremiseLimit\" requires \"AxiomRelevance\" -> \"MePo\" and a positive integer up to 4294967295.";

$atpClausalSpecs = {"Status", "UsedAxioms", "TPTP", "ProofSteps", "TProofObject"};

$AtpClausalMethodDefaults = <|
    "Clausal" -> <||>,
    "CASC" -> <||>,
    "Superposition" -> <|
        "Strategy" -> "Superposition",
        "AVATAR" -> True,
        "SaturationLoop" -> "Discount",
        "ForwardSubsumptionResolution" -> True,
        "DestructiveEqualityResolution" -> True
    |>,
    "Resolution" -> <|
        "Strategy" -> "Resolution",
        "ForwardSubsumptionResolution" -> True
    |>,
    "AVATAR" -> <|
        "Strategy" -> "Superposition",
        "AVATAR" -> True,
        "SplitAtActivation" -> True,
        "SaturationLoop" -> "Discount",
        "ForwardSubsumptionResolution" -> True,
        "DestructiveEqualityResolution" -> True
    |>,
    "FiniteModel" -> <|"Strategy" -> "FiniteModel"|>,
    "SInE" -> <|"AxiomRelevance" -> "SInE", "ForwardSubsumptionResolution" -> True|>,
    "MePo" -> <|"AxiomRelevance" -> "MePo", "ForwardSubsumptionResolution" -> True|>,
    "GoalPredicates" -> <|"Strategy" -> "GoalPredicates"|>,
    "GoalWeightedCompletion" -> <|"Strategy" -> "GoalWeightedCompletion"|>
|>;

$atpClausalMethodNames = Keys[$AtpClausalMethodDefaults];

$atpProcessMethodNames = {"VampireProcess", "EproverProcess", "TweeProcess"};

atpClausalMethodQ[name_String] := KeyExistsQ[$AtpClausalMethodDefaults, name]
atpClausalMethodQ[{name_String, ___Rule}] := KeyExistsQ[$AtpClausalMethodDefaults, name]
atpClausalMethodQ[_] := False

atpProcessMethodQ[name_String] := MemberQ[$atpProcessMethodNames, name]
atpProcessMethodQ[{name_String, ___Rule}] := MemberQ[$atpProcessMethodNames, name]
atpProcessMethodQ[_] := False

atpExpandClausalMethod["Clausal"] := "Clausal"
atpExpandClausalMethod[method : {"Clausal", ___Rule}] := method
atpExpandClausalMethod["CASC"] := "Clausal"
atpExpandClausalMethod[{"CASC", rules___Rule}] := {"Clausal", rules}
atpExpandClausalMethod[name_String] /; KeyExistsQ[$AtpClausalMethodDefaults, name] :=
    If[ $AtpClausalMethodDefaults[name] === <||>,
        "Clausal",
        Prepend[Normal[$AtpClausalMethodDefaults[name]], "Clausal"]
    ]
atpExpandClausalMethod[{name_String, rules___Rule}] /; KeyExistsQ[$AtpClausalMethodDefaults, name] := Module[
    {base = $AtpClausalMethodDefaults[name], overrides = Association[{rules}], sineKeys, merged},
    If[ name === "SInE",
        sineKeys = KeyTake[overrides, {"SineTolerance", "SineDepth", "SineGenerality"}];
        If[ Length[sineKeys] > 0 && ! KeyExistsQ[overrides, "AxiomRelevance"],
            overrides = KeyDrop[overrides, {"SineTolerance", "SineDepth", "SineGenerality"}];
            overrides["AxiomRelevance"] = Prepend[Normal[sineKeys], "SInE"];
        ]
    ];
    merged = Join[base, overrides];
    If[ Length[merged] === 0, "Clausal", Prepend[Normal[merged], "Clausal"]]
]
atpExpandClausalMethod[other_] := other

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
    "CounterSatisfiable" | "Satisfiable", "the prover found that the conjecture does not follow",
    "Timeout" | "ResourceOut", "the time limit was reached",
    "NoStatus", "the prover gave no status",
    _, "the prover returned SZS status " <> szs]

(* One FindProof run on TPTP problem text: <|"SZS", "Proof"|>. *)
atpClausalRunText[problem_String, tc_, fsr_] := Module[{bin = atpFindProofBinary[], file, args, run, out},
    If[ MissingQ[bin], Throw[atpFailure[TFindProof::noclausal], "TATPError"]];
    file = FileNameJoin[{$TemporaryDirectory, "thvm_clausal_" <> CreateUUID[] <> ".p"}];
    Export[file, problem, "Text"];
    args = Join[{bin, "--schedule", "--szs", "--proof", "--wall=" <> ToString[Max[1, Ceiling[tc]]]},
        If[fsr === Automatic, {}, {"--fol-fsr=" <> ToString[fsr]}], {file}];
    run = WithCleanup[
        atpRunLimited[args, tc + 10, False],
        Quiet[DeleteFile[file]]];
    out = run["Output"];
    <|"SZS" -> First[StringCases[out, "SZS status " ~~ s : WordCharacter .. :> s], If[TrueQ[run["TimedOut"]], "Timeout", "NoStatus"]],
      "Proof" -> First[StringCases[out, Shortest["% SZS output start" ~~ __ ~~ "% SZS output end" ~~ Except["\n"] ...]], ""]|>
]

$atpTptpSolveFn := $atpTptpSolveFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve",
    {"UTF8String", Real},
    LibraryDataType[ByteArray]
]];

$atpTptpSolveFsrFn := $atpTptpSolveFsrFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_fsr", {"UTF8String", Real, Integer}, LibraryDataType[ByteArray]
]];

$atpTptpSolveMepoFn := $atpTptpSolveMepoFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_mepo", {"UTF8String", Real, Integer, Integer}, LibraryDataType[ByteArray]
]];

$atpTptpSolveSineFn := $atpTptpSolveSineFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_sine", {"UTF8String", Real, Integer, Real, Integer, Integer}, LibraryDataType[ByteArray]
]];

$atpTptpSolveOptionsFn := $atpTptpSolveOptionsFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_options",
    {"UTF8String", Real, Integer, Integer, Real, Integer, Integer, Integer},
    LibraryDataType[ByteArray]
]];

$atpTptpSolveOrderingFn := $atpTptpSolveOrderingFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_ordering",
    {"UTF8String", Real, Integer, Integer, Real, Integer, Integer, Integer, Integer, Integer, Integer},
    LibraryDataType[ByteArray]
]];

$atpTptpSolveStrategyFn := $atpTptpSolveStrategyFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_strategy",
    {"UTF8String", Real, Integer, Integer, Real, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer},
    LibraryDataType[ByteArray]
]];

$atpTptpSolveExtendedFn := $atpTptpSolveExtendedFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_extended",
    {"UTF8String", Real, Integer, Integer, Real, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer},
    LibraryDataType[ByteArray]
]];

$atpTptpSolveCompletionFn := $atpTptpSolveCompletionFn = Quiet[WolframInstitute`THVMLink`Private`load[
    "thvm_wl_tptp_solve_completion",
    {"UTF8String", Real, Integer, Integer, Integer, Integer, Integer, Integer},
    LibraryDataType[ByteArray]
]];

$TPTPInProcess := MatchQ[$atpTptpSolveFn, _LibraryFunction]

atpTptpRunText[problem_String, tc_, fsr_, premiseLimit_ : 0, sine_ : None, sos_ : Automatic, order_ : None,
    strategy_ : None, extended_ : None] := Module[{out},
    If[! TrueQ[$TPTPInProcess], Throw[atpFailure[TFindProof::notptplink], "TATPError"]];
    out = Which[
        ListQ[extended],
            If[ ! MatchQ[$atpTptpSolveExtendedFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalorderlink], "TATPError"]
            ];
            $atpTptpSolveExtendedFn[
                problem,
                N[tc],
                Replace[fsr, Automatic -> 0],
                premiseLimit,
                Sequence @@ Replace[sine, None -> {0., 0, 0}],
                Switch[sos, Automatic, -1, False, 0, True, 1, "All", 2, "Passive", 3],
                Sequence @@ Replace[order, None -> {-1, -1, -1}],
                Sequence @@ Replace[strategy, None -> {1, -1, -1}],
                Sequence @@ extended
            ],
        ListQ[strategy] || sos === "Passive",
            If[ ! MatchQ[$atpTptpSolveStrategyFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalorderlink], "TATPError"]
            ];
            $atpTptpSolveStrategyFn[
                problem,
                N[tc],
                Replace[fsr, Automatic -> 0],
                premiseLimit,
                Sequence @@ Replace[sine, None -> {0., 0, 0}],
                Switch[sos, Automatic, -1, False, 0, True, 1, "All", 2, "Passive", 3],
                Sequence @@ Replace[order, None -> {-1, -1, -1}],
                Sequence @@ Replace[strategy, None -> {0, -1, -1}]
            ],
        ListQ[order] || sos === "All",
            If[ ! MatchQ[$atpTptpSolveOrderingFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalorderlink], "TATPError"]
            ];
            $atpTptpSolveOrderingFn[
                problem,
                N[tc],
                Replace[fsr, Automatic -> 0],
                premiseLimit,
                Sequence @@ Replace[sine, None -> {0., 0, 0}],
                Switch[sos, Automatic, -1, False, 0, True, 1, "All", 2],
                Sequence @@ Replace[order, None -> {-1, -1, -1}]
            ],
        sos =!= Automatic,
            If[ ! MatchQ[$atpTptpSolveOptionsFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalsoslink], "TATPError"]
            ];
            $atpTptpSolveOptionsFn[
                problem,
                N[tc],
                Replace[fsr, Automatic -> 0],
                premiseLimit,
                Sequence @@ Replace[sine, None -> {0., 0, 0}],
                Boole[sos]
            ],
        premiseLimit > 0,
            If[ ! MatchQ[$atpTptpSolveMepoFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalmepolink], "TATPError"]
            ];
            $atpTptpSolveMepoFn[problem, N[tc], Replace[fsr, Automatic -> 0], premiseLimit],
        ListQ[sine],
            If[ ! MatchQ[$atpTptpSolveSineFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalsinelink], "TATPError"]
            ];
            $atpTptpSolveSineFn[problem, N[tc], Replace[fsr, Automatic -> 0], Sequence @@ sine],
        fsr === Automatic || fsr === 0,
            $atpTptpSolveFn[problem, N[tc]],
        True,
            If[ ! MatchQ[$atpTptpSolveFsrFn, _LibraryFunction],
                Throw[atpFailure[TFindProof::clausalfsrlink], "TATPError"]
            ];
            $atpTptpSolveFsrFn[problem, N[tc], fsr]
    ];
    atpTptpDecodeResult[out]
]

atpTptpRunText[problem_String, tc_, config_Association] := Module[{seconds},
    If[ ! MatchQ[$atpTptpSolveCompletionFn, _LibraryFunction],
        Throw[atpFailure[TFindProof::completionlink], "TATPError"]
    ];
    seconds = N[Replace[tc, Automatic | Infinity -> 60]];
    If[ ! MatchQ[seconds, _Real] || ! TrueQ[0 <= seconds <= $MaxMachineNumber],
        Throw[atpFailure[TFindProof::completiontime], "TATPError"]
    ];
    atpTptpDecodeResult[$atpTptpSolveCompletionFn[problem, seconds, Sequence @@ config["Completion"]]]
]

atpTptpDecodeResult[result_] := Module[{out, split},
    If[ ! MatchQ[result, _ByteArray], Return[<|"SZS" -> "Error", "Proof" -> ""|>]];
    out = ByteArrayToString[result, "UTF-8"];
    split = First[StringPosition[out, "\n", 1], {0, 0}][[1]];
    If[ split < 2, Return[<|"SZS" -> "Error", "Proof" -> ""|>]];
    <|"SZS" -> StringTake[out, split - 1], "Proof" -> StringDrop[out, split]|>
]

(* A TPTP formula name: a single-quoted word or an alphanumeric one.  A proof's leaves cite the
   input's formulas as file(Path, Name). *)
$atpTptpName = "'(?:[^'\\\\]|\\\\.)*'|[A-Za-z0-9_]+";
atpTptpUnquote[n_String] := If[ StringStartsQ[n, "'"], StringReplace[StringTake[n, {2, -2}], "\\" ~~ c_ :> c], n]
atpClausalCited[proof_String] := With[
    {records = StringDelete[proof, RegularExpression[
        "(?ms)^(?:thf|tff|tcf)\\(\\s*(?:" <> $atpTptpName <> ")\\s*,\\s*type\\s*,.*?\\)\\.[ \\t]*$"
    ]]},
    DeleteDuplicates[atpTptpUnquote /@ StringCases[records,
        RegularExpression["file\\(\\s*(?:" <> $atpTptpName <> ")\\s*,\\s*(" <> $atpTptpName <> ")\\s*\\)"] -> "$1"]]
]

(* The problem's formulas as {name, role}, in the order written. *)
atpClausalRecords[text_String] := {atpTptpUnquote[#1], #2} & @@@ StringCases[text,
    RegularExpression["(?m)^\\s*(?:fof|cnf|tff|thf|tcf)\\s*\\(\\s*(" <> $atpTptpName <> ")\\s*,\\s*([a-z_]+)"] -> {"$1", "$2"}]

(* The premises a proof of the problem cites, by name: the problem's own in the order written,
   then those of included files in the order cited. *)
atpClausalUsedNames[text_String, proof_String] := Module[{cited = atpClausalCited[proof], recs, own, goals},
    recs = atpClausalRecords[text];
    goals = Cases[recs, {n_, "conjecture" | "negated_conjecture"} :> n];
    own = DeleteDuplicates[Cases[recs, {n_, Except["conjecture" | "negated_conjecture" | "type"]} :> n]];
    Join[Select[own, MemberQ[cited, #] &], Select[cited, ! MemberQ[own, #] && ! MemberQ[goals, #] &]]
]

(* --- "ProofSteps" ---
   A TSTP proof as a list of steps <|"Name", "Role", "Formula", "Inference", "Parents", "Bindings",
   "Certificate"|>, one per record in the order written.  The formulas, and the terms of bindings
   and certificates, are read into the shape Wolfram`Parser`TPTPImport gives a problem (a String
   head for each symbol, numbers as 0-ary String heads, variables as Global` patterns, And, Or, Not,
   Implies, Equivalent, Xor, Equal, Unequal, ForAll and Exists), but with each name as written, the
   outer quantifier kept, a bound variable's sort kept as Typed[X_, "sort"], and a formula held in
   HoldForm, so that nothing in it evaluates (X = X stays an equation); text it cannot read, and a
   type declaration, stays TPTP text.  The annotations: "Inference" is the rule of
   inference(rule, info, parents), "file" for a leaf (whose "Parents" is the problem's formula
   name), and for introduced(type, info) the first word of the info (arithmetic_lemma, trichotomy,
   definition, ...); "Bindings" the info's or a single parent's bind(X, t) by variable name as written; "Certificate"
   the steps of an arithmetic lemma's certificate([...]), or None
   (docs/ATP/typed_first_order.md). *)

(* The records of TSTP text, each starting a line: {language, the text inside its parentheses}. *)
atpTstpRecords[text_String] := StringCases[text,
    RegularExpression["(?ms)^(tff|fof|cnf|thf|tcf)\\((.*?)\\)\\.[ \\t]*$"] :> {"$1", "$2"}]

(* A token of TPTP text: a quoted word or string, a bracket, comma or colon, or a run of anything
   else but space. *)
$atpTstpToken = "'(?:[^'\\\\]|\\\\.)*'|\"(?:[^\"\\\\]|\\\\.)*\"|[()\\[\\],:]|[^'\"()\\[\\],:\\s]+";
$atpTstpNumber = "[-+]?[0-9]+(?:/[0-9]+|\\.[0-9]+(?:[eE][-+]?[0-9]+)?|[eE][-+]?[0-9]+)?";

(* A token of a formula: a quoted word or distinct object, a connective (the longest first), a
   number, a word, or any other character, which no formula has. *)
$atpTffToken = RegularExpression["'(?:[^'\\\\]|\\\\.)*'|\"(?:[^\"\\\\]|\\\\.)*\"|<=>|<~>|=>|<=|~\\||~&|!=|!>|\\?\\*|-->|" <>
    $atpTstpNumber <> "|\\$?\\$?[A-Za-z][A-Za-z0-9_]*|\\S"];

(* The pieces of s between its top-level commas. *)
atpTstpSplit[s_String] := Module[{spans, depth = 0, cuts = {}},
    spans = StringPosition[s, RegularExpression[$atpTstpToken], Overlaps -> False];
    Do[
        Switch[StringTake[s, sp], "(" | "[", depth++, ")" | "]", depth--, ",", If[ depth == 0, AppendTo[cuts, sp[[1]]]]],
        {sp, spans}];
    StringTrim /@ MapThread[StringTake[s, {#1 + 1, #2 - 1}] &, {Prepend[cuts, 0], Append[cuts, StringLength[s] + 1]}]
]

atpTstpNumber[w_String] := Which[
    StringMatchQ[w, RegularExpression["[-+]?[0-9]+"]], If[ StringStartsQ[w, "-"], -1, 1] * FromDigits[StringDelete[w, "-" | "+"]],
    StringContainsQ[w, "/"], Divide @@ (atpTstpNumber /@ StringSplit[w, "/"]),
    True, ToExpression[StringReplace[w, "e" | "E" -> "*^"]]]

(* A variable as TPTPImport writes it: the pattern X_ of Global`X, its underscores dropped. *)
atpTstpVar[v_String] := ToExpression["Global`" <> StringJoin[Capitalize /@ StringSplit[v, "_"]], InputForm,
    Function[x, Pattern[x, Blank[]], HoldAll]]

atpTstpConn["<=>", a_, b_] := Inactive[Equivalent][a, b]
atpTstpConn["=>", a_, b_] := Inactive[Implies][a, b]
atpTstpConn["<=", a_, b_] := Inactive[Implies][b, a]
atpTstpConn["<~>", a_, b_] := Inactive[Xor][a, b]
atpTstpConn["~|", a_, b_] := Inactive[Not][Inactive[Or][a, b]]
atpTstpConn["~&", a_, b_] := Inactive[Not][Inactive[And][a, b]]

atpTstpQuant["!" | "!>", vs_, b_] := Inactive[ForAll][vs, b]
atpTstpQuant["?" | "?*", vs_, b_] := Inactive[Exists][vs, b]

(* A formula read and held, a term read, or the text itself when it is none. *)
atpTstpFormula[s_String] := Replace[atpTstpRead[s], e : Except[_String] :> (HoldForm[e] /. Inactive[h_] :> h)]
atpTstpTerm[s_String] := Replace[atpTstpRead[s], e : Except[_String] :> (e /. Inactive[h_] :> h)]

(* A TPTP formula or term (fof, tff or cnf; the arguments of a symbol may be formulas too) read with
   Inactive connectives, or the text itself when it is none. *)
atpTstpRead[s_String] := Module[{toks, n, k = 1, fail, peek, next, expect, logic, unit, atom, term, args, vars},
    toks = StringCases[s, $atpTffToken];
    (* Keep applications and lambda terms as source without creating partial pattern variables. *)
    If[ ! FreeQ[toks, "@" | "^"], Return[s]];
    n = Length[toks];
    fail[] := Throw[s, atpTstpRead];
    peek[] := If[ k <= n, toks[[k]], ""];
    next[] := If[ k <= n, toks[[k++]], fail[]];
    expect[t_] := If[ next[] =!= t, fail[]];
    logic[] := Module[{a, op, xs},
        a = unit[];
        op = peek[];
        Switch[op,
            "&" | "|",
                xs = {a};
                While[ peek[] === op, k++; AppendTo[xs, unit[]]];
                If[ op === "&", Inactive[And] @@ xs, Inactive[Or] @@ xs],
            "<=>" | "=>" | "<=" | "<~>" | "~|" | "~&",
                k++;
                atpTstpConn[op, a, unit[]],
            _, a]];
    unit[] := With[{t = peek[]},
        Switch[t,
            "~", k++; Inactive[Not][unit[]],
            "!" | "?" | "!>" | "?*", k++; With[{vs = vars[]}, expect[":"]; atpTstpQuant[t, vs, unit[]]],
            "(", k++; With[{f = logic[]}, expect[")"]; f],
            _, atom[]]];
    atom[] := With[{a = term[]},
        Switch[peek[],
            "=", k++; Inactive[Equal][a, term[]],
            "!=", k++; Inactive[Unequal][a, term[]],
            _, a]];
    term[] := With[{t = next[]},
        Which[
            t === "[", args["]"],
            t === "$true", True,
            t === "$false", False,
            StringMatchQ[t, RegularExpression["[A-Z][A-Za-z0-9_]*"]], atpTstpVar[t],
            StringMatchQ[t, RegularExpression[$atpTstpNumber]] || StringStartsQ[t, "\""], t[],
            StringMatchQ[t, RegularExpression["'.*'|\\$?\\$?[a-z][A-Za-z0-9_]*"]],
                With[{f = atpTptpUnquote[t]}, If[ peek[] === "(", k++; f @@ args[")"], f[]]],
            True, fail[]]];
    args[close_] := Module[{xs = {logic[]}},
        While[ peek[] === ",", k++; AppendTo[xs, logic[]]];
        expect[close];
        xs];
    (* [X, Y: t, ...], a sorted variable as Typed[X_, "t"] *)
    vars[] := Module[{xs = {}, x, d, j},
        expect["["];
        While[ True,
            x = With[{v = next[]}, If[ StringMatchQ[v, RegularExpression["[A-Z][A-Za-z0-9_]*"]], atpTstpVar[v], fail[]]];
            If[ peek[] === ":",
                k++;
                d = 0;
                j = k;
                While[ k <= n && ! (d == 0 && MemberQ[{",", "]"}, peek[]]),
                    Switch[peek[], "(" | "[", d++, ")" | "]", d--];
                    k++];
                x = Inactive[Typed][x, StringJoin[toks[[j ;; k - 1]]]]];
            AppendTo[xs, x];
            Switch[next[], ",", Null, "]", Break[], _, fail[]]];
        xs];
    Catch[With[{f = logic[]}, If[ k <= n, s, f]], atpTstpRead]
]

(* A general term (an annotation) read: word(args) as "word"[args], [a, ...] as a List, a:b as
   a -> b, a number as a number, a word as a String, and the TPTP term in $fot(t) and in
   bind(X, t) read as a formula's terms are. *)
atpTstpGeneral[s_String] := Module[{spans, toks, n, k = 1, peek, gterm, gdata, gseq, rawTerm},
    spans = StringPosition[s, RegularExpression[$atpTstpToken], Overlaps -> False];
    toks = StringTake[s, spans];
    n = Length[toks];
    peek[] := If[ k <= n, toks[[k]], ""];
    (* the text from token k to the comma or closing bracket at its own depth *)
    rawTerm[] := Module[{d = 0, j = k, t},
        While[j <= n && ! (d == 0 && MemberQ[{",", ")", "]"}, toks[[j]]]),
            Switch[toks[[j]], "(" | "[", d++, ")" | "]", d--];
            j++];
        t = If[ j > k, StringTake[s, {spans[[k, 1]], spans[[j - 1, 2]]}], ""];
        k = j;
        atpTstpTerm[t]];
    gseq[close_] := Module[{xs = {}},
        If[ peek[] =!= close, AppendTo[xs, gterm[]]; While[peek[] === ",", k++; AppendTo[xs, gterm[]]]];
        k++;
        xs];
    gterm[] := With[{d = gdata[]}, If[ peek[] === ":", k++; d -> gterm[], d]];
    gdata[] := With[{w = peek[]},
        k++;
        Which[
            w === "[", gseq["]"],
            StringMatchQ[w, RegularExpression[$atpTstpNumber]], atpTstpNumber[w],
            peek[] =!= "(", atpTptpUnquote[w],
            MemberQ[{"$fot", "$fof", "$cnf", "$tff", "$thf"}, w], k++; With[{t = rawTerm[]}, k++; t],
            w === "bind",
                k++;
                With[{x = gterm[]},
                    k++;
                    With[{t = If[ peek[] === "$thf", gdata[], rawTerm[]]},
                        k++;
                        "bind"[x, t]
                    ]
                ],
            True, k++; atpTptpUnquote[w] @@ gseq[")"]]];
    gterm[]
]

atpTstpComb[xs_List] := Association[Cases[xs, (h_String -> m_) :> h -> m]]

atpTstpCertStep[s_] := Replace[s, {
    "cut"[c_, xs_List, d_] :> <|"Step" -> "cut", "Name" -> c, "Combination" -> atpTstpComb[xs], "Denominator" -> d|>,
    "rounding"[r_, xs_List, d_] :> <|"Step" -> "rounding", "Name" -> r, "Combination" -> atpTstpComb[xs], "Denominator" -> d|>,
    "product"[p_, a_, b_] :> <|"Step" -> "product", "Name" -> p, "Factors" -> {a, b}|>,
    "square"[q_, t_] :> <|"Step" -> "square", "Name" -> q, "Term" -> t|>,
    "sum"[xs_List, c_] :> <|"Step" -> "sum", "Combination" -> atpTstpComb[xs], "Constant" -> c|>,
    "identity"[h_] :> <|"Step" -> "identity", "Hypothesis" -> h|>,
    "complementary"[h_, g_] :> <|"Step" -> "complementary", "Hypotheses" -> {h, g}|>}]

(* A record's step; a type declaration's formula stays text. *)
atpTstpStep[{lang_String, inside_String}] := Module[{f = atpTstpSplit[inside], src, inf, parents, info},
    src = If[ Length[f] >= 4, atpTstpGeneral[f[[4]]], None];
    {inf, parents, info} = Replace[src, {
        None :> {None, {}, {}},
        "inference"[rule_, i_List, {Rule[parent_String, bs : {"bind"[_String, _] ..}]}] :>
            {rule, {parent}, Join[i, bs]},
        "inference"[rule_, i_List, ps_List] :> {rule, Replace[ps, "file"[_, name_, ___] :> name, {1}], i},
        "introduced"[type_, i_List, ___] :> {First[Select[i, StringQ], type], {}, i},
        "introduced"[type_] :> {type, {}, {}},
        "file"[_, name_, ___] :> {"file", {name}, {}},
        "file"[_] :> {"file", {}, {}},
        other_ :> {Missing["Unknown", other], {}, {}}}];
    <|"Name" -> atpTptpUnquote[First[f]],
      "Role" -> f[[2]],
      "Formula" -> If[ f[[2]] === "type", f[[3]], atpTstpFormula[f[[3]]]],
      "Inference" -> inf,
      "Parents" -> parents,
      "Bindings" -> Association[Cases[info, "bind"[x_String, t_] :> x -> t]],
      "Certificate" -> FirstCase[info, "certificate"[steps_List] :> atpTstpCertStep /@ steps, None]|>
]

atpProofSteps[proof_String] := atpTstpStep /@ atpTstpRecords[proof]

(* The proof's leaves cite the input formulas by their generated names. *)
atpClausalCited[r_] :=
    Append[r, "Cited" -> Union[ToExpression /@ StringCases[r["Proof"], RegularExpression["file\\([^,()]*,\\s*ax(\\d+)\\s*\\)"] -> "$1"]]]

atpClausalRun[conjecture_, axioms_List, tc_, fsr_, limit_, sine_, sos_, order_, strategy_ : None, extended_ : None,
    forceInProcess_ : False] := With[
    {problem = atpClausalProblem[conjecture, axioms]},
    atpClausalCited @ If[ TrueQ[forceInProcess] || limit > 0 || ListQ[sine] || sos =!= Automatic || ListQ[order] || ListQ[strategy] || ListQ[extended],
        atpTptpRunText[problem, tc, fsr, limit, sine, sos, order, strategy, extended],
        atpClausalRunText[problem, tc, fsr]
    ]
]

atpClausalRun[conjecture_, axioms_List, tc_, config_Association] :=
    atpClausalCited[atpTptpRunText[atpClausalProblem[conjecture, axioms], tc, config]]

atpClausalValue[r_, axioms_List, "Status"] := atpClausalStatus[r["SZS"]];
atpClausalValue[r_, axioms_List, "UsedAxioms"] := If[ atpClausalStatus[r["SZS"]] === "Proved",
    axioms[[Select[r["Cited"], 1 <= # <= Length[axioms] &]]],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalValue[r_, axioms_List, "TPTP"] := If[ r["Proof"] =!= "", r["Proof"],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalValue[r_, axioms_List, "ProofSteps", ___] := If[ r["Proof"] =!= "", atpProofSteps[r["Proof"]],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalValue[r_, axioms_List, "TProofObject", conjecture_ : None] := If[
    r["Proof"] =!= "" || MemberQ[{"Satisfiable", "CounterSatisfiable"}, r["SZS"]],
    atpTstpToTProofObject[
        Replace[r["SZS"], "NoStatus" -> "Error"],
        r["Proof"],
        "",
        <|
            "Theorem" -> conjecture,
            "Axioms" -> axioms,
            "UsedAxioms" -> If[ atpClausalStatus[r["SZS"]] === "Proved",
                axioms[[Select[Lookup[r, "Cited", {}], 1 <= # <= Length[axioms] &]]],
                {}
            ]
        |>
    ],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];

(* TPTP input answers in TPTP's terms: "Status" is the SZS word (Error when the prover gave none),
   "UsedAxioms" the cited formulas' names. *)
atpClausalTextValue[r_, text_, "Status"] := Replace[r["SZS"], "NoStatus" -> "Error"];
atpClausalTextValue[r_, text_, "UsedAxioms"] := If[ atpClausalStatus[r["SZS"]] === "Proved",
    atpClausalUsedNames[text, r["Proof"]],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];
atpClausalTextValue[r_, text_, "TPTP"] := atpClausalValue[r, {}, "TPTP"];
atpClausalTextValue[r_, text_, "ProofSteps"] := atpClausalValue[r, {}, "ProofSteps"];
atpClausalTextValue[r_, text_, "TProofObject"] := If[
    r["Proof"] =!= "" || MemberQ[{"Satisfiable", "CounterSatisfiable"}, r["SZS"]],
    atpTstpToTProofObject[Replace[r["SZS"], "NoStatus" -> "Error"], r["Proof"], text],
    atpOutcome[TFindProof::noproof, atpClausalReason[r["SZS"]]]];

atpClausalIndexedOption[method_, key_, values_List] := With[
    {option = atpMethodSubopt[method, key, Automatic]},
    If[ option === Automatic, -1,
        With[{position = FirstPosition[values, candidate_ /; candidate === option, Missing["NotFound"], {1}, Heads -> False]},
            If[ MissingQ[position] || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, key, option], "TATPError"],
                First[position] - 1
            ]
        ]
    ]
]

atpShortenProofMode[method_] := With[{value = atpMethodSubopt[method, "ShortenProof", Automatic]},
    If[ value =!= Automatic && (! BooleanQ[value] || ! MatchQ[method, {"Clausal", ___Rule}]),
        Throw[atpFailure[TFindProof::clausalorder, "ShortenProof", value], "TATPError"]
    ];
    Switch[value, Automatic, 0, True, 1, False, 2]
]

$atpCompletionKeys = {"Strategy", "GoalWeightMode", "NonGoalWeight", "LRS", "GoalConeRequired", "SInE", "ShortenProof"};

atpCompletionMethodQ[method_] := atpMethodSubopt[method, "Strategy", Automatic] === "GoalWeightedCompletion"

atpCompletionArguments[method_, maxSteps_] := Module[{rules, keys, steps, mode, weight, flags},
    If[ ! MatchQ[method, {"Clausal", ___Rule}],
        Throw[atpFailure[TFindProof::completionopts, method], "TATPError"]
    ];
    rules = Rest[method];
    keys = First /@ rules;
    If[ ! DuplicateFreeQ[keys] || ! SubsetQ[$atpCompletionKeys, keys],
        Throw[atpFailure[TFindProof::completionopts, rules], "TATPError"]
    ];
    steps = Replace[maxSteps, Automatic -> 500000];
    mode = atpMethodSubopt[method, "GoalWeightMode", 1];
    weight = atpMethodSubopt[method, "NonGoalWeight", 4];
    flags = atpMethodSubopt[method, #, True] & /@ {"LRS", "GoalConeRequired", "SInE"};
    Scan[Function[triple,
        If[ ! TrueQ[Last[triple]], Throw[atpFailure[TFindProof::clausalorder, First[triple], triple[[2]]], "TATPError"]]
    ], {{MaxSteps, steps, IntegerQ[steps] && 1 <= steps <= 4294967295},
        {"GoalWeightMode", mode, MemberQ[{0, 1, 2}, mode]},
        {"NonGoalWeight", weight, IntegerQ[weight] && 2 <= weight <= 4294967295}}];
    MapThread[Function[{key, value},
        If[ ! BooleanQ[value], Throw[atpFailure[TFindProof::clausalorder, key, value], "TATPError"]]
    ], {{"LRS", "GoalConeRequired", "SInE"}, flags}];
    mode = BitOr[mode, BitShiftLeft[atpShortenProofMode[method], 32]];
    {<|"Completion" -> Join[{steps, mode, weight}, Boole /@ flags]|>}
]

atpClausalArguments[method_, maxSteps_] /; atpCompletionMethodQ[method] := atpCompletionArguments[method, maxSteps]

atpClausalArguments[method_, _] := Module[{
    fsr, sos, order, relevance, mepo, sine = None, limit, strategy,
    unfold, lrs, loop, bsr, urr, der, br, revPol, kws, ageQueue, nwc, fdMode, bdMode, fgj, sac, tgt, cond, bce, goalTier, s2a, slsq, sineInc, arithAx, sortEnc, nm,
    awr, flags = 0, clausalFlags = 0, awrAge = 0, awrWt = 0, extended = None, args
},
    fsr = Switch[atpMethodSubopt[method, "ForwardSubsumptionResolution", Automatic],
        Automatic, Automatic, False, 0, True, 1, "Discount", 2,
        _, Throw[atpFailure[TFindProof::clausalfsr], "TATPError"]
    ];
    sos = atpMethodSubopt[method, "SetOfSupport", Automatic];
    If[ sos =!= Automatic &&
        ((! BooleanQ[sos] && ! MemberQ[{"All", "Passive"}, sos]) || Replace[method, {name_, ___} :> name] =!= "Clausal"),
        Throw[atpFailure[TFindProof::clausalsos], "TATPError"]
    ];
    relevance = atpMethodSubopt[method, "AxiomRelevance", None];
    mepo = relevance === "MePo";
    If[ relevance === "SInE" || MatchQ[relevance, {"SInE", ___}],
        sine = atpNormRelevance[relevance];
        If[ ! MatchQ[sine, {"SInE", _Association}], Throw[atpFailure[TFindProof::sineopts], "TATPError"]];
        sine = atpSineArguments[Last[sine]];
        If[ FailureQ[sine], Throw[sine, "TATPError"]];
    ];
    limit = atpMethodSubopt[method, "PremiseLimit", Automatic];
    If[ limit =!= Automatic && (! mepo || ! IntegerQ[limit] || ! (1 <= limit <= 4294967295)),
        Throw[atpFailure[TFindProof::clausalpremiselimit], "TATPError"]
    ];
    order = {
        atpClausalIndexedOption[method, "Ordering", {"KBO", "LPO"}],
        atpClausalIndexedOption[method, "SymbolPrecedence", {"Occurrence", "Frequency", "ReverseFrequency", "Arity", "ReverseArity"}],
        atpClausalIndexedOption[method, "SymbolPrecedenceBoost", {None, "Goal", "Units", "GoalThenUnits"}]
    };
    strategy = {
        atpClausalIndexedOption[method, "Strategy", {Automatic, "Resolution", "GoalPredicates", "Superposition", "FiniteModel"}],
        atpClausalIndexedOption[method, "LiteralSelection", {
            None, "Negative", "Positive", "LargestNegative",
            "LargestNegativeEquality", "Largest", "MaximalNegative", "AllNegativeLargest",
            "LargestNegativePreference", "MaximalComplex", "MaximalSize"
        }],
        atpClausalIndexedOption[method, "AVATAR", {False, True, "Goal"}]
    };
    unfold = atpMethodSubopt[method, "DefinitionUnfolding", Automatic];
    If[ unfold =!= Automatic,
        If[ ! BooleanQ[unfold] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "DefinitionUnfolding", unfold], "TATPError"]
        ];
        If[ TrueQ[unfold], flags = BitOr[flags, 1]];
    ];
    lrs = atpMethodSubopt[method, "LimitedResourceStrategy", Automatic];
    If[ lrs =!= Automatic,
        If[ ! BooleanQ[lrs] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "LimitedResourceStrategy", lrs], "TATPError"]
        ];
        If[ TrueQ[lrs], flags = BitOr[flags, 2]];
    ];
    loop = atpMethodSubopt[method, "SaturationLoop", Automatic];
    If[ loop =!= Automatic,
        If[ ! MemberQ[{"Otter", "Discount"}, loop] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "SaturationLoop", loop], "TATPError"]
        ];
        flags = BitOr[flags, If[loop === "Discount", 12, 4]];
    ];
    bsr = atpMethodSubopt[method, "BackwardSubsumptionResolution", Automatic];
    If[ bsr =!= Automatic,
        If[ ! BooleanQ[bsr] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "BackwardSubsumptionResolution", bsr], "TATPError"]
        ];
        If[ TrueQ[bsr], flags = BitOr[flags, 16]];
    ];
    urr = atpMethodSubopt[method, "UnitResultingResolution", Automatic];
    If[ urr =!= Automatic,
        With[{u = Switch[urr, False, 0, "EmptyClauseOnly", 1, True, 2, _, -1]},
            If[ u < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "UnitResultingResolution", urr], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[u, 5]];
        ];
    ];
    der = atpMethodSubopt[method, "DestructiveEqualityResolution", Automatic];
    If[ der =!= Automatic,
        If[ ! BooleanQ[der] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "DestructiveEqualityResolution", der], "TATPError"]
        ];
        If[ TrueQ[der], flags = BitOr[flags, 128]];
    ];
    br = atpMethodSubopt[method, "BinaryResolution", Automatic];
    If[ br =!= Automatic,
        If[ ! BooleanQ[br] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "BinaryResolution", br], "TATPError"]
        ];
        If[ ! TrueQ[br], flags = BitOr[flags, 256]];
    ];
    revPol = atpMethodSubopt[method, "ReversePolarity", Automatic];
    If[ revPol =!= Automatic,
        If[ ! BooleanQ[revPol] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "ReversePolarity", revPol], "TATPError"]
        ];
        If[ TrueQ[revPol], flags = BitOr[flags, 512]];
    ];
    kws = atpMethodSubopt[method, "KBOWeightScheme", Automatic];
    If[ kws =!= Automatic,
        With[{k = Switch[kws, "Constant", 0, "Arity", 1, "InverseArity", 2, "AritySquared", 3, "Precedence", 4, _, -1]},
            If[ k < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "KBOWeightScheme", kws], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[k, 10]];
        ];
    ];
    ageQueue = atpMethodSubopt[method, "AgeQueue", Automatic];
    If[ ageQueue =!= Automatic,
        If[ ! MemberQ[{"FIFO", "DerivationDepth"}, ageQueue] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "AgeQueue", ageQueue], "TATPError"]
        ];
        If[ ageQueue === "DerivationDepth", flags = BitOr[flags, 8192]];
    ];
    nwc = atpMethodSubopt[method, "NonGoalWeightCoefficient", Automatic];
    If[ nwc =!= Automatic,
        With[{v = If[NumericQ[nwc], Quiet[Check[N[nwc], Indeterminate]], Indeterminate]},
            If[ ! MatchQ[v, _Real] || ! TrueQ[0.1 <= v <= 400.] || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "NonGoalWeightCoefficient", nwc], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[Round[10. v], 14]];
        ];
    ];
    fdMode = atpMethodSubopt[method, "ForwardDemodulation", Automatic];
    If[ fdMode =!= Automatic,
        With[{m = Switch[fdMode, "All" | True, 0, "Preordered", 1, "Off" | False | None, 2, _, -1]},
            If[ m < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "ForwardDemodulation", fdMode], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[m, 26]];
        ];
    ];
    bdMode = atpMethodSubopt[method, "BackwardDemodulation", Automatic];
    If[ bdMode =!= Automatic,
        With[{m = Switch[bdMode, "All" | True, 0, "Preordered", 1, "Off" | False | None, 2, _, -1]},
            If[ m < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "BackwardDemodulation", bdMode], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[m, 28]];
        ];
    ];
    sac = atpMethodSubopt[method, "SplitAtActivation", Automatic];
    If[ sac =!= Automatic,
        If[ ! BooleanQ[sac] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "SplitAtActivation", sac], "TATPError"]
        ];
        If[ TrueQ[sac], flags = BitOr[flags, BitShiftLeft[1, 30]]];
    ];
    tgt = atpMethodSubopt[method, "GoalSubtermDefinitions", Automatic];
    If[ tgt =!= Automatic,
        If[ ! BooleanQ[tgt] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "GoalSubtermDefinitions", tgt], "TATPError"]
        ];
        If[ TrueQ[tgt], flags = BitOr[flags, BitShiftLeft[1, 31]]];
    ];
    cond = atpMethodSubopt[method, "Condensation", Automatic];
    If[ cond =!= Automatic,
        If[ ! BooleanQ[cond] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "Condensation", cond], "TATPError"]
        ];
        If[ TrueQ[cond], flags = BitOr[flags, BitShiftLeft[1, 36]]];
    ];
    bce = atpMethodSubopt[method, "BlockedClauseElimination", Automatic];
    If[ bce =!= Automatic,
        If[ ! BooleanQ[bce] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "BlockedClauseElimination", bce], "TATPError"]
        ];
        If[ TrueQ[bce], flags = BitOr[flags, BitShiftLeft[1, 62]]];
    ];
    goalTier = atpMethodSubopt[method, "GoalTier", Automatic];
    If[ goalTier =!= Automatic,
        If[ ! BooleanQ[goalTier] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "GoalTier", goalTier], "TATPError"]
        ];
        flags = BitOr[flags, BitShiftLeft[If[TrueQ[goalTier], 2, 1], 38]];
    ];
    s2a = atpMethodSubopt[method, "SInEToAge", Automatic];
    If[ s2a =!= Automatic,
        With[{c = Switch[s2a, False | None, 0, True, 1, _Integer /; 0 <= s2a <= 255, s2a, _, -1]},
            If[ c < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "SInEToAge", s2a], "TATPError"]
            ];
            If[ c > 0, flags = BitOr[flags, BitShiftLeft[c, 40]]];
        ];
    ];
    slsq = atpMethodSubopt[method, "SInESplitCutoff", Automatic];
    If[ slsq =!= Automatic,
        With[{c = Switch[slsq, False | None, 0, _Integer /; 0 <= slsq <= 255, slsq, _, -1]},
            If[ c < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "SInESplitCutoff", slsq], "TATPError"]
            ];
            If[ c > 0, flags = BitOr[flags, BitShiftLeft[c, 48]]];
        ];
    ];
    clausalFlags = flags;
    sineInc = atpMethodSubopt[method, "FormulaSInEIncluded", Automatic];
    If[ sineInc =!= Automatic,
        If[ ! BooleanQ[sineInc] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "FormulaSInEIncluded", sineInc], "TATPError"]
        ];
        If[ TrueQ[sineInc], flags = BitOr[flags, BitShiftLeft[1, 37]]];
    ];
    arithAx = atpMethodSubopt[method, "ArithmeticAxioms", Automatic];
    If[ arithAx =!= Automatic,
        With[{m = Switch[arithAx, "All", 0, "Order", 1, None | False, 2, _, -1]},
            If[ m < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "ArithmeticAxioms", arithAx], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[m, 32]];
        ];
    ];
    sortEnc = atpMethodSubopt[method, "SortEncoding", Automatic];
    If[ sortEnc =!= Automatic,
        With[{m = Switch[sortEnc, "Tags", 0, "Guards", 1, "Native", 2, _, -1]},
            If[ m < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "SortEncoding", sortEnc], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[m, 34]];
        ];
    ];
    nm = atpMethodSubopt[method, "NamingThreshold", Automatic];
    If[ nm =!= Automatic,
        With[{m = Switch[nm, False | None | 0, 63, _Integer /; 1 <= nm <= 62, nm, _, -1]},
            If[ m < 0 || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "NamingThreshold", nm], "TATPError"]
            ];
            flags = BitOr[flags, BitShiftLeft[m, 56]];
        ];
    ];
    awr = atpMethodSubopt[method, "AgeWeightRatio", Automatic];
    If[ awr =!= Automatic,
        If[ ! MatchQ[awr, {a_Integer, w_Integer} /; 0 <= a <= 4294967295 && 0 <= w <= 4294967295 && (a > 0 || w > 0)] ||
            Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "AgeWeightRatio", awr], "TATPError"]
        ];
        {awrAge, awrWt} = awr;
    ];
    fgj = atpMethodSubopt[method, "ForwardGroundJoinability", Automatic];
    If[ fgj =!= Automatic,
        If[ ! BooleanQ[fgj] || Replace[method, {name_, ___} :> name] =!= "Clausal",
            Throw[atpFailure[TFindProof::clausalorder, "ForwardGroundJoinability", fgj], "TATPError"]
        ];
        If[ TrueQ[fgj], awrAge = BitOr[awrAge, BitShiftLeft[1, 32]]];
    ];
    With[{thfComp = atpMethodSubopt[method, "THFComprehension", Automatic]},
        If[ thfComp =!= Automatic,
            If[ ! BooleanQ[thfComp] || Replace[method, {name_, ___} :> name] =!= "Clausal",
                Throw[atpFailure[TFindProof::clausalorder, "THFComprehension", thfComp], "TATPError"]
            ];
            If[ TrueQ[thfComp], awrAge = BitOr[awrAge, BitShiftLeft[1, 33]]];
        ]
    ];
    (* Bits 34 and 35 affect only proof output. Keep the portfolio when no search settings change. *)
    awrAge = BitOr[awrAge, BitShiftLeft[atpShortenProofMode[method], 34]];
    If[ flags =!= 0 || awrAge > 0 || awrWt > 0,
        extended = {flags, awrAge, awrWt}
    ];
    If[ First[strategy] === 2 && ! MemberQ[{Automatic, None}, relevance],
        Throw[atpFailure[TFindProof::clausalstrategyrelevance], "TATPError"]
    ];
    args = {fsr, If[mepo, Replace[limit, Automatic -> 32], 0], sine, sos, Replace[order, {-1, -1, -1} -> None]};
    Which[
        ListQ[extended],
            With[{s = If[clausalFlags =!= 0 || BitAnd[awrAge, BitShiftLeft[1, 33] - 1] > 0 || awrWt > 0 || strategy =!= {-1, -1, -1},
                    ReplacePart[strategy, 1 -> Max[1, First[strategy]]],
                    {0, -1, -1}
                ]},
                Join[args, {s, extended}]
            ],
        strategy =!= {-1, -1, -1},
            Append[args, ReplacePart[strategy, 1 -> Max[1, First[strategy]]]],
        True,
            args
    ]
]

atpClausalStageMethodQ["Clausal"] := True
atpClausalStageMethodQ[method : {"Clausal", ___Rule}] /; atpCompletionMethodQ[method] := True
atpClausalStageMethodQ[method : {"Clausal", rules___Rule}] := With[
    {keys = First /@ {rules}},
    DuplicateFreeQ[keys] && SubsetQ[{
        "AxiomRelevance", "PremiseLimit", "ForwardSubsumptionResolution", "SetOfSupport",
        "Ordering", "SymbolPrecedence", "SymbolPrecedenceBoost", "Strategy", "LiteralSelection", "AVATAR",
        "DefinitionUnfolding", "LimitedResourceStrategy", "SaturationLoop", "AgeWeightRatio",
        "BackwardSubsumptionResolution", "UnitResultingResolution", "DestructiveEqualityResolution",
        "BinaryResolution", "ReversePolarity", "KBOWeightScheme", "AgeQueue",
        "NonGoalWeightCoefficient", "ForwardDemodulation", "BackwardDemodulation", "ForwardGroundJoinability",
        "THFComprehension", "ShortenProof",
        "SplitAtActivation", "GoalSubtermDefinitions", "Condensation", "BlockedClauseElimination", "GoalTier",
        "SInEToAge", "SInESplitCutoff", "FormulaSInEIncluded",
        "ArithmeticAxioms", "SortEncoding", "NamingThreshold"
    }, keys] && MatchQ[atpMethodSubopt[method, "AxiomRelevance", None],
        None | Automatic | "MePo" | "SInE" | {"SInE", ___}]
]
atpClausalStageMethodQ[method_] /; atpClausalMethodQ[method] := atpClausalStageMethodQ[atpExpandClausalMethod[method]]
atpClausalStageMethodQ[_] := False

atpClausalPlan[method_, plan_, maxSteps_] := (
    If[ ! MatchQ[method, {"Clausal", "SearchSchedule" -> _}] || ! MatchQ[plan, {{_, _} ..}],
        Throw[atpFailure[TFindProof::clausalschedule], "TATPError"]
    ];
    Function[stage,
        With[{cap = First[stage], stageMethod = Last[stage]},
            With[{seconds = If[cap === All, Infinity, N[cap]]},
                If[ ! (cap === All || MatchQ[seconds, _Real] && TrueQ[0 < seconds <= $MaxMachineNumber]) ||
                    ! atpClausalStageMethodQ[stageMethod],
                    Throw[atpFailure[TFindProof::clausalschedule], "TATPError"]
                ];
                {seconds, atpClausalArguments[atpExpandClausalMethod[stageMethod], maxSteps]}
            ]
        ]
    ] /@ plan
)

atpClausalSearchSchedule[run_, deadline_, stages_List] := Module[
    {timeout = <|"SZS" -> "Timeout", "Proof" -> ""|>, retry = True, remaining, result},
    Do[
        remaining = deadline - SessionTime[];
        If[ remaining <= 0, Break[]];
        result = run[Min[remaining, First[stage]], Sequence @@ Last[stage]];
        retry = MemberQ[{"GaveUp", "Timeout", "ResourceOut"}, result["SZS"]];
        If[ ! retry, Break[]],
        {stage, stages}
    ];
    If[ retry && SessionTime[] >= deadline, timeout, result]
]

atpClausalAnswer[run_, scheduled_, value_, spec_, opts___] := Catch[
    Module[{
        specs = Replace[spec, {All -> $atpClausalSpecs, s_String :> {s}}],
        rawMethod, method, schedule, tc, maxSteps, r
    },
        If[ ! SubsetQ[$atpClausalSpecs, specs], Throw[atpFailure[TFindProof::clausalspec, spec], "TATPError"]];
        rawMethod = OptionValue[TFindProof, {opts}, Method];
        method = atpExpandClausalMethod[rawMethod];
        schedule = atpMethodSubopt[method, "SearchSchedule", Automatic];
        tc = OptionValue[TFindProof, {opts}, TimeConstraint];
        maxSteps = OptionValue[TFindProof, {opts}, MaxSteps];
        r = If[ schedule === Automatic,
            If[ ! atpCompletionMethodQ[method], tc = Replace[tc, Except[_?NumericQ] -> 60]];
            run[tc, Sequence @@ atpClausalArguments[method, maxSteps]],
            tc = N[Replace[tc, Automatic | Infinity -> 60]];
            If[ ! MatchQ[tc, _Real] || ! TrueQ[0 <= tc <= $MaxMachineNumber],
                Throw[atpFailure[TFindProof::clausalscheduletime], "TATPError"]
            ];
            With[{stages = atpClausalPlan[method, schedule, maxSteps]}, scheduled[SessionTime[] + tc, stages]]
        ];
        If[ StringQ[spec], value[r, spec], AssociationMap[value[r, #] &, specs]]
    ],
    "TATPError"
]

atpClausalScheduledExpression[conjecture_, axioms_List, deadline_, stages_List] := With[
    {problem = atpClausalProblem[conjecture, axioms]},
    atpClausalCited[atpClausalSearchSchedule[atpTptpRunText[problem, ##] &, deadline, stages]]
]

atpClausalRunDispatch[conjecture_, axioms_List, _, tc_, config_Association] :=
    atpClausalRun[conjecture, axioms, tc, config]
atpClausalRunDispatch[conjecture_, axioms_List, forceInProc_, tc_, args___] :=
    atpClausalRun[conjecture, axioms, tc, Sequence @@ PadRight[{args}, 7, None], forceInProc]

atpClausal[conjecture_, axioms_List, spec_, opts___] := With[
    {ax = Flatten[{axioms}],
     forceInProc = Replace[OptionValue[TFindProof, {opts}, Method], {m_, ___} :> m] === "CASC"},
    atpClausalAnswer[
        atpClausalRunDispatch[conjecture, ax, forceInProc, ##] &,
        atpClausalScheduledExpression[conjecture, ax, ##] &,
        If[ #2 === "TProofObject", atpClausalValue[#1, ax, #2, conjecture], atpClausalValue[#1, ax, #2]] &,
        spec, opts
    ]
]

atpClausalProcessExpression[conjecture_, axioms_List, spec_, opts___] := Module[
    {ax = Flatten[{axioms}], method = OptionValue[TFindProof, {opts}, Method], name, rules, runner, defaults, run},
    name = Replace[method, {m_, ___} :> m];
    rules = Replace[method, {{_, sub___} :> {sub}, _ -> {}}];
    {runner, defaults} = Switch[name,
        "VampireProcess", {atpRunVampire, Options[WolframInstitute`THVMLink`ATP`TVampireProof]},
        "EproverProcess", {atpRunEprover, Options[WolframInstitute`THVMLink`ATP`TEproverProof]},
        "TweeProcess", {atpRunTwee, Options[WolframInstitute`THVMLink`ATP`TTweeProof]}
    ];
    run = Function[tc,
        atpClausalCited @ atpClausalProcessText[atpClausalProblem[conjecture, ax], name, runner, defaults, rules, {opts}, tc]
    ];
    atpClausalAnswer[
        run[#1] &,
        atpClausalScheduledExpression[conjecture, ax, ##] &,
        If[ #2 === "TProofObject", atpClausalValue[#1, ax, #2, conjecture], atpClausalValue[#1, ax, #2]] &,
        spec, opts
    ]
]

atpClausalText[text_String, spec_, opts___] := Module[{method = OptionValue[TFindProof, {opts}, Method], name, rules, run},
    name = Replace[method, {m_, ___} :> m];
    rules = Replace[method, {{_, sub___} :> {sub}, _ -> {}}];
    run = Switch[name,
        "VampireProcess", atpClausalProcessText[text, name, atpRunVampire, Options[WolframInstitute`THVMLink`ATP`TVampireProof], rules, {opts}, #1] &,
        "EproverProcess", atpClausalProcessText[text, name, atpRunEprover, Options[WolframInstitute`THVMLink`ATP`TEproverProof], rules, {opts}, #1] &,
        "TweeProcess", atpClausalProcessText[text, name, atpRunTwee, Options[WolframInstitute`THVMLink`ATP`TTweeProof], rules, {opts}, #1] &,
        "WaldmeisterProcess", Return[atpFailure[TFindProof::rawprocess, name]],
        _, atpTptpRunText[text, ##] &
    ];
    atpClausalAnswer[
        run,
        Function[{deadline, stages}, atpClausalSearchSchedule[atpTptpRunText[text, ##] &, deadline, stages]],
        atpClausalTextValue[#1, text, #2] &,
        spec, opts
    ]
]

atpClausalProcessText[text_, name_, runner_, defaults_, rules_, opts_, tc_] := Module[{file, stream, written, result, out, proof},
    file = FileNameJoin[{$TemporaryDirectory, "thvm_tptp_" <> CreateUUID[] <> ".p"}];
    result = WithCleanup[
        stream = Quiet[OpenWrite[file, BinaryFormat -> True]];
        If[ ! MatchQ[stream, _OutputStream],
            atpFailure[TFindProof::rawprocessfile, file],
            written = WithCleanup[
                Check[BinaryWrite[stream, ToCharacterCode[text, "UTF-8"], "Byte"]; True, False],
                Close[stream]
            ];
            If[ TrueQ[written],
                runner[file, FilterRules[Join[rules, DeleteCases[opts, HoldPattern[TimeConstraint -> _]], {TimeConstraint -> tc}], defaults]],
                atpFailure[TFindProof::rawprocessfile, file]
            ]
        ],
        Quiet[DeleteFile[file]]
    ];
    If[ FailureQ[result], Throw[result, "TATPError"]];
    out = result["Output"];
    If[ ! StringQ[out], Throw[atpFailure[TFindProof::rawprocessrun, name], "TATPError"]];
    proof = Lookup[result, "Proof", out];
    <|
        "SZS" -> First[
            StringCases[out, RegularExpression["(?m)^[ %\\t#]*SZS status ([A-Za-z]+)"] -> "$1", 1],
            If[TrueQ[result["TimedOut"]], "Timeout", "NoStatus"]
        ],
        "Proof" -> If[StringQ[proof] && StringContainsQ[proof, "SZS output start"] && StringContainsQ[proof, "SZS output end"], proof, ""]
    |>
]

End[];

EndPackage[];
