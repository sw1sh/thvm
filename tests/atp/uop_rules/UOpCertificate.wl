(* UOpCertificate.wl - thvm's index expressions in TypeTheory, and the replay of
   the index simplifier's certificate.

   "uop" is an inductive type of index expressions: integer constants,
   variables (a RANGE, by its number), +, -, *, C's truncating / and %, < as
   0 or 1, & of conditions, and IWHERE.  "uopValue"[g, e] is the exact value of
   e, an integer, where g gives each variable's value.  & is the product, which
   is C's & on the 0/1 conditions it joins; / and % by 0 give 0 and the
   dividend, where C's are undefined.

   tests/atp/probe_uop_cert.c writes a certificate: the nodes of real kernels'
   address expressions and each rewrite the simplifier made, with the rule
   that fired.  A step states value(asked) == value(given) for every value of
   the variables (a RANGE, or an opaque leaf such as INVALID), built from the
   nodes and not from the rule, and is proved in the kernel by its rule's
   method (docs/research/certificate_replay.md):

     Ring          the rule is an identity of commutative rings once % is
                   unfolded into x - y (x / y): "Change" to the unfolded
                   values, then "Ring"
     Computation   the step folds a constant condition: "Reflexivity"
     Lemma         an instance of the rule's theorem ("integerSelectAnd")
     Exhaustive    the bound-dependent rules: every point of the RANGE
                   variables' domain, by "boundedForAllIntroduction"

   Usage, with TypeTheory loaded:

     UOpReplay[UOpEnvironment[], Get["cert.wl"]]   (* <|"Rows" -> ..., "Counts" -> ..., "Checked" -> True|> *) *)

BeginPackage["UOpCertificate`", {"WolframInstitute`TypeTheory`"}]

UOpDeclarations::usage = "UOpDeclarations is the list of TypeTheory declarations of the uop type, its value and C's division."
UOpEnvironment::usage = "UOpEnvironment[] is the integers' environment with UOpDeclarations."
UOpTerm::usage = "UOpTerm[nodes, id] is the uop term of node id of a certificate."
UOpStepStatement::usage = "UOpStepStatement[nodes, step] is HoldComplete[statement], the statement that step preserves the value."
UOpStepProof::usage = "UOpStepProof[env, nodes, step] is the finished TypeTheoryProof of the step's statement, or a Failure."
UOpReplay::usage = "UOpReplay[env, certificate] proves every step it has a method for and gives the counts by rule and outcome."
UOpSemanticsCheck::usage = "UOpSemanticsCheck[env] decides C's quotient, remainder, < and IWHERE on signed literals against C's values and gives the number of cases that fail."
$UOpRingRules::usage = "$UOpRingRules are the rules whose steps are identities of commutative rings."
$UOpComputationRules::usage = "$UOpComputationRules are the rules whose steps hold by computation."

Begin["`Private`"]

