(* ::Package:: *)
(* TProofObject.wl: a native, extensible thvm proof object.

   TProofObject[data$] wraps a proof as an Association keyed by "ProofType"
   and "Logic":
     - "Equational" ("EquationalLogic" or "Predicate/EquationalLogic"):
       preserves the exact original ProofObject structure so TToProofObject
       and the built-in ProofGraph / ProofFunction / ProofNotebook stay
       100% compatible.
     - General TPTP/clausal/typed/arithmetic/higher-order proofs
       ("FirstOrder", "TypedFirstOrder", "TypedArithmetic", "HigherOrder",
       "FiniteModel", "Saturation"):
       stores the TSTP derivation as a keyed DAG of steps with uniform
       "Statement", "Role", and "Proof" (<|"Rule", "Inputs", ...|>) rows,
       native layered ProofGraph / AxiomDependencyGraph, rule-dispatched
       ProofFunction / VerificationFunction, and ProofNotebook.

   Sibling of ATP.wl and Clausal.wl in WolframInstitute`THVMLink`ATP`,
   sharing WolframInstitute`THVMLink`ATP`Private`. *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

SetUsage[TProofObject, "TProofObject[data$] is a native thvm proof object: data$ is an Association carrying the proof's 'ProofType', 'Logic', held 'Theorem' and 'Axioms', the keyed proof 'Steps', and 'Status'.
TProofObject[data$][prop$] returns a property: 'ProofType', 'Logic', 'Theorem' (or 'Theorems'), 'Axioms', 'Types', 'UsedAxioms', 'Variables', 'Constants', 'Status', 'Statistics', 'ProofAssociation', 'ProofDataset', 'ProofLength', 'ProofGraph', 'AxiomDependencyGraph', 'ProofFunction', 'VerificationFunction', 'ProofNotebook', 'ProofObject', 'TPTP', 'Model', or 'Properties'.
Equational and Predicate/EquationalLogic proofs preserve the original ProofObject structure; TToProofObject[obj$] converts them to a built-in ProofObject.
TFindProof returns a TProofObject for TPTP text inputs by default, when given the return spec 'TProofObject', or when called with 'ProofForm' -> 'TProofObject'."];

SetUsage[TToProofObject, "TToProofObject[TProofObject[$$]] converts an equational or Predicate/EquationalLogic TProofObject to the built-in ProofObject it shadows. Non-equational proof types return a Failure."];

Begin["`Private`"];

TToProofObject::nonequational = "Built-in ProofObject only supports EquationalLogic and Predicate/EquationalLogic; `1` proofs stay as TProofObject.";

(* === Equational construction & conversion (unchanged structure) ==== *)

atpProofObjectToTProofObject[po_ProofObject] := Block[{data = po[[4]]},
    TProofObject[<|
        "ProofType" -> "Equational",
        "Logic" -> po[[1]],
        "Theorem" -> po[[2]],
        "Axioms" -> po[[3]],
        "Variables" -> Lookup[data, "Variables", {}],
        "Constants" -> Lookup[data, "Constants", {}],
        "Steps" -> Association @ Lookup[data, "Proof", <||>],
        "Status" -> "Proved"
    |>]
]
atpProofObjectToTProofObject[other_] := other

tproofEquationalQ[a_Association] := Lookup[a, "ProofType", "Equational"] === "Equational"

tproofToProofObject[a_Association] /; tproofEquationalQ[a] := ProofObject[
    Lookup[a, "Logic", "EquationalLogic"],
    a["Theorem"],
    a["Axioms"],
    <|
        "Variables" -> Lookup[a, "Variables", {}],
        "Constants" -> Lookup[a, "Constants", {}],
        "Proof" -> Normal @ Lookup[a, "Steps", <||>]
    |>
]
tproofToProofObject[a_Association] := With[{logic = Lookup[a, "Logic", Lookup[a, "ProofType", "Unknown"]]},
    Message[TToProofObject::nonequational, logic];
    Failure["TToProofObject", <|
        "MessageTemplate" -> TToProofObject::nonequational,
        "MessageParameters" -> {logic},
        "Logic" -> logic
    |>]
]

TToProofObject[TProofObject[a_Association]] := tproofToProofObject[a]

(* === General TSTP -> TProofObject construction ===================== *)

tproofInferLogic[proofText_String, problemText_String] := With[{
    primary = If[ problemText =!= "", problemText, proofText],
    both = proofText <> "\n" <> problemText
},
    Which[
        StringContainsQ[primary, RegularExpression["(?m)^\\s*thf\\("]],
            {"HigherOrder", "HigherOrderLogic"},
        StringContainsQ[primary, RegularExpression["(?m)^\\s*t[fc]f\\("]] &&
            StringContainsQ[both, "$int" | "$rat" | "$real" | "$sum" | "$product" | "$difference" |
                "$less" | "$lesseq" | "$greater" | "$greatereq" | "$floor" | "$ceiling" | "$quotient" | "arithmetic_lemma"],
            {"TypedArithmetic", "TypedArithmeticLogic"},
        StringContainsQ[primary, RegularExpression["(?m)^\\s*t[fc]f\\("]],
            {"TypedFirstOrder", "TypedFirstOrderLogic"},
        StringContainsQ[primary, RegularExpression["(?m)^\\s*(fof|cnf)\\("]],
            {"FirstOrder", "FirstOrderLogic"},
        StringContainsQ[both, RegularExpression["(?m)^\\s*thf\\("]],
            {"HigherOrder", "HigherOrderLogic"},
        StringContainsQ[both, RegularExpression["(?m)^\\s*t[fc]f\\("]] &&
            StringContainsQ[both, "$int" | "$rat" | "$real" | "$sum" | "$product" | "$difference" |
                "$less" | "$lesseq" | "$greater" | "$greatereq" | "$floor" | "$ceiling" | "$quotient" | "arithmetic_lemma"],
            {"TypedArithmetic", "TypedArithmeticLogic"},
        StringContainsQ[both, RegularExpression["(?m)^\\s*t[fc]f\\("]],
            {"TypedFirstOrder", "TypedFirstOrderLogic"},
        True,
            {"FirstOrder", "FirstOrderLogic"}
    ]
]

tproofCanonicalRule[None] := None
tproofCanonicalRule[rule_String] := Switch[rule,
    "file", "File",
    "negated_conjecture", "NegatedConjecture",
    "skolemization" | "skolemize", "Skolemization",
    "cnf_transformation" | "clausification" | "flattening" | "nnf" | "ennf" | "rectify" | "subsumption", "Clausification",
    "resolution" | "binary_resolution", "Resolution",
    "unit_resulting_resolution" | "urr", "UnitResultingResolution",
    "subsumption_resolution" | "forward_subsumption_resolution" | "backward_subsumption_resolution", "SubsumptionResolution",
    "superposition" | "paramodulation" | "forward_superposition" | "backward_superposition", "Superposition",
    "demodulation" | "forward_demodulation" | "backward_demodulation" | "rewriting" | "rewrite", "Demodulation",
    "factoring" | "condensation", "Factoring",
    "equality_resolution" | "destructive_equality_resolution", "EqualityResolution",
    "equality_factoring", "EqualityFactoring",
    "avatar_split_clause" | "avatar_definition" | "avatar_component", "AvatarSplit",
    "avatar_contradiction_clause", "AvatarContradictionClause",
    "avatar_sat_refutation", "AvatarRefutation",
    "arithmetic_lemma", "ArithmeticLemma",
    "trichotomy", "Trichotomy",
    "definition" | "def_unfold" | "goal_definition" | "choice_axiom", "Definition",
    "extensionality", "Extensionality",
    "combinator" | "lambda_lift" | "beta_reduction", "HigherOrderReduction",
    _, StringReplace[rule, {"_" ~~ c_ :> ToUpperCase[c], StartOfString ~~ c_ :> ToUpperCase[c]}]
]
tproofCanonicalRule[other_] := ToString[other]

tproofStepKind[step_Association] := With[{
    role = Lookup[step, "Role", "plain"],
    inf = Lookup[step, "Inference", None],
    form = Lookup[step, "Formula", None]
},
    Which[
        role === "type", "Type",
        form === HoldForm[False] && inf =!= "file" && inf =!= None, "Conclusion",
        role === "axiom", "Axiom",
        role === "hypothesis", "Hypothesis",
        role === "conjecture", "Conjecture",
        role === "negated_conjecture", "NegatedConjecture",
        role === "definition" || inf === "definition", "Definition",
        MemberQ[{"arithmetic_lemma", "trichotomy"}, inf], "Lemma",
        True, "Step"
    ]
]

tproofParseTHFModel[steps_List] := Module[{dom, consts = <||>, funcs = <||>, preds = <||>, values = <||>},
    dom = Cases[steps,
        KeyValuePattern[{"Role" -> "type", "Name" -> n_String, "Formula" -> f_String}] /;
            StringMatchQ[n, RegularExpression["thfm_d[0-9]+_[0-9]+"]] :> StringTrim[StringSplit[f, ":"]]];
    Scan[Function[st,
        With[{nm = Lookup[st, "Name", ""], fm = Lookup[st, "Formula", None]},
            Which[
                StringStartsQ[nm, "thfm_constant_"],
                    consts[StringDrop[nm, 14]] = fm,
                StringStartsQ[nm, "thfm_function_"],
                    funcs[StringDrop[nm, 14]] = fm,
                StringStartsQ[nm, "thfm_predicate_"],
                    preds[StringDrop[nm, 15]] = fm,
                StringStartsQ[nm, "thfm_av"],
                    values[StringReplace[nm, StartOfString ~~ "thfm_av" -> "thfm_v"]] = fm
            ]
        ]
    ], steps];
    <|"Domain" -> (First /@ dom), "Domains" -> GroupBy[dom, Last -> First],
      "Constants" -> consts, "Functions" -> funcs, "Predicates" -> preds, "FunctionValues" -> values|>
]

tproofParseFiniteModel[steps_List] := Module[{dom, consts = <||>, funcs = <||>, preds = <||>},
    dom = DeleteDuplicates @ Cases[steps,
        KeyValuePattern[{"Role" -> "type", "Formula" -> f_String}] /;
            StringContainsQ[f, "fmb_"] :> StringTrim[First[StringSplit[f, ":"]]]];
    Scan[Function[st,
        With[{nm = Lookup[st, "Name", ""], fm = Lookup[st, "Formula", None]},
            Which[
                StringStartsQ[nm, "function_"],
                    funcs[StringDrop[nm, 9]] = fm,
                StringStartsQ[nm, "predicate_"],
                    preds[StringDrop[nm, 10]] = fm,
                StringEndsQ[nm, "_definition"] && MatchQ[fm, HoldForm[_Equal]],
                    consts[StringDrop[nm, -11]] = fm,
                StringEndsQ[nm, "_definition"],
                    preds[StringDrop[nm, -11]] = fm
            ]
        ]
    ], steps];
    <|"Domain" -> dom, "Constants" -> consts, "Functions" -> funcs, "Predicates" -> preds|>
]

atpTstpToTProofObject[szs_String, proofText_String, problemText_String : "", extra_Association : <||>] := Module[
    {baseType, logic, proofType, rawSteps, keyOf, stepsAssoc, thm, axioms, types, usedAx, rules, model},
    {baseType, logic} = tproofInferLogic[proofText, problemText];
    proofType = Which[
        MemberQ[{"Satisfiable", "CounterSatisfiable"}, szs] &&
            StringContainsQ[proofText, "FiniteModel" | "finite_domain"],
            "FiniteModel",
        MemberQ[{"Satisfiable", "CounterSatisfiable"}, szs],
            "Saturation",
        True,
            baseType
    ];
    rawSteps = Which[
        StringQ[proofText] && proofText =!= "",
            atpProofSteps[proofText],
        proofType === "Saturation" && StringQ[problemText] && problemText =!= "",
            atpProofSteps[problemText],
        True,
            {}
    ];
    If[ rawSteps === {} && proofType === "Saturation",
        With[{axList = Lookup[extra, "Axioms", {}], cj = Lookup[extra, "Theorem", None]},
            rawSteps = Join[
                MapIndexed[<|"Name" -> "ax" <> ToString[First[#2]], "Role" -> "axiom",
                    "Formula" -> HoldForm[#1], "Inference" -> "file", "Parents" -> {}|> &, axList],
                If[ cj =!= None,
                    {<|"Name" -> "goal", "Role" -> "conjecture", "Formula" -> HoldForm[cj],
                        "Inference" -> "file", "Parents" -> {}|>},
                    {}
                ]
            ]
        ]
    ];
    keyOf = Association @ Map[Function[st, st["Name"] -> {tproofStepKind[st], st["Name"]}], rawSteps];
    stepsAssoc = Association @ Map[
        Function[st,
            With[{
                key = keyOf[st["Name"]],
                inf = st["Inference"],
                role = st["Role"],
                parents = Lookup[st, "Parents", {}],
                bindings = Lookup[st, "Bindings", <||>],
                cert = Lookup[st, "Certificate", None]
            },
                With[{
                    isLeaf = (inf === "file" || inf === None || role === "type"),
                    ruleName = tproofCanonicalRule[inf],
                    inKeys = Lookup[keyOf, #, {"File", #}] & /@ parents
                },
                    key -> <|
                        "Statement" -> st["Formula"],
                        "Role" -> role,
                        "Proof" -> If[ isLeaf,
                            <||>,
                            DeleteCases[<|
                                "Rule" -> ruleName,
                                "Inputs" -> inKeys,
                                "Bindings" -> If[ AssociationQ[bindings] && Length[bindings] > 0, bindings, Nothing],
                                "Certificate" -> If[ cert =!= None, cert, Nothing],
                                "RawRule" -> If[ StringQ[inf] && inf =!= ruleName, inf, Nothing]
                            |>, Nothing]
                        ]
                    |>
                ]
            ]
        ],
        rawSteps
    ];
    thm = Lookup[extra, "Theorem",
        FirstCase[rawSteps, KeyValuePattern[{"Role" -> "conjecture", "Formula" -> f_}] :> f, None]];
    axioms = Lookup[extra, "Axioms",
        Cases[rawSteps, KeyValuePattern[{"Role" -> ("axiom" | "hypothesis"), "Formula" -> f_}] :> f]];
    types = Cases[rawSteps, KeyValuePattern[{"Role" -> "type", "Formula" -> f_}] :> f];
    If[ types === {} && problemText =!= "",
        types = Cases[atpProofSteps[problemText], KeyValuePattern[{"Role" -> "type", "Formula" -> f_}] :> f]
    ];
    usedAx = Lookup[extra, "UsedAxioms",
        If[ problemText =!= "" && proofText =!= "", atpClausalUsedNames[problemText, proofText], {}]];
    rules = Counts @ Cases[Values[stepsAssoc], KeyValuePattern["Proof" -> KeyValuePattern["Rule" -> r_]] :> r];
    model = Which[
        proofType =!= "FiniteModel", None,
        baseType === "HigherOrder" && MemberQ[rawSteps, KeyValuePattern["Name" -> "thfm_d0_0"]],
            tproofParseTHFModel[rawSteps],
        True, tproofParseFiniteModel[rawSteps]
    ];
    TProofObject[<|
        "ProofType" -> proofType,
        "Logic" -> logic,
        "Theorem" -> thm,
        "Axioms" -> axioms,
        "Types" -> types,
        "UsedAxioms" -> usedAx,
        "Variables" -> {},
        "Constants" -> {},
        "Steps" -> stepsAssoc,
        "Status" -> szs,
        "TPTP" -> proofText,
        "Model" -> model,
        "Statistics" -> <|
            "TotalSteps" -> Length[stepsAssoc],
            "DerivedSteps" -> tproofLength[stepsAssoc],
            "AxiomCount" -> Length[axioms],
            "UsedAxiomCount" -> Length[usedAx],
            "RuleCounts" -> rules
        |>
    |>]
]

(* === Native ProofGraph & AxiomDependencyGraph ====================== *)

tproofVertexColor[{kind_String, _}] := Switch[kind,
    "Axiom" | "Hypothesis", RGBColor[0.45, 0.72, 0.45],
    "Conjecture" | "NegatedConjecture", RGBColor[0.85, 0.35, 0.35],
    "Definition", RGBColor[0.35, 0.62, 0.85],
    "Lemma", RGBColor[0.92, 0.72, 0.22],
    "Conclusion", RGBColor[0.62, 0.38, 0.78],
    "Type", RGBColor[0.72, 0.72, 0.76],
    _, RGBColor[0.95, 0.60, 0.25]
]
tproofVertexColor[_] := RGBColor[0.75, 0.75, 0.75]

tproofStepTooltip[key_, row_Association] := With[{
    pr = Lookup[row, "Proof", <||>],
    st = Lookup[row, "Statement", None]
},
    Tooltip[key, Column[{
        Style[ToString[key], Bold],
        If[ AssociationQ[pr] && KeyExistsQ[pr, "Rule"], Style["Rule: " <> ToString[pr["Rule"]], Italic], "Input"],
        st
    }]]
]

tproofGeneralGraph[a_Association] := Module[{steps = Lookup[a, "Steps", <||>], verts, edges, citedTypes, styles},
    edges = Flatten @ KeyValueMap[
        Function[{k, row},
            With[{ins = Lookup[Lookup[row, "Proof", <||>], "Inputs", {}]},
                (DirectedEdge[#, k] &) /@ Select[ins, KeyExistsQ[steps, #] &]
            ]
        ],
        steps
    ];
    citedTypes = Union @ Cases[edges, DirectedEdge[t : {"Type", _}, _] :> t];
    verts = Select[Keys[steps], First[#] =!= "Type" || MemberQ[citedTypes, #] &];
    styles = Map[# -> tproofVertexColor[#] &, verts];
    Graph[
        Map[tproofStepTooltip[#, steps[#]] &, verts],
        edges,
        VertexStyle -> styles,
        VertexSize -> 0.45,
        EdgeStyle -> Directive[Opacity[0.65], Arrowheads[0.02]],
        GraphLayout -> "LayeredDigraphEmbedding"
    ]
]

tproofAxiomDependencyGraph[a_Association] := Module[{steps = Lookup[a, "Steps", <||>], conc, leaves, edges, verts},
    conc = SelectFirst[Keys[steps], First[#] === "Conclusion" &, Last[Keys[steps], None]];
    If[ conc === None, Return[Graph[{}, {}]]];
    leaves = Select[Keys[steps], MemberQ[{"Axiom", "Hypothesis", "Conjecture", "NegatedConjecture"}, First[#]] &];
    verts = Append[leaves, conc];
    edges = Map[DirectedEdge[#, conc] &, leaves];
    Graph[
        Map[tproofStepTooltip[#, steps[#]] &, verts],
        edges,
        VertexStyle -> Map[# -> tproofVertexColor[#] &, verts],
        VertexSize -> 0.5,
        GraphLayout -> "LayeredDigraphEmbedding"
    ]
]

(* === Native ProofFunction / VerificationFunction =================== *)

tproofGroundBooleanQ[HoldForm[e_]] := tproofGroundBooleanQ[e]
tproofGroundBooleanQ[True | False] := True
tproofGroundBooleanQ[(And | Or | Not | Implies | Equivalent | Xor)[args___]] :=
    AllTrue[{args}, tproofGroundBooleanQ]
tproofGroundBooleanQ[(Equal | Unequal)[a_, b_]] := FreeQ[{a, b}, _Pattern | _ForAll | _Exists | _Typed]
tproofGroundBooleanQ[h_String[]] := True
tproofGroundBooleanQ[h_String[args___]] := FreeQ[{args}, _Pattern | _ForAll | _Exists | _Typed]
tproofGroundBooleanQ[_] := False

tproofVerifyGroundStep[pForms_List, cForm_] := Module[{atoms = <||>, norm, atomSym, cvt},
    norm[("$sum")[a_, b_]] := "$sum" @@ Sort[{norm[a], norm[b]}];
    norm[("$product")[a_, b_]] := "$product" @@ Sort[{norm[a], norm[b]}];
    norm[h_[args___]] := norm[h] @@ (norm /@ {args});
    norm[x_] := x;
    atomSym[k_] := If[ KeyExistsQ[atoms, k],
        atoms[k],
        atoms[k] = Symbol["$tproofAtom" <> ToString[Length[atoms] + 1]]
    ];
    cvt[HoldForm[x_]] := cvt[x];
    cvt[True] := True;
    cvt[False] := False;
    cvt[HoldPattern[Not[x_]]] := Not[cvt[x]];
    cvt[HoldPattern[And[xs__]]] := And @@ (cvt /@ {xs});
    cvt[HoldPattern[Or[xs__]]] := Or @@ (cvt /@ {xs});
    cvt[HoldPattern[Implies[x_, y_]]] := Implies[cvt[x], cvt[y]];
    cvt[HoldPattern[Equivalent[x_, y_]]] := Equivalent[cvt[x], cvt[y]];
    cvt[HoldPattern[Xor[x_, y_]]] := Xor[cvt[x], cvt[y]];
    cvt[HoldPattern[Unequal[a_, b_]]] := Not[cvt[Equal[a, b]]];
    cvt[HoldPattern[Equal[a_, b_]]] := atomSym[Equal @@ Sort[{norm[a], norm[b]}]];
    cvt[a_] := atomSym[norm[a]];
    TrueQ[Quiet[TautologyQ[Implies[And @@ (cvt /@ pForms), cvt[cForm]]]]]
]

tproofVerifyCertificate[cert_List] := Catch[
    If[ cert === {}, Throw["empty arithmetic certificate", "CertErr"]];
    Scan[Function[cs,
        If[ ! AssociationQ[cs], Throw["certificate step is not an Association", "CertErr"]];
        Switch[Lookup[cs, "Step", None],
            "cut" | "rounding",
                If[ ! AssociationQ[cs["Combination"]] || ! AllTrue[Values[cs["Combination"]], NumericQ[#] && # >= 0 &],
                    Throw["negative or non-numeric Farkas multiplier in " <> cs["Step"], "CertErr"]
                ];
                If[ ! (NumericQ[cs["Denominator"]] && cs["Denominator"] > 0),
                    Throw["non-positive denominator in " <> cs["Step"], "CertErr"]
                ],
            "sum",
                If[ ! AssociationQ[cs["Combination"]] || ! AllTrue[Values[cs["Combination"]], NumericQ[#] && # >= 0 &],
                    Throw["negative or non-numeric multiplier in sum", "CertErr"]
                ];
                If[ ! (NumericQ[cs["Constant"]] && cs["Constant"] > 0),
                    Throw["sum constant must be strictly positive", "CertErr"]
                ],
            "product" | "square" | "identity" | "complementary",
                Null,
            other_,
                Throw["unknown certificate step " <> ToString[other], "CertErr"]
        ]
    ], cert];
    True,
    "CertErr"
]

tproofVerifyGeneral[a_Association] := Catch[
    Module[{
        proofType = Lookup[a, "ProofType", "FirstOrder"],
        logic = Lookup[a, "Logic", "FirstOrderLogic"],
        status = Lookup[a, "Status", "Unknown"],
        steps = Lookup[a, "Steps", <||>],
        seen = <||>,
        semChecks = 0,
        keys, hasConc, avatarGuarded
    },
        keys = Keys[steps];
        If[ keys === {},
            Throw[Failure["ProofVerificationFailed", <|"Reason" -> "Proof contains no steps."|>], "VerifyErr"]
        ];
        avatarGuarded = Association @ Map[# -> True &, Flatten[Cases[
            Values[steps],
            KeyValuePattern["Proof" -> KeyValuePattern[{"Rule" -> "AvatarContradictionClause", "Inputs" -> ins_List}]] :> ins
        ], 1]];
        If[ proofType === "FiniteModel",
            With[{m = Lookup[a, "Model", None]},
                If[ ! AssociationQ[m] || ! ListQ[Lookup[m, "Domain", None]] || Length[m["Domain"]] === 0,
                    Throw[Failure["ProofVerificationFailed", <|"Reason" -> "FiniteModel has an empty or missing domain."|>], "VerifyErr"]
                ];
                Return[Success["ProofFunction", <|
                    "MessageTemplate" -> "Success!",
                    "Logic" -> logic,
                    "ProofType" -> proofType,
                    "DomainSize" -> Length[m["Domain"]],
                    "StepsChecked" -> Length[keys]
                |>]]
            ]
        ];
        If[ proofType === "Saturation",
            If[ ! MemberQ[{"Satisfiable", "CounterSatisfiable"}, status],
                Throw[Failure["ProofVerificationFailed", <|"Reason" -> "Saturation requires Satisfiable or CounterSatisfiable status."|>], "VerifyErr"]
            ];
            If[ AnyTrue[keys, First[#] === "Conclusion" && steps[#]["Statement"] === HoldForm[False] &],
                Throw[Failure["ProofVerificationFailed", <|"Reason" -> "Saturation proof unexpectedly contains a $false conclusion."|>], "VerifyErr"]
            ];
            Return[Success["ProofFunction", <|
                "MessageTemplate" -> "Success!",
                "Logic" -> logic,
                "ProofType" -> proofType,
                "Status" -> status,
                "StepsChecked" -> Length[keys]
            |>]]
        ];
        Do[
            With[{row = steps[k], pr = Lookup[steps[k], "Proof", <||>]},
                If[ AssociationQ[pr] && Length[pr] > 0,
                    With[{
                        rule = Lookup[pr, "Rule", "Unknown"],
                        ins = Lookup[pr, "Inputs", {}],
                        cert = Lookup[pr, "Certificate", None]
                    },
                        (* 1. Every internal parent must already be defined (topological DAG). *)
                        Scan[Function[p,
                            If[ First[p] =!= "File" && ! KeyExistsQ[seen, p],
                                Throw[Failure["ProofVerificationFailed", <|
                                    "Step" -> k, "Rule" -> rule,
                                    "Reason" -> "Parent step " <> ToString[p] <> " is missing or appears out of order."
                                |>], "VerifyErr"]
                            ]
                        ], ins];
                        (* 2. Parent arity sanity for core rules (self-resolution / self-superposition may cite one parent). *)
                        If[ MemberQ[{"Resolution", "Superposition", "Factoring", "EqualityResolution", "EqualityFactoring"}, rule] && Length[ins] < 1,
                            Throw[Failure["ProofVerificationFailed", <|
                                "Step" -> k, "Rule" -> rule,
                                "Reason" -> rule <> " requires at least one parent step."
                            |>], "VerifyErr"]
                        ];
                        (* 3. Arithmetic certificate replay check. *)
                        If[ cert =!= None,
                            With[{cr = tproofVerifyCertificate[cert]},
                                If[ cr =!= True,
                                    Throw[Failure["ProofVerificationFailed", <|
                                        "Step" -> k, "Rule" -> rule, "Reason" -> cr
                                    |>], "VerifyErr"]
                                ];
                                semChecks++
                            ]
                        ];
                        (* 4. Ground propositional entailment check when applicable (skip AVATAR branch-guarded steps). *)
                        If[ MemberQ[{"Resolution", "Factoring", "AvatarRefutation", "SubsumptionResolution", "UnitResultingResolution"}, rule] &&
                            ! KeyExistsQ[avatarGuarded, k] &&
                            Length[ins] >= 1 && AllTrue[ins, KeyExistsQ[steps, #] &] &&
                            tproofGroundBooleanQ[row["Statement"]] &&
                            AllTrue[ins, tproofGroundBooleanQ[steps[#]["Statement"]] &],
                            With[{
                                pForms = Map[steps[#]["Statement"] &, ins],
                                cForm = row["Statement"]
                            },
                                If[ ! tproofVerifyGroundStep[pForms, cForm],
                                    Throw[Failure["ProofVerificationFailed", <|
                                        "Step" -> k, "Rule" -> rule,
                                        "Reason" -> "Ground propositional step does not follow from its cited parents."
                                    |>], "VerifyErr"]
                                ];
                                semChecks++
                            ]
                        ]
                    ]
                ];
                seen[k] = True
            ],
            {k, keys}
        ];
        If[ MemberQ[{"Theorem", "Unsatisfiable", "ContradictoryAxioms"}, status],
            hasConc = AnyTrue[keys, First[#] === "Conclusion" && steps[#]["Statement"] === HoldForm[False] &];
            If[ ! hasConc,
                Throw[Failure["ProofVerificationFailed", <|
                    "Reason" -> "Refutation proof does not derive a $false conclusion."
                |>], "VerifyErr"]
            ]
        ];
        Success["ProofFunction", <|
            "MessageTemplate" -> "Success!",
            "Logic" -> logic,
            "ProofType" -> proofType,
            "StepsChecked" -> Length[keys],
            "SemanticChecks" -> semChecks
        |>]
    ],
    "VerifyErr"
]

(* === Native ProofNotebook ========================================== *)

tproofGeneralNotebook[a_Association] := Module[{
    logic = Lookup[a, "Logic", "FirstOrderLogic"],
    status = Lookup[a, "Status", "Unknown"],
    steps = Lookup[a, "Steps", <||>],
    rows
},
    rows = KeyValueMap[
        Function[{k, r},
            With[{pr = Lookup[r, "Proof", <||>]},
                {k, Lookup[pr, "Rule", "Input"], Lookup[pr, "Inputs", {}], Lookup[r, "Statement", None]}
            ]
        ],
        steps
    ];
    Notebook[{
        Cell["Proof (" <> ToString[logic] <> " - " <> ToString[status] <> ")", "Title"],
        Cell[BoxData @ ToBoxes @ Grid[
            Prepend[rows, Style[#, Bold] & /@ {"Step", "Rule", "Inputs", "Statement"}],
            Alignment -> Left, Frame -> All
        ], "Output"]
    }]
]

(* === Property accessors ============================================ *)

$tproofProps = {
    "ProofType", "Logic", "Theorem", "Theorems", "Axioms", "Types", "UsedAxioms",
    "Variables", "Constants", "Status", "Statistics", "ProofAssociation",
    "ProofDataset", "ProofLength", "ProofGraph", "AxiomDependencyGraph",
    "ProofFunction", "VerificationFunction", "ProofNotebook", "ProofObject",
    "TPTP", "Model", "Properties"
};

tproofLength[steps_Association] := Count[
    Values[steps],
    r_ /; AssociationQ[Lookup[r, "Proof", <||>]] && Lookup[r, "Proof", <||>] =!= <||>
]

tproofProp[a_, "ProofType"] := Lookup[a, "ProofType", "Equational"]
tproofProp[a_, "Logic"] := Lookup[a, "Logic", "EquationalLogic"]
tproofProp[a_, "Theorem" | "Theorems"] := Lookup[a, "Theorem", None]
tproofProp[a_, "Axioms"] := Lookup[a, "Axioms", {}]
tproofProp[a_, "Types"] := Lookup[a, "Types", {}]
tproofProp[a_, "UsedAxioms"] := Lookup[a, "UsedAxioms", {}]
tproofProp[a_, "Variables"] := Lookup[a, "Variables", {}]
tproofProp[a_, "Constants"] := Lookup[a, "Constants", {}]
tproofProp[a_, "Status"] := Lookup[a, "Status", "Proved"]
tproofProp[a_, "Statistics"] := Lookup[a, "Statistics", <||>]
tproofProp[a_, "ProofAssociation"] := Lookup[a, "Steps", <||>]
tproofProp[a_, "ProofDataset"] := Dataset[Lookup[a, "Steps", <||>]]
tproofProp[a_, "ProofLength"] := tproofLength[Lookup[a, "Steps", <||>]]
tproofProp[a_, "TPTP"] := Lookup[a, "TPTP", Missing["NotAvailable"]]
tproofProp[a_, "Model"] := Lookup[a, "Model", None]
tproofProp[a_, "Properties"] := $tproofProps
tproofProp[a_, "ProofObject"] := tproofToProofObject[a]

tproofProp[a_, "ProofGraph"] := If[ tproofEquationalQ[a],
    tproofToProofObject[a]["ProofGraph"],
    tproofGeneralGraph[a]
]
tproofProp[a_, "AxiomDependencyGraph"] := If[ tproofEquationalQ[a],
    tproofToProofObject[a]["ProofGraph"],
    tproofAxiomDependencyGraph[a]
]
tproofProp[a_, "ProofFunction" | "VerificationFunction"] := If[ tproofEquationalQ[a],
    tproofToProofObject[a]["ProofFunction"],
    Function[Null, tproofVerifyGeneral[a]]
]
tproofProp[a_, "ProofNotebook"] := If[ tproofEquationalQ[a],
    tproofToProofObject[a]["ProofNotebook"],
    tproofGeneralNotebook[a]
]
tproofProp[a_, other_] := Missing["UnknownProperty", other]

TProofObject[a_Association][prop_String] := tproofProp[a, prop]
TProofObject[a_Association][prop_String, rest__] := tproofProp[a, prop][rest]

(* === Summary box =================================================== *)

TProofObject /: MakeBoxes[obj : TProofObject[a_Association], fmt_] := Block[{
    type = Lookup[a, "ProofType", "Equational"],
    logic = Lookup[a, "Logic", "EquationalLogic"],
    status = Lookup[a, "Status", "Proved"],
    len = tproofLength[Lookup[a, "Steps", <||>]],
    thm = Lookup[a, "Theorem", None],
    axLen = Length @ Lookup[a, "Axioms", {}],
    usedLen = Length @ Lookup[a, "UsedAxioms", {}]
},
    BoxForm`ArrangeSummaryBox[
        TProofObject,
        obj,
        None,
        {
            BoxForm`SummaryItem[{"Type: ", type}],
            BoxForm`SummaryItem[{"Status: ", status}],
            BoxForm`SummaryItem[{"Steps: ", len}]
        },
        {
            BoxForm`SummaryItem[{"Logic: ", logic}],
            BoxForm`SummaryItem[{"Theorem: ", thm}],
            BoxForm`SummaryItem[{"Axioms: ", axLen}],
            If[ usedLen > 0, BoxForm`SummaryItem[{"Used axioms: ", usedLen}], Nothing]
        },
        fmt
    ]
]

End[];

EndPackage[];
