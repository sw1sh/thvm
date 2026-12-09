(* ::Package:: *)

(* SmallFloats.wl: the small floating-point formats of kernels, BF16, FP16, FP8 (E4M3, E5M2) and E2M1 (NVFP4's
   elements), as TypeTheory theorems over the natural numbers, for every mantissa width at once.

   A format with m mantissa bits has the non-negative finite values floatValue[m, e, f] for an exponent field e and a
   mantissa field f < 2^m, in units of its least subnormal (2^(1 - bias - m)):

     floatValue[m, 0, f]      == f                    subnormal
     floatValue[m, k + 1, f]  == (2^m + f) 2^k         normal

   The next pattern's value is floatGap[e] higher, 1 for e = 0 and 2^(e - 1) above, within a binade and across into
   the next ("floatGapWithin", "floatGapCarry"), so the values increase with the pattern. A normal value is at least
   2^m times its gap, and the error bounds follow: an input x = n / c (c a power of two scaling the input onto the
   integers) at most halfway from a normal value r to its neighbour, the test the rounding to nearest makes, is within
   2^-(m + 1) |x| of r, above r ("floatErrorAbove") and below it, with the gap below halved under a power of two
   ("floatErrorBelow", "floatErrorBelowPower"); among the subnormals the gap is one unit, so the error is at most half
   a unit. "floatNearestAbove" and "floatNearestBelow" turn the nearest value, the one no farther from x than its
   neighbour, into that halfway test.

   tests/atp/probe_float_rounding.c holds every thvm conversion to the nearest value by the same definition, on every
   f32 input; docs/research/rounding.md. Usage, with TypeTheory loaded:

     SmallFloatEnvironment[]          (* the environment, every theorem checked by the kernel *) *)

BeginPackage["SmallFloats`", {"WolframInstitute`TypeTheory`"}]

SmallFloatEnvironment::usage = "SmallFloatEnvironment[] is TypeTheory's integers with the small-float declarations, each theorem proved by its tactics and checked by the kernel, or the first Failure."
$SmallFloatTheorems::usage = "$SmallFloatTheorems is the list of the names of the small-float theorems."
SmallFloatReport::usage = "SmallFloatReport[] declares each definition and theorem in turn and gives <|\"Rows\" -> {{name, outcome, seconds}, ...}, \"Environment\" -> env|>, a theorem that fails reported and left out."
$SmallFloatFormats::usage ="$SmallFloatFormats gives each format's mantissa bits m, exponent bias and largest finite pattern {e, f}."

Begin["`Private`"]

SetAttributes[floatTheorem, HoldAll]

addDeclaration[failure_Failure, _] := failure
addDeclaration[environment_, floatTheorem[name_, statement_, tactics_List]] :=
	Replace[TypeTheoryProof[statement, environment, tactics], {
		p_TypeTheoryProof /; p["Goals"] === {} :> TypeTheoryEnvironment[environment, {TypeTheoryTheorem[name, p]}],
		other_ :> Failure["NotProved", <|"Theorem" -> name, "Result" -> other|>]
	}]
addDeclaration[environment_, declaration_] := TypeTheoryEnvironment[environment, {declaration}]

$SmallFloatFormats = <|
	"BF16" -> <|"m" -> 7, "Bias" -> 127, "Largest" -> {254, 127}|>,
	"FP16" -> <|"m" -> 10, "Bias" -> 15, "Largest" -> {30, 1023}|>,
	"E4M3" -> <|"m" -> 3, "Bias" -> 7, "Largest" -> {15, 6}|>,
	"E5M2" -> <|"m" -> 2, "Bias" -> 15, "Largest" -> {30, 3}|>,
	"E2M1" -> <|"m" -> 1, "Bias" -> 1, "Largest" -> {3, 1}|>
|>

