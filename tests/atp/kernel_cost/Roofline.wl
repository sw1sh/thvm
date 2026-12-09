(* ::Package:: *)

(* Roofline.wl: the roofline lower bound from a machine's capacities per cycle, the distinct elements an affine index
   reads, and the soundness of pruning a search by lower bounds.

     "usageTotal"[u, t]     the use of one resource over the cycles 0, ..., t-1, u[s] its use in cycle s
     "capacityBound"        if no cycle uses more than c, t cycles use at most c t; read with units for cycles, n units
                            of capacity c each give at most c n in one cycle
     "roofline"             a run of t cycles that meets a demand w of a resource whose capacity is c per cycle has
                            w <= c t: the time is at least the demand over the capacity, for each resource, and so at
                            least the largest of these quotients
     "affineValue"[c, x, k] the sum of c[j] x[j] for j < k: the element an index with coefficients c reads at the
                            point x of its loop axes
     "affineMonotone"       x <= d on every axis gives affineValue[c, x, k] <= affineValue[c, d, k]
     "affineStep"           a, b <= s < c and a + c i == b + c j give i == j and a == b
     "mixedRadixInjective"  if each coefficient exceeds the span of those before it, c[j] > affineValue[c, d, j], the
                            index reads distinct elements at distinct points of the box x <= d, so it reads as many
                            distinct elements as the box has points, the product of d[j] + 1
     "pruneSound"           if every candidate measures at least its floor less one tick of the timer, a candidate
                            whose floor exceeds the best time by more than a tick measures slower than the best

   Usage, with TypeTheory loaded:

     RooflineReport[] *)

BeginPackage["Roofline`", {"WolframInstitute`TypeTheory`"}]

RooflineReport::usage = "RooflineReport[] declares the roofline theorems on TypeTheoryEnvironment[\"Integers\"] and gives {{name, outcome, seconds}, ...}."

Begin["`Private`"]

proved[environment_, name_, proof_] := Replace[proof, {
	p_TypeTheoryProof /; p["Goals"] === {} :> TypeTheoryEnvironment[environment, {TypeTheoryTheorem[name, p]}],
	other_ :> Failure["NotProved", <|"Theorem" -> name, "Result" -> other|>]
}]

SetAttributes[theorem, HoldAll]

addDeclaration[failure_Failure, _] := failure
addDeclaration[environment_, theorem[name_, statement_, tactics_]] := proved[environment, name, TypeTheoryProof[statement, environment, tactics]]
addDeclaration[environment_, declaration_] := TypeTheoryEnvironment[environment, {declaration}]

declarationName[theorem[name_, __]] := name
declarationName[TypeTheoryDefinition[name_, __]] := name

(* the declarations stay held, statements and tactics alike: evaluated, 0 <= c * 0 would become True and x + 1 would
   become 1 + x; N0 abbreviates the natural numbers and below[j, k, p] says that every j < k satisfies p *)
