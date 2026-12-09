(* ::Package:: *)

(* KernelCost.wl: a cost semantics beside the value semantics of index expressions, and the cost of the index rules.

   Over tests/atp/uop_rules/UOpCertificate.wl's "uop" type:

     "uopRun"[g, e]     the writer: the pair of e's value and its cost, the number of operations evaluating e performs,
                        by one structural recursion, each operation adding 1 to its operands' costs
     "uopCost"[e]       the cost alone, by structural recursion with no environment

     "uopRunValue"      the writer's value is "uopValue": the cost is beside the value and never changes it
     "uopRunCost"       the writer's cost is "uopCost"[e]
     "uopRunOblivious"  so the cost is the same in every environment: no variable's value changes it (IWHERE
                        evaluates both branches, as the rendered select does)
     "uopAgree"[g1, g2, e]  the proposition that g1 and g2 agree on every variable e reads
     "uopLocal"         environments that agree on what e reads give e one value: a function whose value changes
                        with input k, the others fixed, is computed only by expressions that read k, which is the
                        compulsory traffic under every kernel's bytes

   The index rules of tests/atp/uop_rules/IndexRules.wl, tinygrad's and thvm's, translate onto "costTerm", the syntax
   of an operation count, through IndexRulesOrder.wl's UOp-shaped trees (tinygrad's rules as tinygrad's UOps, where
   x - y is x + y*-1; thvm's with ISUB): a rule's variable is a leaf whose cost is any natural number rho[k] (a subterm
   of any cost), a subterm free of variables is one constant (the simplifier folds it to one CONST), a division or
   remainder costs w and every other operation 1. "costOf"[w, rho, t] is the count. For each rule, w0 is the least
   weight w >= 1 at and above which the right side never costs more than the left, whatever the variables cost, and
   "cost.<ID>" proves ForAll[{w, rho}, w0 <= w => costOf[w, rho, rhs] <= costOf[w, rho, lhs]]. Rules with w0 = 1 never
   cost more under unit costs; rules with w0 > 1 trade a division for cheaper operations; rules with no w0 (a
   variable copied, or a division added) can cost more at every weight and are reported with the difference. Usage,
   with TypeTheory, UOpCertificate.wl, IndexRules.wl and IndexRulesOrder.wl loaded:

     KernelCostReport[] *)

BeginPackage["KernelCost`", {"WolframInstitute`TypeTheory`", "UOpCertificate`", "IndexRules`"}]

KernelCostReport::usage = "KernelCostReport[] declares the writer, its theorems and the cost theorem of each index rule with a least weight, on UOpEnvironment[], and gives <|\"Rows\" -> {{name, outcome, seconds}, ...}, \"Weighted\" -> {{id, w0, difference}, ...} for w0 > 1, \"Growing\" -> {{id, difference}, ...}, \"Untranslated\" -> {id, ...}|>."
RuleCostTerms::usage = "RuleCostTerms[rule] is {lhs, rhs} as costTerm expressions with string heads, or a Failure."
RuleCostDifference::usage = "RuleCostDifference[rule] is the cost of the left side less the right's, a linear form in the division weight w and the variables' costs r[k]."

Begin["`Private`"]

SetAttributes[costTheorem, HoldAll]

proved[environment_, name_, proof_] := Replace[proof, {
	p_TypeTheoryProof /; p["Goals"] === {} :> TypeTheoryEnvironment[environment, {TypeTheoryTheorem[name, p]}],
	other_ :> Failure["NotProved", <|"Theorem" -> name, "Result" -> other|>]
}]

addDeclaration[failure_Failure, _] := failure
addDeclaration[environment_, costTheorem[name_, statement_, Hold[tactics_]]] := proved[environment, name, TypeTheoryProof[statement, environment, tactics]]
addDeclaration[environment_, costTheorem[name_, statement_, tactics_List]] := proved[environment, name, TypeTheoryProof[statement, environment, tactics]]
addDeclaration[environment_, ruleTheorem[name_, HoldComplete[statement_], HoldComplete[change_]]] :=
	proved[environment, name, TypeTheoryProof[statement, environment, {"Introduce"[w, rho, h], "Change"[change], "LinearArithmetic"}]]