$declarations = {
	TypeTheoryDefinition["floatValue", Typed[
		Function[{Typed[m, NonNegativeIntegers], Typed[e, NonNegativeIntegers], Typed[f, NonNegativeIntegers]},
			InductiveRecursor[NonNegativeIntegers][Function[{Typed[j, NonNegativeIntegers]}, NonNegativeIntegers], f,
				Function[{Typed[k, NonNegativeIntegers], Typed[previous, NonNegativeIntegers]}, (2^m + f) 2^k], e]],
		NonNegativeIntegers -> NonNegativeIntegers -> NonNegativeIntegers -> NonNegativeIntegers]],
	TypeTheoryDefinition["floatGap", Typed[
		Function[{Typed[e, NonNegativeIntegers]},
			InductiveRecursor[NonNegativeIntegers][Function[{Typed[j, NonNegativeIntegers]}, NonNegativeIntegers], 1,
				Function[{Typed[k, NonNegativeIntegers], Typed[previous, NonNegativeIntegers]}, 2^k], e]],
		NonNegativeIntegers -> NonNegativeIntegers]],
	floatTheorem["floatPowerPositive", ForAll[{Typed[k, NonNegativeIntegers]}, 1 <= 2^k],
		{"Introduce"[k], "Induction"[k], "Decide", "Introduce"[j, ih], "Change"[1 <= 2^j * 2], "LinearArithmetic"}],
	floatTheorem["floatScaling",
		ForAll[{Typed[a, NonNegativeIntegers], Typed[b, NonNegativeIntegers], Typed[p, NonNegativeIntegers]}, Implies[a <= b, a p <= b p]],
		{"Introduce"[a, b, p, h], "Have"[z, 0 <= p], "LinearArithmetic", "NonlinearArithmetic"}],
	floatTheorem["floatValueNormal",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers]}, "floatValue"[m, k + 1, f] == (2^m + f) 2^k],
		{"Introduce"[m, k, f], "Reflexivity"}],
	floatTheorem["floatGapPositive", ForAll[{Typed[e, NonNegativeIntegers]}, 1 <= "floatGap"[e]],
		{"Introduce"[e], "Cases"[e], "Decide", "Introduce"[k], "Change"[1 <= 2^k], "Exact"["floatPowerPositive"[k]]}],
	(* the next value within a binade *)
	floatTheorem["floatGapWithin",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[e, NonNegativeIntegers], Typed[f, NonNegativeIntegers]},
			"floatValue"[m, e, f + 1] == "floatValue"[m, e, f] + "floatGap"[e]],
		{"Introduce"[m, e, f], "Cases"[e], "Reflexivity",
			"Introduce"[k], "Change"[(2^m + (f + 1)) 2^k == (2^m + f) 2^k + 2^k], "Ring"}],
	(* the next value across into the next binade, from the largest mantissa field f = 2^m - 1 *)
	floatTheorem["floatGapCarry",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[e, NonNegativeIntegers], Typed[f, NonNegativeIntegers]},
			Implies[f + 1 == 2^m, "floatValue"[m, e + 1, 0] == "floatValue"[m, e, f] + "floatGap"[e]]],
		{"Introduce"[m, e, f, h], "Cases"[e],
			"Change"[(2^m + 0) 1 == f + 1], "LinearArithmetic",
			"Introduce"[k], "Change"[(2^m + 0) 2^(k + 1) == (2^m + f) 2^k + 2^k],
			"Have"[w, 2^(k + 1) == 2^k 2], "Reflexivity", "Rewrite"[w], "PolynomialReduce"}],
	(* a normal value is at least 2^m times its gap *)
	floatTheorem["floatGapNormal",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers]},
			2^m "floatGap"[k + 1] <= "floatValue"[m, k + 1, f]],
		{"Introduce"[m, k, f], "Change"[2^m 2^k <= (2^m + f) 2^k], "Have"[z, 0 <= f 2^k], "LinearArithmetic", "LinearArithmetic"}],
	(* x = n / c at or above the normal value r, at most halfway to the next value r + 2^k: within 2^-(m + 1) x of r *)
	floatTheorem["floatErrorAbove",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers],
				Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[n == c ((2^m + f) 2^k) + d, Implies[d + d <= c 2^k, 2^m (d + d) <= n]]],
		{"Introduce"[m, k, f, c, d, n, h1, h2],
			"Have"[s, (d + d) 2^m <= (c 2^k) 2^m], "Exact"["floatScaling"[d + d, c 2^k, 2^m, h2]],
			"Have"[z, 0 <= c (f 2^k)], "LinearArithmetic",
			"LinearArithmetic"}],
	(* x below a normal value r with a nonzero mantissa field, at most halfway down to r - 2^k *)
	floatTheorem["floatErrorBelow",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers],
				Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[n + d == c ((2^m + (f + 1)) 2^k), Implies[d + d <= c 2^k, 2^m (d + d) <= n]]],
		{"Introduce"[m, k, f, c, d, n, h1, h2],
			"Have"[s, (d + d) 2^m <= (c 2^k) 2^m], "Exact"["floatScaling"[d + d, c 2^k, 2^m, h2]],
			"Have"[z, 0 <= c (f 2^k)], "LinearArithmetic",
			"LinearArithmetic"}],
	(* x below the power of two r = 2^m 2^(k + 1), at most halfway down to the largest value below, r - 2^k *)
	floatTheorem["floatErrorBelowPower",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers],
				Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[n + d == c ((2^m + 0) 2^(k + 1)), Implies[d + d <= c 2^k, 2^m (d + d) <= n]]],
		{"Introduce"[m, k, c, d, n, h1, h2],
			"Have"[w, 2^(k + 1) == 2^k 2], "Reflexivity", "Rewrite"[w, "At" -> h1],
			"Have"[s, (d + d) 2^m <= (c 2^k) 2^m], "Exact"["floatScaling"[d + d, c 2^k, 2^m, h2]],
			"Have"[u, 1 (c 2^k) <= 2^m (c 2^k)], "Exact"["floatScaling"[1, 2^m, c 2^k, "floatPowerPositive"[m]]],
			"LinearArithmetic"}],
	(* the order of two naturals as a case split, as Library/Rationals.wl has them *)
	floatTheorem["floatBooleanCases", ForAll[{Typed[b, Booleans]}, Or[b == "true", b == "false"]],
		{"Introduce"[b], "Cases"[b], "Exact"["orIntroductionRight"["equalityReflexivity"["false"]]], "Exact"["orIntroductionLeft"["equalityReflexivity"["true"]]]}],
	floatTheorem["floatLessOfNotLessEqual", ForAll[{Typed[a, NonNegativeIntegers]}, ForAll[{Typed[b, NonNegativeIntegers]}, Implies[Not[b <= a], a + 1 <= b]]],
		{"Introduce"[a], "Induction"[a],
			"Introduce"[b], "Cases"[b],
			"Introduce"[h], "Exact"["falseElimination"[h["lessEqualZero"[0]]]],
			"Introduce"[n, h], "LinearArithmetic",
			"Introduce"[j, ih, b], "Cases"[b],
			"Introduce"[h], "Exact"["falseElimination"[h["lessEqualZero"[j + 1]]]],
			"Introduce"[c, h],
			"Have"[g, Not[c <= j]],
			"Introduce"[k], "Have"[k1, c + 1 <= j + 1], "LinearArithmetic", "Exact"[h[k1]],
			"Have"[l, j + 1 <= c], "Exact"[ih[c][g]],
			"LinearArithmetic"}],
	(* the nearest value: x = r + d / c no farther from r than from r + g (squared distances) is at most halfway;
	   past halfway, 2 d >= c g + 1, times c g, contradicts the distances *)
	floatTheorem["floatNearestAbove",
		ForAll[{Typed[c, NonNegativeIntegers], Typed[g, NonNegativeIntegers], Typed[r, NonNegativeIntegers], Typed[d, NonNegativeIntegers]},
			Implies[1 <= c, Implies[1 <= g,
				Implies[(c r) (c r) + 2 (c (r + g)) (c r + d) <= (c (r + g)) (c (r + g)) + 2 (c r) (c r + d), d + d <= c g]]]],
		{"Introduce"[c, g, r, d, h1, h2, h3],
			"Have"[cg, 1 c <= g c], "Exact"["floatScaling"[1, g, c, h2]],
			"Cases"["floatBooleanCases"["lessEqual"[d + d, c g]]],
			"Introduce"[t], "Exact"["lessEqualTrue"[d + d, c g, t]],
			"Introduce"[t], "Have"[l, c g + 1 <= d + d], "Exact"["floatLessOfNotLessEqual"[c g][d + d]["lessEqualFalse"[d + d, c g, t]]],
			"Have"[q, (c g + 1) (g c) <= (d + d) (g c)], "Exact"["floatScaling"[c g + 1, d + d, g c, l]],
			"Have"[contradiction, Typed[False, TypeUniverse[0]]], "LinearArithmetic",
			"Exact"["falseElimination"[contradiction]]}],
	(* x = n / c, n + d == c r, below r = s + h and no farther from r than from s *)
	floatTheorem["floatNearestBelow",
		ForAll[{Typed[c, NonNegativeIntegers], Typed[h, NonNegativeIntegers], Typed[s, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[1 <= c, Implies[1 <= h, Implies[n + d == c (s + h),
				Implies[(c (s + h)) (c (s + h)) + 2 (c s) n <= (c s) (c s) + 2 (c (s + h)) n, d + d <= c h]]]]],
		{"Introduce"[c, h, s, d, n, h1, h2, h3, h4],
			"Have"[ch, 1 c <= h c], "Exact"["floatScaling"[1, h, c, h2]],
			"Have"[e, (n + d) (h c) == (c (s + h)) (h c)], "Rewrite"[h3],
			"Cases"["floatBooleanCases"["lessEqual"[d + d, c h]]],
			"Introduce"[t], "Exact"["lessEqualTrue"[d + d, c h, t]],
			"Introduce"[t], "Have"[l, c h + 1 <= d + d], "Exact"["floatLessOfNotLessEqual"[c h][d + d]["lessEqualFalse"[d + d, c h, t]]],
			"Have"[q, (c h + 1) (h c) <= (d + d) (h c)], "Exact"["floatScaling"[c h + 1, d + d, h c, l]],
			"Have"[contradiction, Typed[False, TypeUniverse[0]]], "LinearArithmetic",
			"Exact"["falseElimination"[contradiction]]}],
	(* the standard model: the nearest value r to x = n / c, x at or above the normal value r = (2^m + f) 2^k and no
	   farther from it than from the next value r + 2^k, is within 2^-(m + 1) x of x *)
	floatTheorem["floatStandardModelAbove",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers], Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers]},
			Implies[1 <= c,
				Implies[(c ((2^m + f) 2^k)) (c ((2^m + f) 2^k)) + 2 (c ((2^m + f) 2^k + 2^k)) (c ((2^m + f) 2^k) + d)
						<= (c ((2^m + f) 2^k + 2^k)) (c ((2^m + f) 2^k + 2^k)) + 2 (c ((2^m + f) 2^k)) (c ((2^m + f) 2^k) + d),
					2^m (d + d) <= c ((2^m + f) 2^k) + d]]],
		{"Introduce"[m, k, f, c, d, h1, h2],
			"Have"[half, d + d <= c 2^k], "Exact"["floatNearestAbove"[c, 2^k, (2^m + f) 2^k, d, h1, "floatPowerPositive"[k], h2]],
			"Exact"["floatErrorAbove"[m, k, f, c, d, c ((2^m + f) 2^k) + d, "equalityReflexivity"[c ((2^m + f) 2^k) + d], half]]}],
	(* x below r = s + 2^k, s = (2^m + f) 2^k the value below r, no farther from r than from s *)
	floatTheorem["floatStandardModelBelow",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers], Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[1 <= c, Implies[n + d == c ((2^m + f) 2^k + 2^k),
				Implies[(c ((2^m + f) 2^k + 2^k)) (c ((2^m + f) 2^k + 2^k)) + 2 (c ((2^m + f) 2^k)) n
						<= (c ((2^m + f) 2^k)) (c ((2^m + f) 2^k)) + 2 (c ((2^m + f) 2^k + 2^k)) n,
					2^m (d + d) <= n]]]],
		{"Introduce"[m, k, f, c, d, n, h1, h2, h3],
			"Have"[half, d + d <= c 2^k], "Exact"["floatNearestBelow"[c, 2^k, (2^m + f) 2^k, d, n, h1, "floatPowerPositive"[k], h2, h3]],
			"Have"[eq, n + d == c ((2^m + (f + 1)) 2^k)], "LinearArithmetic",
			"Exact"["floatErrorBelow"[m, k, f, c, d, n, eq, half]]}],
	(* the same below the power of two r = 2^m 2^(k + 1), s = (2^m + f) 2^k with f = 2^m - 1 the largest value below *)
	floatTheorem["floatStandardModelBelowPower",
		ForAll[{Typed[m, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[f, NonNegativeIntegers], Typed[c, NonNegativeIntegers], Typed[d, NonNegativeIntegers], Typed[n, NonNegativeIntegers]},
			Implies[f + 1 == 2^m, Implies[1 <= c, Implies[n + d == c ((2^m + f) 2^k + 2^k),
				Implies[(c ((2^m + f) 2^k + 2^k)) (c ((2^m + f) 2^k + 2^k)) + 2 (c ((2^m + f) 2^k)) n
						<= (c ((2^m + f) 2^k)) (c ((2^m + f) 2^k)) + 2 (c ((2^m + f) 2^k + 2^k)) n,
					2^m (d + d) <= n]]]]],
		{"Introduce"[m, k, f, c, d, n, hf, h1, h2, h3],
			"Have"[half, d + d <= c 2^k], "Exact"["floatNearestBelow"[c, 2^k, (2^m + f) 2^k, d, n, h1, "floatPowerPositive"[k], h2, h3]],
			"Have"[eq, n + d == c ((2^m + 0) 2^(k + 1))],
			"Have"[w, 2^(k + 1) == 2^k 2], "Reflexivity", "Rewrite"[w], "PolynomialReduce",
			"Exact"["floatErrorBelowPower"[m, k, c, d, n, eq, half]]}],
	(* each format's largest finite value, in its units *)
	floatTheorem["floatLargestBF16", "floatValue"[7, 254, 127] == 255 2^253, {"Reflexivity"}],
	floatTheorem["floatLargestFP16", "floatValue"[10, 30, 1023] == 2047 2^29, {"Reflexivity"}],
	floatTheorem["floatLargestE4M3", "floatValue"[3, 15, 6] == 14 2^14, {"Reflexivity"}],
	floatTheorem["floatLargestE5M2", "floatValue"[2, 30, 3] == 7 2^29, {"Reflexivity"}],
	floatTheorem["floatLargestE2M1", "floatValue"[1, 3, 1] == 12, {"Reflexivity"}]
}

$SmallFloatTheorems = Cases[$declarations, HoldPattern[floatTheorem[name_, __]] :> name]

SmallFloatEnvironment[] := Fold[addDeclaration, TypeTheoryEnvironment["Integers"], $declarations]

(* each declaration in turn, a failed theorem left out and reported: {name, outcome, seconds} *)
SmallFloatReport[] := Module[{env = TypeTheoryEnvironment["Integers"], rows = {}},
	Do[
		Module[{t, next},
			{t, next} = AbsoluteTiming[addDeclaration[env, declaration]];
			AppendTo[rows, {declarationName[declaration], If[FailureQ[next], next, "Proved"], Round[t, 0.01]}];
			If[! FailureQ[next], env = next]
		],
		{declaration, $declarations}];
	<|"Rows" -> rows, "Environment" -> env|>
]

declarationName[floatTheorem[name_, __]] := name
declarationName[TypeTheoryDefinition[name_, __]] := name
declarationName[other_] := Head[other]

End[]
EndPackage[]