$declarations = ReleaseHold[Hold[{
	TypeTheoryDefinition["usageTotal", Typed[
		Function[{Typed[u, N0 -> N0], Typed[t, N0]},
			InductiveRecursor[N0][Function[{Typed[i, N0]}, N0], 0, Function[{Typed[k, N0], Typed[r, N0]}, r + u[k]], t]],
		(N0 -> N0) -> N0 -> N0]],
	theorem["capacityBound",
		ForAll[{Typed[u, N0 -> N0], Typed[c, N0], Typed[t, N0]}, Implies[below[s, t, u[s] <= c], "usageTotal"[u, t] <= c * t]],
		{"Introduce"[u, c, t], "Induction"[t],
			"Introduce"[h], "Change"[0 <= c * 0], "NonlinearArithmetic",
			"Introduce"[k, ih, h],
			"Have"[hk, u[k] <= c], "Apply"[h], "LinearArithmetic",
			"Have"[hs, below[s, k, u[s] <= c]], "Introduce"[s, hlt], "Apply"[h], "LinearArithmetic",
			"Have"[hi, "usageTotal"[u, k] <= c * k], "Exact"[ih[hs]],
			"Change"["usageTotal"[u, k] + u[k] <= c * (k + 1)], "NonlinearArithmetic"}],
	theorem["roofline",
		ForAll[{Typed[u, N0 -> N0], Typed[c, N0], Typed[t, N0], Typed[w, N0]},
			Implies[below[s, t, u[s] <= c], Implies[w <= "usageTotal"[u, t], w <= c * t]]],
		{"Introduce"[u, c, t, w, h, hw], "Have"[hb, "usageTotal"[u, t] <= c * t], "Exact"["capacityBound"[u, c, t, h]],
			"NonlinearArithmetic"}],
	TypeTheoryDefinition["affineValue", Typed[
		Function[{Typed[c, N0 -> N0], Typed[x, N0 -> N0], Typed[k, N0]},
			InductiveRecursor[N0][Function[{Typed[i, N0]}, N0], 0, Function[{Typed[m, N0], Typed[r, N0]}, r + c[m] * x[m]], k]],
		(N0 -> N0) -> (N0 -> N0) -> N0 -> N0]],
	theorem["affineMonotone",
		ForAll[{Typed[c, N0 -> N0], Typed[x, N0 -> N0], Typed[d, N0 -> N0], Typed[k, N0]},
			Implies[below[j, k, x[j] <= d[j]], "affineValue"[c, x, k] <= "affineValue"[c, d, k]]],
		{"Introduce"[c, x, d, k], "Induction"[k],
			"Introduce"[h], "Change"[0 <= 0], "LinearArithmetic",
			"Introduce"[m, ih, h],
			"Have"[hm, x[m] <= d[m]], "Apply"[h], "LinearArithmetic",
			"Have"[hs, below[j, m, x[j] <= d[j]]], "Introduce"[j, hj], "Apply"[h], "LinearArithmetic",
			"Have"[hi, "affineValue"[c, x, m] <= "affineValue"[c, d, m]], "Exact"[ih[hs]],
			"Have"[hc, 0 <= c[m]], "LinearArithmetic",
			"Change"["affineValue"[c, x, m] + c[m] * x[m] <= "affineValue"[c, d, m] + c[m] * d[m]], "NonlinearArithmetic"}],
	theorem["affineStep",
		ForAll[{Typed[a, N0], Typed[b, N0], Typed[i, N0], Typed[j, N0], Typed[c, N0], Typed[s, N0]},
			Implies[a <= s, Implies[b <= s, Implies[s < c, Implies[a + c * i == b + c * j, And[i == j, a == b]]]]]],
		{"Introduce"[a, b, i, j, c, s, ha, hb, hs, he],
			"Have"[hij, i == j],
				"Cases"["lessEqualTotality"[i, j]],
					"Introduce"[h1], "Cases"["lessEqualTotality"[j, i]],
						"Introduce"[h2], "LinearArithmetic",
						"Introduce"[h2], "Have"[hf, Typed[False, TypeUniverse[0]]], "NonlinearArithmetic", "Cases"[hf],
					"Introduce"[h1], "Have"[hf, Typed[False, TypeUniverse[0]]], "NonlinearArithmetic", "Cases"[hf],
			"Have"[hcij, c * i == c * j], "Rewrite"[hij],
			"Constructor", "Exact"[hij], "LinearArithmetic"}],
	theorem["mixedRadixInjective",
		ForAll[{Typed[c, N0 -> N0], Typed[d, N0 -> N0], Typed[x, N0 -> N0], Typed[y, N0 -> N0], Typed[k, N0]},
			Implies[below[j, k, x[j] <= d[j]], Implies[below[j, k, y[j] <= d[j]], Implies[below[j, k, "affineValue"[c, d, j] < c[j]],
				Implies["affineValue"[c, x, k] == "affineValue"[c, y, k], below[j, k, x[j] == y[j]]]]]]],
		{"Introduce"[c, d, x, y, k], "Induction"[k],
			"Introduce"[hx, hy, hc, he, j, hj], "LinearArithmetic",
			"Introduce"[m, ih, hx, hy, hc, he],
			"Have"[hxm, below[j, m, x[j] <= d[j]]], "Introduce"[j, hj], "Apply"[hx], "LinearArithmetic",
			"Have"[hym, below[j, m, y[j] <= d[j]]], "Introduce"[j, hj], "Apply"[hy], "LinearArithmetic",
			"Have"[hcm, below[j, m, "affineValue"[c, d, j] < c[j]]], "Introduce"[j, hj], "Apply"[hc], "LinearArithmetic",
			"Have"[ha, "affineValue"[c, x, m] <= "affineValue"[c, d, m]], "Exact"["affineMonotone"[c, x, d, m, hxm]],
			"Have"[hb, "affineValue"[c, y, m] <= "affineValue"[c, d, m]], "Exact"["affineMonotone"[c, y, d, m, hym]],
			"Have"[hs, "affineValue"[c, d, m] < c[m]], "Apply"[hc], "LinearArithmetic",
			"Have"[hstep, And[x[m] == y[m], "affineValue"[c, x, m] == "affineValue"[c, y, m]]],
				"Exact"["affineStep"["affineValue"[c, x, m], "affineValue"[c, y, m], x[m], y[m], c[m], "affineValue"[c, d, m], ha, hb, hs, he]],
			"Cases"[hstep], "Introduce"[hxy, hrest, j, hj],
			"Cases"["lessEqualTotality"[m, j]],
				"Introduce"[h1], "Have"[hjm, j == m], "LinearArithmetic", "Rewrite"[hjm], "Exact"[hxy],
				"Introduce"[h1], "Exact"[ih[hxm, hym, hcm, hrest, j, h1]]}],
	theorem["pruneSound",
		ForAll[{Typed[m, N0 -> N0], Typed[f, N0 -> N0], Typed[b, N0], Typed[j, N0]},
			Implies[ForAll[{Typed[i, N0]}, f[i] <= m[i] + 1], Implies[m[b] + 1 < f[j], m[b] < m[j]]]],
		{"Introduce"[m, f, b, j, h, hj], "Have"[hf, f[j] <= m[j] + 1], "Exact"[h[j]], "LinearArithmetic"}]
}] /. {N0 -> NonNegativeIntegers, below[j_, k_, p_] :> ForAll[{Typed[j, NonNegativeIntegers]}, Implies[j < k, p]]}];

RooflineReport[] := Module[{env = TypeTheoryEnvironment["Integers"], rows = {}},
	Do[
		Module[{t, next},
			{t, next} = AbsoluteTiming[addDeclaration[env, declaration]];
			AppendTo[rows, {declarationName[declaration], If[FailureQ[next], next, "Proved"], Round[t, 0.01]}];
			If[! FailureQ[next], env = next]
		],
		{declaration, $declarations}];
	rows
]

End[]
EndPackage[]