addDeclaration[environment_, declaration_] := TypeTheoryEnvironment[environment, {declaration}]

(* the binary constructors of "uop" in order, with the value of each *)
$binary = {"integerAddition", "integerSubtraction", "integerMultiplication", "cQuotient", "cRemainder", "integerLessValue", "integerMultiplication"};

(* the case tactics of a proof by induction on e of an equation between the writer and another recursion: Change to
   the goal with the operands' results as the writer computes them, then rewrite by the induction hypotheses *)
(* tactic lists stay held: evaluated, x + 1 would become 1 + x, which is not the same term *)
join2[Hold[{a___}], Hold[{b___}]] := Hold[{a, b}]
flatHold[hs___Hold] := Fold[join2, Hold[{}], {hs}]
valueCases = flatHold @@ Map[
	With[{v = #}, Hold[{"Introduce"[a, b, ia, ib],
		"Change"[v["uopRun"[env, a]["first"], "uopRun"[env, b]["first"]] == v["uopValue"[env, a], "uopValue"[env, b]]],
		"Rewrite"[ia], "Rewrite"[ib]}]] &,
	$binary];
localCases = flatHold @@ Map[
	With[{v = #}, Hold[{"Introduce"[a, b, ia, ib, h], "Cases"[h], "Introduce"[ha, hb],
		"Change"[v["uopValue"[g1, a], "uopValue"[g1, b]] == v["uopValue"[g2, a], "uopValue"[g2, b]]],
		"Rewrite"[ia[ha]], "Rewrite"[ib[hb]]}]] &,
	$binary];
costCases = flatHold @@ Table[Hold[{"Introduce"[a, b, ia, ib],
		"Change"["uopRun"[env, a]["second"] + "uopRun"[env, b]["second"] + 1 == "uopCost"[a] + "uopCost"[b] + 1],
		"Rewrite"[ia], "Rewrite"[ib]}], Length[$binary]];