UOpDeclarations = {
	TypeTheoryInductiveType["uop", TypeUniverse[1], {
		"uopConstant" -> ForAll[{Typed[c, Integers]}, "uop"],
		"uopVariable" -> ForAll[{Typed[k, NonNegativeIntegers]}, "uop"],
		"uopAdd" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopSubtract" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopMultiply" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopQuotient" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopRemainder" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopLess" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopAnd" -> ForAll[{Typed[a, "uop"], Typed[b, "uop"]}, "uop"],
		"uopWhere" -> ForAll[{Typed[c, "uop"], Typed[t, "uop"], Typed[f, "uop"]}, "uop"]
	}],
	(* C's quotient: |x| / |y| rounded down, negated where exactly one of x and y is
	   negative; an integer's normal pair is (x, 0) for x >= 0 and (0, -x) below 0 *)
	TypeTheoryDefinition["cQuotient", Typed[
		Function[{Typed[x, Integers], Typed[y, Integers]},
			InductiveRecursor[Booleans][
				Function[{Typed[s, Booleans]}, Integers],
				InductiveRecursor[Booleans][
					Function[{Typed[s, Booleans]}, Integers],
					"integerOfNatural"[Quotient["integerNormalPair"[x][[1]] + "integerNormalPair"[x][[2]], "integerNormalPair"[y][[1]] + "integerNormalPair"[y][[2]]]],
					"integerNegation"["integerOfNatural"[Quotient["integerNormalPair"[x][[1]] + "integerNormalPair"[x][[2]], "integerNormalPair"[y][[1]] + "integerNormalPair"[y][[2]]]]],
					"equal"["integerNormalPair"[y][[2]], 0]
				],
				InductiveRecursor[Booleans][
					Function[{Typed[s, Booleans]}, Integers],
					"integerNegation"["integerOfNatural"[Quotient["integerNormalPair"[x][[1]] + "integerNormalPair"[x][[2]], "integerNormalPair"[y][[1]] + "integerNormalPair"[y][[2]]]]],
					"integerOfNatural"[Quotient["integerNormalPair"[x][[1]] + "integerNormalPair"[x][[2]], "integerNormalPair"[y][[1]] + "integerNormalPair"[y][[2]]]],
					"equal"["integerNormalPair"[y][[2]], 0]
				],
				"equal"["integerNormalPair"[x][[2]], 0]
			]
		],
		Integers -> Integers -> Integers
	]],
	(* C's remainder, x - y (x / y) *)
	TypeTheoryDefinition["cRemainder", Typed[
		Function[{Typed[x, Integers], Typed[y, Integers]}, "integerSubtraction"[x, "integerMultiplication"[y, "cQuotient"[x, y]]]],
		Integers -> Integers -> Integers
	]],
	(* x < y as 1 or 0: x - y is negative where its normal pair's second part is not 0 *)
	TypeTheoryDefinition["integerLessValue", Typed[
		Function[{Typed[x, Integers], Typed[y, Integers]},
			InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], "integerOfNatural"[1], "integerOfNatural"[0],
				"equal"["integerNormalPair"["integerSubtraction"[x, y]][[2]], 0]]],
		Integers -> Integers -> Integers
	]],
	(* IWHERE: x where c is not 0, else y *)
	TypeTheoryDefinition["integerSelect", Typed[
		Function[{Typed[c, Integers], Typed[x, Integers], Typed[y, Integers]},
			InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], x, y, "integerEqual"[c, "integerOfNatural"[0]]]],
		Integers -> Integers -> Integers -> Integers
	]],
	(* conditions: an integer that is 0 or 1, cases on one, and the closure of such under < and & *)
	TypeTheoryDefinition["integerBoolean", Typed[
		Function[{Typed[x, Integers]}, Or[x == "integerOfNatural"[0], x == "integerOfNatural"[1]]],
		Integers -> TypeUniverse[0]
	]],
	TypeTheoryTheorem["integerBooleanCases",
		ForAll[{Typed[property, Integers -> TypeUniverse[0]], Typed[x, Integers]},
			Implies["integerBoolean"[x], Implies[property["integerOfNatural"[0]], Implies[property["integerOfNatural"[1]], property[x]]]]],
		Function[{Typed[property, Integers -> TypeUniverse[0]], Typed[x, Integers], Typed[h, Or[x == "integerOfNatural"[0], x == "integerOfNatural"[1]]],
				Typed[p0, property["integerOfNatural"[0]]], Typed[p1, property["integerOfNatural"[1]]]},
			InductiveRecursor[Or][
				Function[{Typed[s, Or[x == "integerOfNatural"[0], x == "integerOfNatural"[1]]]}, property[x]],
				Function[{Typed[e, x == "integerOfNatural"[0]]}, Construct["equalitySubstitution", Integers, property, "integerOfNatural"[0], x, "equalitySymmetry"[e], p0]],
				Function[{Typed[e, x == "integerOfNatural"[1]]}, Construct["equalitySubstitution", Integers, property, "integerOfNatural"[1], x, "equalitySymmetry"[e], p1]],
				h
			]
		]
	],
	TypeTheoryTheorem["integerLessValueBoolean",
		ForAll[{Typed[x, Integers], Typed[y, Integers]}, "integerBoolean"["integerLessValue"[x, y]]],
		Function[{Typed[x, Integers], Typed[y, Integers]},
			InductiveRecursor[Booleans][
				Function[{Typed[s, Booleans]}, "integerBoolean"[InductiveRecursor[Booleans][Function[{Typed[u, Booleans]}, Integers], "integerOfNatural"[1], "integerOfNatural"[0], s]]],
				Construct["orIntroductionRight", "integerOfNatural"[1] == "integerOfNatural"[0], "integerOfNatural"[1] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[1]]],
				Construct["orIntroductionLeft", "integerOfNatural"[0] == "integerOfNatural"[0], "integerOfNatural"[0] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[0]]],
				"equal"["integerNormalPair"["integerSubtraction"[x, y]][[2]], 0]
			]
		]
	],
	TypeTheoryTheorem["integerMultiplicationBoolean",
		ForAll[{Typed[x, Integers], Typed[y, Integers]},
			Implies["integerBoolean"[x], Implies["integerBoolean"[y], "integerBoolean"["integerMultiplication"[x, y]]]]],
		Function[{Typed[x, Integers], Typed[y, Integers], Typed[hx, "integerBoolean"[x]], Typed[hy, "integerBoolean"[y]]},
			"integerBooleanCases"[Function[{Typed[a, Integers]}, "integerBoolean"["integerMultiplication"[a, y]]], x, hx,
				"integerBooleanCases"[Function[{Typed[b, Integers]}, "integerBoolean"["integerMultiplication"["integerOfNatural"[0], b]]], y, hy,
					Construct["orIntroductionLeft", "integerMultiplication"["integerOfNatural"[0], "integerOfNatural"[0]] == "integerOfNatural"[0],
						"integerMultiplication"["integerOfNatural"[0], "integerOfNatural"[0]] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[0]]],
					Construct["orIntroductionLeft", "integerMultiplication"["integerOfNatural"[0], "integerOfNatural"[1]] == "integerOfNatural"[0],
						"integerMultiplication"["integerOfNatural"[0], "integerOfNatural"[1]] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[0]]]],
				"integerBooleanCases"[Function[{Typed[b, Integers]}, "integerBoolean"["integerMultiplication"["integerOfNatural"[1], b]]], y, hy,
					Construct["orIntroductionLeft", "integerMultiplication"["integerOfNatural"[1], "integerOfNatural"[0]] == "integerOfNatural"[0],
						"integerMultiplication"["integerOfNatural"[1], "integerOfNatural"[0]] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[0]]],
					Construct["orIntroductionRight", "integerMultiplication"["integerOfNatural"[1], "integerOfNatural"[1]] == "integerOfNatural"[0],
						"integerMultiplication"["integerOfNatural"[1], "integerOfNatural"[1]] == "integerOfNatural"[1], "equalityReflexivity"["integerOfNatural"[1]]]]
			]
		]
	],
	(* th.whereand: where[a, where[b, t, f], f] == where[a & b, t, f] for conditions a and b *)
	TypeTheoryTheorem["integerSelectAnd",
		ForAll[{Typed[a, Integers], Typed[b, Integers], Typed[t, Integers], Typed[f, Integers]},
			Implies["integerBoolean"[a], Implies["integerBoolean"[b],
				"integerSelect"[a, "integerSelect"[b, t, f], f] == "integerSelect"["integerMultiplication"[a, b], t, f]]]],
		Function[{Typed[a, Integers], Typed[b, Integers], Typed[t, Integers], Typed[f, Integers], Typed[ha, "integerBoolean"[a]], Typed[hb, "integerBoolean"[b]]},
			"integerBooleanCases"[
				Function[{Typed[x, Integers]}, "integerSelect"[x, "integerSelect"[b, t, f], f] == "integerSelect"["integerMultiplication"[x, b], t, f]], a, ha,
				"integerBooleanCases"[
					Function[{Typed[y, Integers]}, "integerSelect"["integerOfNatural"[0], "integerSelect"[y, t, f], f] == "integerSelect"["integerMultiplication"["integerOfNatural"[0], y], t, f]], b, hb,
					"equalityReflexivity"[f], "equalityReflexivity"[f]],
				"integerBooleanCases"[
					Function[{Typed[y, Integers]}, "integerSelect"["integerOfNatural"[1], "integerSelect"[y, t, f], f] == "integerSelect"["integerMultiplication"["integerOfNatural"[1], y], t, f]], b, hb,
					"equalityReflexivity"[f], "equalityReflexivity"[t]]
			]
		]
	],
	(* "allBelow"[p, m] is p[0] && ... && p[m - 1], and it proves ForAll[k, k < m \[Implies] p[k]] *)
	TypeTheoryDefinition["allBelow", Typed[
		Function[{Typed[property, NonNegativeIntegers -> TypeUniverse[0]], Typed[m, NonNegativeIntegers]},
			InductiveRecursor[NonNegativeIntegers][Function[{Typed[j, NonNegativeIntegers]}, TypeUniverse[0]], True,
				Function[{Typed[j, NonNegativeIntegers], Typed[previous, TypeUniverse[0]]}, And[previous, property[j]]], m]],
		(NonNegativeIntegers -> TypeUniverse[0]) -> NonNegativeIntegers -> TypeUniverse[0]
	]],
	TypeTheoryTheorem["boundedForAllIntroduction",
		ForAll[{Typed[property, NonNegativeIntegers -> TypeUniverse[0]], Typed[m, NonNegativeIntegers]},
			Implies["allBelow"[property, m], ForAll[{Typed[k, NonNegativeIntegers]}, Implies[k < m, property[k]]]]],
		Function[{Typed[property, NonNegativeIntegers -> TypeUniverse[0]], Typed[m, NonNegativeIntegers]},
			InductiveRecursor[NonNegativeIntegers][
				Function[{Typed[j, NonNegativeIntegers]}, Implies["allBelow"[property, j], ForAll[{Typed[k, NonNegativeIntegers]}, Implies[k < j, property[k]]]]],
				Function[{Typed[h, True], Typed[k, NonNegativeIntegers], Typed[below, k < 0]},
					Construct["falseElimination", property[k], "successorNotLessEqualZero"[k][below]]],
				Function[{Typed[j, NonNegativeIntegers], Typed[previous, Implies["allBelow"[property, j], ForAll[{Typed[k, NonNegativeIntegers]}, Implies[k < j, property[k]]]]]},
					Function[{Typed[h, And["allBelow"[property, j], property[j]]], Typed[k, NonNegativeIntegers], Typed[below, k < j + 1]},
						InductiveRecursor[Or][
							Function[{Typed[s, Or[k < j, k == j]]}, property[k]],
							Function[{Typed[lower, k < j]}, previous["andEliminationLeft"[h]][k, lower]],
							Function[{Typed[same, k == j]}, Construct["equalitySubstitution", NonNegativeIntegers, property, j, k, "equalitySymmetry"[same], "andEliminationRight"[h]]],
							InductiveRecursor[LessEqual][
								Function[{Typed[i, NonNegativeIntegers], Typed[t, k <= i]}, Or[k < i, k == i]],
								"orIntroductionRight"["equalityReflexivity"[k]],
								Function[{Typed[i, NonNegativeIntegers], Typed[t, k <= i], Typed[r, Or[k < i, k == i]]}, "orIntroductionLeft"["lessEqualSuccessor"[t]]],
								"lessEqualPredecessor"[below]
							]
						]
					]
				],
				m
			]
		]
	],
	TypeTheoryDefinition["uopValue", Typed[
		Function[{Typed[env, NonNegativeIntegers -> Integers], Typed[e, "uop"]},
			InductiveRecursor["uop"][
				Function[{Typed[u, "uop"]}, Integers],
				Function[{Typed[c, Integers]}, c],
				Function[{Typed[k, NonNegativeIntegers]}, env[k]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "integerAddition"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "integerSubtraction"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "integerMultiplication"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "cQuotient"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "cRemainder"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "integerLessValue"[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, Integers], Typed[rb, Integers]}, "integerMultiplication"[ra, rb]],
				Function[{Typed[c, "uop"], Typed[t, "uop"], Typed[f, "uop"], Typed[rc, Integers], Typed[rt, Integers], Typed[rf, Integers]}, "integerSelect"[rc, rt, rf]],
				e
			]
		],
		(NonNegativeIntegers -> Integers) -> "uop" -> Integers
	]]
};

UOpEnvironment[] := UOpEnvironment[] = TypeTheoryEnvironment[TypeTheoryEnvironment["Integers"], UOpDeclarations]

constructor = <|"IADD" -> "uopAdd", "ISUB" -> "uopSubtract", "IMUL" -> "uopMultiply", "IDIV" -> "uopQuotient",
	"IMOD" -> "uopRemainder", "ILT" -> "uopLess", "IAND" -> "uopAnd", "IWHERE" -> "uopWhere"|>;

integerLiteral[v_Integer?NonNegative] := "integerOfNatural"[v]
integerLiteral[v_Integer] := "integerNegation"["integerOfNatural"[-v]]

nodeTable[cert_] := nodeTable[cert] = Association[#[[1]] -> Rest[#] & /@ cert["Nodes"]]

(* the uop term of a node; a RANGE is the variable of its node number, any other leaf
   (INVALID, a buffer value) a variable numbered past every node *)
UOpTerm[nodes_Association, id_Integer] := UOpTerm[nodes, id] = Replace[nodes[id], {
	{"CONST", v_} :> "uopConstant"[integerLiteral[v]],
	{"RANGE", __} :> "uopVariable"[id],
	{op_String, args__Integer} /; KeyExistsQ[constructor, op] :> constructor[op] @@ (UOpTerm[nodes, #] & /@ {args}),
	_ :> "uopVariable"[id]
}]

(* the integer uopValue[g, term] computes to, with % unfolded *)
unfolded[g_, term_] := Replace[term, {
	"uopConstant"[c_] :> c,
	"uopVariable"[k_] :> g[k],
	"uopAdd"[x_, y_] :> "integerAddition"[unfolded[g, x], unfolded[g, y]],
	"uopSubtract"[x_, y_] :> "integerSubtraction"[unfolded[g, x], unfolded[g, y]],
	"uopMultiply"[x_, y_] :> "integerMultiplication"[unfolded[g, x], unfolded[g, y]],
	"uopAnd"[x_, y_] :> "integerMultiplication"[unfolded[g, x], unfolded[g, y]],
	"uopQuotient"[x_, y_] :> "cQuotient"[unfolded[g, x], unfolded[g, y]],
	"uopRemainder"[x_, y_] :> With[{ux = unfolded[g, x], uy = unfolded[g, y]},
		"integerSubtraction"[ux, "integerMultiplication"[uy, "cQuotient"[ux, uy]]]],
	"uopLess"[x_, y_] :> "integerLessValue"[unfolded[g, x], unfolded[g, y]],
	"uopWhere"[c_, x_, y_] :> "integerSelect"[unfolded[g, c], unfolded[g, x], unfolded[g, y]]
}]

asked[nodes_, {_, op_, args__Integer, _Integer}] := constructor[op] @@ (UOpTerm[nodes, #] & /@ {args})
given[nodes_, {__, r_Integer}] := UOpTerm[nodes, r]

(* held: ForAll[{Typed[g, A]}, b] evaluates to b *)
UOpStepStatement[nodes_, step_] := With[{l = asked[nodes, step], r = given[nodes, step]},
	HoldComplete[ForAll[{Typed[g, NonNegativeIntegers -> Integers]}, "uopValue"[g, l] == "uopValue"[g, r]]]]

$UOpRingRules = {"th.add0", "th.add0.r", "th.addcc", "th.addcc.l", "th.subcadd", "th.csubadd", "th.comb", "th.comb.r",
	"th.comb.l", "th.xx", "th.comb3", "th.comb3.0", "th.comb3.1", "th.comb3.2", "th.constend", "th.recomb1", "th.sub0",
	"th.subself", "th.addcsub", "th.addcsub.l", "th.subcsub", "th.csubcsub", "th.csubaddc", "th.mul0", "th.mul0.l",
	"th.mul1", "th.mul1.l", "th.mulcc", "th.mulconstend", "th.and0", "th.and0.l", "th.and1", "th.and1.l", "th.andself",
	"th.fold.add", "th.fold.sub", "th.fold.mul", "th.comb3.l", "th.comb3.l.0", "th.comb3.l.1", "th.comb3.l.2", "th.comb3.r",
	"th.comb3.r.0", "th.comb3.r.1", "th.comb3.r.2", "th.comb3.rl", "th.comb3.rl.0", "th.comb3.rl.1", "th.comb3.rl.2",
	"th.constend.l", "th.constend.r", "th.constend.rl", "th.distribute", "th.distribute.l", "th.distribute.r",
	"th.distribute.rl"};
$UOpComputationRules = {"th.wherec.t", "th.wherec.f", "th.wheresame", "th.fold.lt"};

(* a rule's lemma, a function of (asked, given) to the proof term under ForAll[g, ...] *)
$UOpLemmaRules = <|"th.whereand" -> whereAndTerm|>;

methods[rule_] := Which[
	MemberQ[$UOpRingRules, rule], {"Ring"},
	MemberQ[$UOpComputationRules, rule], {"Computation"},
	KeyExistsQ[$UOpLemmaRules, rule], {"Lemma", "Exhaustive"},
	True, {"Exhaustive"}
]

(* a proof of "integerBoolean"[value[g, c]] for a condition c built of <, & and 0/1 constants *)
booleanTerm[c_] := Replace[c, {
	"uopLess"[x_, y_] :> "integerLessValueBoolean"["uopValue"[g, x], "uopValue"[g, y]],
	"uopAnd"[x_, y_] :> With[{bx = booleanTerm[x], by = booleanTerm[y]},
		If[FailureQ[bx] || FailureQ[by], Failure["NotCondition", <||>],
			"integerMultiplicationBoolean"["uopValue"[g, x], "uopValue"[g, y], bx, by]]],
	"uopConstant"["integerOfNatural"[0]] :> construct["orIntroductionLeft", equal["integerOfNatural"[0], "integerOfNatural"[0]],
		equal["integerOfNatural"[0], "integerOfNatural"[1]], "equalityReflexivity"["integerOfNatural"[0]]],
	"uopConstant"["integerOfNatural"[1]] :> construct["orIntroductionRight", equal["integerOfNatural"[1], "integerOfNatural"[0]],
		equal["integerOfNatural"[1], "integerOfNatural"[1]], "equalityReflexivity"["integerOfNatural"[1]]],
	_ :> Failure["NotCondition", <||>]
}]

whereAndTerm[l_, r_] := Replace[{l, r}, {
	{"uopWhere"[a_, "uopWhere"[b_, t_, f_], f_], "uopWhere"["uopAnd"[a_, b_], t_, f_]} :>
		With[{ba = booleanTerm[a], bb = booleanTerm[b]},
			If[FailureQ[ba] || FailureQ[bb], Failure["NotCondition", <||>],
				"integerSelectAnd"["uopValue"[g, a], "uopValue"[g, b], "uopValue"[g, t], "uopValue"[g, f], ba, bb]]],
	_ :> Failure["NoMatch", <||>]
}]

lemmaProof[rule_, l_, r_] := With[{p = $UOpLemmaRules[rule][l, r]},
	If[FailureQ[p], p,
		With[{pf = Function[{Typed[g, NonNegativeIntegers -> Integers]}, p]},
			<|"Statement" -> HoldComplete[ForAll[{Typed[g, NonNegativeIntegers -> Integers]}, "uopValue"[g, l] == "uopValue"[g, r]]],
				"Term" -> HoldComplete[pf]|>] /. {equal -> Equal, construct -> Construct}]]

variablesOf[term_] := Union[Cases[term, "uopVariable"[k_] :> k, {0, Infinity}]]
rangesOf[nodes_, term_] := Select[variablesOf[term], MatchQ[nodes[#], {"RANGE", _, _Integer}] &]

(* Exhaustive: the step's RANGE variables become naturals n_i below their extents e_i, and
   ForAll[g, ForAll[n_1, n_1 < e_1 \[Implies] ... value[g, asked] == value[g, given]]] holds
   for these extents, not for every extent.  "boundedForAllIntroduction" proves each bounded
   ForAll from a proof at every point.  A point is proved by "decideSoundness" from
   "integerEqualityDecidable", which computes to "true"; where an opaque leaf (INVALID, a
   loaded value) stays a variable of g, by "equalityReflexivity", both sides computing to one
   term.  The statement and proof are built under inert heads, then made
   <|"Statement" -> HoldComplete[s], "Term" -> HoldComplete[t]|>. *)
exhaustiveProof[nodes_, l_, r_] := Module[
	{ks = rangesOf[nodes, {l, r}], open, es, vars, sym, body, proof, st, pf},
	open = Length[ks] < Length[variablesOf[{l, r}]];
	es = Replace[nodes[#], {"RANGE", _, e_} :> e] & /@ ks;
	vars = Table[Unique["n"], Length[ks]];
	sym = Thread["uopVariable" /@ ks -> ("uopConstant"["integerOfNatural"[#]] & /@ vars)];
	body[i_] := If[i > Length[ks], equal["uopValue"[g, l /. sym], "uopValue"[g, r /. sym]],
		forAll[{Typed[vars[[i]], NonNegativeIntegers]}, implies[vars[[i]] < es[[i]], body[i + 1]]]];
	proof[i_, at_] := If[i > Length[ks],
		With[{lv = "uopValue"[g, l /. sym /. at], rv = "uopValue"[g, r /. sym /. at]},
			If[open, "equalityReflexivity"[lv],
				construct["decideSoundness", equal[lv, rv], "integerEqualityDecidable"[lv, rv], "equalityReflexivity"["true"]]]],
		With[{v = vars[[i]], b = body[i + 1] /. at},
			"boundedForAllIntroduction"[Function[{Typed[v, NonNegativeIntegers]}, b], es[[i]],
				Fold["andIntroduction"[#1, proof[i + 1, Append[at, v -> #2]]] &, "trueIntroduction", Range[0, es[[i]] - 1]]]]];
	st = forAll[{Typed[g, NonNegativeIntegers -> Integers]}, body[1]];
	pf = With[{p = proof[1, {}]}, Function[{Typed[g, NonNegativeIntegers -> Integers]}, p]];
	With[{s = st, p = pf}, <|"Statement" -> HoldComplete[s], "Term" -> HoldComplete[p]|>] /.
		{forAll -> ForAll, implies -> Implies, equal -> Equal, construct -> Construct}
]

(* a step's proof as a declaration the kernel checks *)
theorem[name_, p_TypeTheoryProof] := TypeTheoryTheorem[name, p]
theorem[name_, KeyValuePattern[{"Statement" -> HoldComplete[st_], "Term" -> HoldComplete[t_]}]] := TypeTheoryTheorem[name, st, t]

(* the step's proof by method m: a TypeTheoryProof, a statement and term the kernel has
   checked, or a Failure *)
UOpStepProof[env_, nodes_, step_, m_] := Module[{l = asked[nodes, step], r = given[nodes, step], p},
	p = Switch[m,
		"Exhaustive", exhaustiveProof[nodes, l, r],
		"Lemma", lemmaProof[First[step], l, r],
		"Ring" | "Computation", With[{lt = l, rt = r, e = env,
				t = If[m === "Computation" || unfolded[g, l] === unfolded[g, r], {"Introduce"[g], "Reflexivity"},
					{"Introduce"[g], "Change"[unfolded[g, l] == unfolded[g, r]], "Ring"}]},
			TypeTheoryProof[ForAll[{Typed[g, NonNegativeIntegers -> Integers]}, "uopValue"[g, lt] == "uopValue"[g, rt]], e, t]]
	];
	If[AssociationQ[p],
		With[{c = MemoryConstrained[TypeTheoryEnvironment[env, {theorem["uopStep", p]}], 2*10^9, $Aborted]},
			If[Head[c] === TypeTheoryEnvironment, p, c]],
		p]
]

(* C's operations on signed literals, decided in the kernel against the values C gives
   (truncating / and %, < as 0 or 1, IWHERE); the number of cases that fail *)
UOpSemanticsCheck[env_] := Module[{vals = {-7, -6, -1, 0, 1, 6, 7}, divs = {-3, -2, 2, 3}, cases},
	cases = Join[
		Flatten[Table[{"cQuotient"[integerLiteral[x], integerLiteral[y]], integerLiteral[IntegerPart[x/y]]}, {x, vals}, {y, divs}], 1],
		Flatten[Table[{"cRemainder"[integerLiteral[x], integerLiteral[y]], integerLiteral[x - y IntegerPart[x/y]]}, {x, vals}, {y, divs}], 1],
		Flatten[Table[{"integerLessValue"[integerLiteral[x], integerLiteral[y]], integerLiteral[Boole[x < y]]}, {x, vals}, {y, vals}], 1],
		Table[{"integerSelect"[integerLiteral[c], integerLiteral[4], integerLiteral[9]], integerLiteral[If[c != 0, 4, 9]]}, {c, vals}]
	];
	Count[cases, {l_, r_} /; ! finishedQ[With[{e = env}, TypeTheoryProof[l == r, e, {"Decide"}]]]]
]

finishedQ[p_TypeTheoryProof] := p["Goals"] === {}
finishedQ[p_Association] := True
finishedQ[_] := False

UOpReplay[env_, cert_Association] := Module[{nodes = nodeTable[cert], rows, checked},
	rows = Map[
		Function[step, Module[{t = AbsoluteTime[], tried = {}, p = None, m = None},
			Do[
				p = MemoryConstrained[UOpStepProof[env, nodes, step, mm], 2*10^9, $Aborted];
				AppendTo[tried, mm -> If[finishedQ[p], "Proved", p]];
				If[finishedQ[p], m = mm; Break[]],
				{mm, methods[First[step]]}
			];
			<|"Rule" -> First[step], "Method" -> If[m === None, Last[methods[First[step]]], m],
				"Outcome" -> If[m === None, "Failed", "Proved"], "Seconds" -> Round[AbsoluteTime[] - t, 0.001],
				"Detail" -> If[m === None, tried, None], "Proof" -> If[m === None, None, p]|>
		]],
		cert["Steps"]
	];
	(* the kernel checks each finished proof as it declares it a theorem *)
	checked = TypeTheoryEnvironment[env, MapIndexed[theorem["uopStep" <> ToString[First[#2]], #1] &,
		Cases[rows, KeyValuePattern[{"Outcome" -> "Proved", "Proof" -> p_}] :> p]]];
	<|"Rows" -> KeyDrop[rows, "Proof"], "Counts" -> Counts[{#Rule, #Method, #Outcome} & /@ rows],
		"Checked" -> If[Head[checked] === TypeTheoryEnvironment, True, checked]|>
]

End[]
EndPackage[]