$writerDeclarations = {
	TypeTheoryDefinition["uopRun", Typed[
		Function[{Typed[env, NonNegativeIntegers -> Integers], Typed[e, "uop"]},
			InductiveRecursor["uop"][
				Function[{Typed[u, "uop"]}, CartesianProductType[Integers, NonNegativeIntegers]],
				Function[{Typed[c, Integers]}, "pair"[c, 0]],
				Function[{Typed[k, NonNegativeIntegers]}, "pair"[env[k], 0]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerAddition"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerSubtraction"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerMultiplication"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["cQuotient"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["cRemainder"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerLessValue"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rb, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerMultiplication"[ra["first"], rb["first"]], ra["second"] + rb["second"] + 1]],
				Function[{Typed[c, "uop"], Typed[t, "uop"], Typed[f, "uop"], Typed[rc, CartesianProductType[Integers, NonNegativeIntegers]],
						Typed[rt, CartesianProductType[Integers, NonNegativeIntegers]], Typed[rf, CartesianProductType[Integers, NonNegativeIntegers]]},
					"pair"["integerSelect"[rc["first"], rt["first"], rf["first"]], rc["second"] + rt["second"] + rf["second"] + 1]],
				e
			]
		],
		(NonNegativeIntegers -> Integers) -> "uop" -> CartesianProductType[Integers, NonNegativeIntegers]
	]],
	TypeTheoryDefinition["uopCost", Typed[
		Function[{Typed[e, "uop"]},
			InductiveRecursor["uop"][
				Function[{Typed[u, "uop"]}, NonNegativeIntegers],
				Function[{Typed[c, Integers]}, 0],
				Function[{Typed[k, NonNegativeIntegers]}, 0],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[c, "uop"], Typed[t, "uop"], Typed[f, "uop"], Typed[cc, NonNegativeIntegers], Typed[ct, NonNegativeIntegers], Typed[cf, NonNegativeIntegers]}, cc + ct + cf + 1],
				e
			]
		],
		"uop" -> NonNegativeIntegers
	]],
	costTheorem["uopRunValue",
		ForAll[{Typed[env, NonNegativeIntegers -> Integers], Typed[e, "uop"]}, "uopRun"[env, e]["first"] == "uopValue"[env, e]],
		Evaluate[flatHold[
			Hold[{"Introduce"[env, e], "Induction"[e], "Introduce"[c], "Reflexivity", "Introduce"[k], "Reflexivity"}],
			valueCases,
			Hold[{"Introduce"[c, t, f, ic, it, if],
				"Change"["integerSelect"["uopRun"[env, c]["first"], "uopRun"[env, t]["first"], "uopRun"[env, f]["first"]]
					== "integerSelect"["uopValue"[env, c], "uopValue"[env, t], "uopValue"[env, f]]],
				"Rewrite"[ic], "Rewrite"[it], "Rewrite"[if]}]]]],
	costTheorem["uopRunCost",
		ForAll[{Typed[env, NonNegativeIntegers -> Integers], Typed[e, "uop"]}, "uopRun"[env, e]["second"] == "uopCost"[e]],
		Evaluate[flatHold[
			Hold[{"Introduce"[env, e], "Induction"[e], "Introduce"[c], "Reflexivity", "Introduce"[k], "Reflexivity"}],
			costCases,
			Hold[{"Introduce"[c, t, f, ic, it, if],
				"Change"["uopRun"[env, c]["second"] + "uopRun"[env, t]["second"] + "uopRun"[env, f]["second"] + 1 == "uopCost"[c] + "uopCost"[t] + "uopCost"[f] + 1],
				"Rewrite"[ic], "Rewrite"[it], "Rewrite"[if]}]]]],
	costTheorem["uopRunOblivious",
		ForAll[{Typed[g1, NonNegativeIntegers -> Integers], Typed[g2, NonNegativeIntegers -> Integers], Typed[e, "uop"]},
			"uopRun"[g1, e]["second"] == "uopRun"[g2, e]["second"]],
		{"Introduce"[g1, g2, e], "Rewrite"["uopRunCost"[g1, e]], "Rewrite"["uopRunCost"[g2, e]]}],
	TypeTheoryDefinition["uopAgree", Typed[
		Function[{Typed[g1, NonNegativeIntegers -> Integers], Typed[g2, NonNegativeIntegers -> Integers], Typed[e, "uop"]},
			InductiveRecursor["uop"][
				Function[{Typed[u, "uop"]}, TypeUniverse[0]],
				Function[{Typed[c, Integers]}, True],
				Function[{Typed[k, NonNegativeIntegers]}, g1[k] == g2[k]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[a, "uop"], Typed[b, "uop"], Typed[ra, TypeUniverse[0]], Typed[rb, TypeUniverse[0]]}, And[ra, rb]],
				Function[{Typed[c, "uop"], Typed[t, "uop"], Typed[f, "uop"], Typed[rc, TypeUniverse[0]], Typed[rt, TypeUniverse[0]], Typed[rf, TypeUniverse[0]]},
					And[rc, And[rt, rf]]],
				e
			]
		],
		(NonNegativeIntegers -> Integers) -> (NonNegativeIntegers -> Integers) -> "uop" -> TypeUniverse[0]
	]],
	costTheorem["uopLocal",
		ForAll[{Typed[g1, NonNegativeIntegers -> Integers], Typed[g2, NonNegativeIntegers -> Integers], Typed[e, "uop"]},
			Implies["uopAgree"[g1, g2, e], "uopValue"[g1, e] == "uopValue"[g2, e]]],
		Evaluate[flatHold[
			Hold[{"Introduce"[g1, g2, e], "Induction"[e], "Introduce"[c, h], "Reflexivity", "Introduce"[k, h], "Exact"[h]}],
			localCases,
			Hold[{"Introduce"[c, t, f, ic, it, if, h], "Cases"[h], "Introduce"[hc, h2], "Cases"[h2], "Introduce"[ht, hf],
				"Change"["integerSelect"["uopValue"[g1, c], "uopValue"[g1, t], "uopValue"[g1, f]]
					== "integerSelect"["uopValue"[g2, c], "uopValue"[g2, t], "uopValue"[g2, f]]],
				"Rewrite"[ic[hc]], "Rewrite"[it[ht]], "Rewrite"[if[hf]]}]]]],
	TypeTheoryInductiveType["costTerm", TypeUniverse[1], {
		"costLeaf" -> ForAll[{Typed[k, NonNegativeIntegers]}, "costTerm"],
		"costConstant" -> "costTerm",
		"costOp1" -> ForAll[{Typed[a, "costTerm"]}, "costTerm"],
		"costOp2" -> ForAll[{Typed[a, "costTerm"], Typed[b, "costTerm"]}, "costTerm"],
		"costOp3" -> ForAll[{Typed[a, "costTerm"], Typed[b, "costTerm"], Typed[c, "costTerm"]}, "costTerm"],
		"costDivide" -> ForAll[{Typed[a, "costTerm"], Typed[b, "costTerm"]}, "costTerm"]
	}],
	TypeTheoryDefinition["costOf", Typed[
		Function[{Typed[w, NonNegativeIntegers], Typed[r, NonNegativeIntegers -> NonNegativeIntegers], Typed[t, "costTerm"]},
			InductiveRecursor["costTerm"][
				Function[{Typed[u, "costTerm"]}, NonNegativeIntegers],
				Function[{Typed[k, NonNegativeIntegers]}, r[k]],
				0,
				Function[{Typed[a, "costTerm"], Typed[ca, NonNegativeIntegers]}, ca + 1],
				Function[{Typed[a, "costTerm"], Typed[b, "costTerm"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + 1],
				Function[{Typed[a, "costTerm"], Typed[b, "costTerm"], Typed[c, "costTerm"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers], Typed[cc, NonNegativeIntegers]}, ca + cb + cc + 1],
				Function[{Typed[a, "costTerm"], Typed[b, "costTerm"], Typed[ca, NonNegativeIntegers], Typed[cb, NonNegativeIntegers]}, ca + cb + w],
				t
			]
		],
		NonNegativeIntegers -> (NonNegativeIntegers -> NonNegativeIntegers) -> "costTerm" -> NonNegativeIntegers
	]]
};

(* ---- the rules as cost terms ---- *)

(* IndexRulesOrder's trees: {"C"} a constant (literals, the rule's constants, symbols a hypothesis fixes from them,
   symbols of the right side only, host folds, and every subterm free of variables), {"v", name} a variable, {op, ...}
   an operation; tinygrad's rules in tinygrad's UOps (x - y is x + y*-1), thvm's with ISUB *)
toCost[{"C"}] := "costConstant"
toCost[{"v", name_}] := "costLeaf"[leafIndex[name]]
toCost[{"div" | "mod", a_, b_}] := "costDivide"[toCost[a], toCost[b]]
toCost[{_, a_}] := "costOp1"[toCost[a]]
toCost[{_, a_, b_}] := "costOp2"[toCost[a], toCost[b]]
toCost[{_, a_, b_, c_}] := "costOp3"[toCost[a], toCost[b], toCost[c]]

leafIndex[name_String] := Lookup[$leaves, name, ($leaves[name] = Length[$leaves])]

RuleCostTerms[rule_] := If[! KeyExistsQ[rule, "LHS"] || ! KeyExistsQ[rule, "RHS"], Failure["NoRewrite", <|"ID" -> rule["ID"]|>],
	With[{trees = IndexRulesOrder`IndexRuleTerms[rule, If[StringStartsQ[rule["ID"], "th."], "thvm", "tinygrad"]]},
		If[FailureQ[trees], trees, Block[{$leaves = <||>}, toCost /@ trees]]]]

(* the computed normal form of costOf[w, rho, t], with an inert plus, as the recursion's cases write it *)
unfold["costLeaf"[k_]] := rho[k]
unfold["costConstant"] := 0
unfold["costOp1"[a_]] := plus[unfold[a], 1]
unfold["costOp2"[a_, b_]] := plus[unfold[a], unfold[b], 1]
unfold["costOp3"[a_, b_, c_]] := plus[unfold[a], unfold[b], unfold[c], 1]
unfold["costDivide"[a_, b_]] := plus[unfold[a], unfold[b], w]

RuleCostDifference[rule_] := With[{terms = RuleCostTerms[rule]},
	If[FailureQ[terms], terms, Expand[(unfold[terms[[1]]] - unfold[terms[[2]]]) /. {plus -> Plus, rho[k_] :> r[k]}]]]

(* d = alpha + beta w + sum gamma_k r[k]: the least weight w0 >= 1 of a division at and above which d >= 0 for every
   cost of the variables, or Infinity *)
leastWeight[d_] := Module[{vars = Union[Cases[d, _r, {0, Infinity}]], alpha, beta},
	alpha = d /. {r[_] -> 0, w -> 0};
	beta = Coefficient[d /. r[_] -> 0, w];
	Which[
		AnyTrue[vars, Coefficient[d, #] < 0 &], Infinity,
		beta >= 0 && alpha + beta >= 0, 1,
		beta > 0, Ceiling[-alpha / beta],
		True, Infinity]]

ruleTheoremOf[rule_, w0_] := With[{terms = RuleCostTerms[rule], id = rule["ID"]},
	With[{l = terms[[1]], rr = terms[[2]], ul = unfold[terms[[1]]], ur = unfold[terms[[2]]]},
		ruleTheorem["cost." <> id,
			HoldComplete[ForAll[{Typed[w, NonNegativeIntegers], Typed[rho, NonNegativeIntegers -> NonNegativeIntegers]},
				Implies[w0 <= w, "costOf"[w, rho, rr] <= "costOf"[w, rho, l]]]],
			HoldComplete[LessEqual[ur, ul]] /. plus -> Plus]]]

KernelCostReport[] := Module[{env = UOpEnvironment[], rows = {}, weights = {}, growing = {}, untranslated = {}, decls},
	decls = Join[$writerDeclarations,
		Flatten[Reap[Scan[
			Function[rule, With[{d = RuleCostDifference[rule]},
				Which[
					FailureQ[d] && d[[1]] === "NoRewrite", Null,
					FailureQ[d], AppendTo[untranslated, rule["ID"]],
					leastWeight[d] < Infinity,
						If[leastWeight[d] > 1, AppendTo[weights, {rule["ID"], leastWeight[d], d}]];
						Sow[ruleTheoremOf[rule, leastWeight[d]]],
					True, AppendTo[growing, {rule["ID"], d}]]]],
			IndexRules`$IndexRules]][[2]]]];
	Do[
		Module[{t, next},
			{t, next} = AbsoluteTiming[addDeclaration[env, declaration]];
			AppendTo[rows, {declarationName[declaration], If[FailureQ[next], next, "Proved"], Round[t, 0.01]}];
			If[! FailureQ[next], env = next]
		],
		{declaration, decls}];
	<|"Rows" -> rows, "Weighted" -> weights, "Growing" -> growing, "Untranslated" -> untranslated|>
]

declarationName[costTheorem[name_, __]] := name
declarationName[ruleTheorem[name_, __]] := name
declarationName[TypeTheoryDefinition[name_, __]] := name
declarationName[TypeTheoryInductiveType[name_, __]] := name
declarationName[other_] := Head[other]

End[]
EndPackage[]
