(* KernelValueSizes.wl - thvm kernels with symbolic sizes, proved for every size at once.

   A tensor axis marked with TSymbolicAxis lifts to a RANGE whose extent is the
   variable's id (KVAR_BASE | id, src/thvm.h), so one kernel runs at every size.  Its
   statement (KernelValue.wl) is then a function "program"[n, q] of its sizes, one or two
   natural numbers, and the theorem holds for all of them and every memory m of numbers
   (M is "finiteMemory"[m], and "finite"[spec] says that the output is a number):

     a loop over n        ForAll[{m, n, i}, i < n \[Implies]
                            "kstmRun"["program"[n]][M][zeros][output][i w + j] == "finite"[spec]]
                          for each j below the row's width w
     a sum over n         ForAll[{m, n}, "kstmRun"["program"[n]][M][zeros][output][j] == "finite"[spec]]
     a loop over q        ForAll[{m, n, q, i, y}, q <= 16 \[Implies] i < n \[Implies] y < q \[Implies]
     in a loop over n       "kstmRun"["program"[n, q]][M][zeros][output][i 16 + y] == "finite"[spec]]
                          16 being the sizes' upper bound, which buffers are sized at

   the spec being an expression in the reads m[b][k], in "sumBelow"[n, f] and in
   "maximumBelow"[n, f].  A maximum over a size is a number only where the size is not 0, so a
   program with one has the hypothesis 1 <= n.

   A loop of n turns is no computation, so the loops rest on "runBelowElement", proved by
   induction on n: where turn i leaves x in an element whatever the memory it starts from,
   as long as the other buffers are untouched, and no other turn writes that element, the
   loop leaves x there.  "kstmFrame" gives that a statement leaves every buffer it does not
   store to as it was, "rowApart" and "columnApart" that i w + j is another element than
   v w + k, "runBelowFrameWithin" that the inner loop of another row never comes to it.  A
   sum or a maximum over a size is compared term by term, "sumBelowCongruence" and
   "maximumBelowCongruence".

   A causal mask adds minus infinity to the terms after a row's own.  "valueSumBelowMasked" and
   "valueMaximumBelowMasked" turn such a fold over n into one over the first i + 1 terms, given
   that the mask's condition is 0 up to term i and 1 after it, which "within1" and "beyond1"
   (maskTheorems) prove for the form the kernel has the condition in.

   A case's "Element" gives the program's value at an output index as a formula in the
   sizes.  It is checked against the Wolfram Language's value of the program on symbolic
   arrays, every size being 1, 2 or 3.  Every access is checked to be in bounds at the
   sizes' upper bound, whose loops hold those of every smaller size.

   Kernels that all loop over the same size are proved one after another: the value of the
   last, its reads of an earlier kernel's output replaced by what that kernel's theorem
   says is stored there.

   Usage, with THVMLink, TypeTheory, UOpCertificate.wl, KernelValue.wl and
   KernelValueCases.wl loaded:

     KernelValueSizeCases[KernelValueSizeEnvironment[]]   (* one row per case *) *)

BeginPackage["KernelValueSizes`", {"WolframInstitute`TypeTheory`", "WolframInstitute`THVMLink`", "KernelValue`", "KernelValueCases`"}]

KernelValueSizeEnvironment::usage = "KernelValueSizeEnvironment[] is KernelValueEnvironment[] with the theorems about loops of any length."
$KernelValueSizeCases::usage = "$KernelValueSizeCases is the list of tensor programs with symbolic sizes whose kernels KernelValueSizeCases proves."
KernelValueSizeCases::usage = "KernelValueSizeCases[env] proves the kernel of every case of $KernelValueSizeCases for every size and gives one row per case."
KernelValueSizeMutants::usage = "KernelValueSizeMutants[env] breaks the kernels of fifteen cases (an operation, a load's address, a comparison, a sum over the wrong size, a mask) and gives, for each, its row and whether its proof is refused."

Begin["`Private`"]

SetAttributes[lemma, HoldAll]
lemma[name_, statement_, tactics_] := Function[before, With[{given = before}, With[{proof = TypeTheoryProof[statement, given, tactics]},
	If[proof["Goals"] =!= {}, Throw[Failure["OpenLemma", <|"Message" -> "`Lemma` is open: `Goals`.", "Lemma" -> name, "Goals" -> ToString[proof["Goals"], InputForm]|>], unproved]];
	{TypeTheoryTheorem[name, proof]}]]]
definition[d_] := Function[before, {d}]
SetAttributes[definition, HoldAll]

$declarations = ReleaseHold[Hold[{
	(* Plus and Times under names the Wolfram Language does not reorder: a kernel's address computes to v * 4 + 1, not 1 + 4 v *)
	definition[TypeTheoryDefinition["naturalPlus", Typed[Function[{Typed[a, N0], Typed[b, N0]}, a + b], N0 -> N0 -> N0]]],
	definition[TypeTheoryDefinition["naturalTimes", Typed[Function[{Typed[a, N0], Typed[b, N0]}, a b], N0 -> N0 -> N0]]],
	lemma["equalSame", ForAll[{Typed[k, N0]}, "equal"[k, k] == "true"], {"Introduce"[k], "Induction"[k], "Reflexivity", "Introduce"[j, ih], "Exact"[ih]}],
	lemma["equalOfNot", ForAll[{Typed[j, N0], Typed[n, N0]}, Implies[Not[j == n], "equal"[j, n] == "false"]],
		{"Introduce"[j, n, h], "Exact"[InductiveRecursor[Booleans][
			Function[{Typed[b, Booleans]}, Implies["equal"[j, n] == b, "equal"[j, n] == "false"]],
			Function[{Typed[e, "equal"[j, n] == "false"]}, e],
			Function[{Typed[e, "equal"[j, n] == "true"]}, "falseElimination"[h["equalTrue"[j, n, e]]]],
			"equal"[j, n]]["equalityReflexivity"["equal"[j, n]]]]}],
	lemma["naturalAdditionCommutes", ForAll[{Typed[a, N0], Typed[b, N0]}, a + b == b + a], {"Introduce"[a, b], "Ring"}],
	lemma["naturalAdditionZeroLeft", ForAll[{Typed[a, N0]}, 0 + a == a], {"Introduce"[a], "Ring"}],
	lemma["notEqualSymmetry", ForAll[{Typed[a, N0], Typed[b, N0]}, Implies[Not[a == b], Not[b == a]]], {"Introduce"[a, b, h, q], "Exact"[h["equalitySymmetry"[q]]]}],
	lemma["memoryUpdateSame", ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, "kernelValue"]}, "memoryUpdate"[m, b, k, x][b][k] == x],
		{"Introduce"[m, b, k, x], "Change"[choose[m[b][k], choose[m[b][k], x, "equal"[k, k]], "equal"[b, b]] == x], "RewriteRepeated"["equalSame"]}],
	lemma["memoryUpdateBuffer",
		ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, "kernelValue"], Typed[c, N0], Typed[j, N0]}, Implies[Not[c == b], "memoryUpdate"[m, b, k, x][c][j] == m[c][j]]],
		{"Introduce"[m, b, k, x, c, j, h], "Change"[choose[m[c][j], choose[m[c][j], x, "equal"[j, k]], "equal"[c, b]] == m[c][j]], "Rewrite"["equalOfNot"[c, b, h]], "Reflexivity"}],
	lemma["memoryUpdateElement",
		ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, "kernelValue"], Typed[c, N0], Typed[j, N0]}, Implies[Not[j == k], "memoryUpdate"[m, b, k, x][c][j] == m[c][j]]],
		{"Introduce"[m, b, k, x, c, j, h], "Change"[choose[m[c][j], choose[m[c][j], x, "equal"[j, k]], "equal"[c, b]] == m[c][j]], "Rewrite"["equalOfNot"[j, k, h]],
			"Cases"["equal"[c, b]], "Reflexivity", "Reflexivity"}],
	lemma["runBelowFrame",
		ForAll[{Typed[n, N0], Typed[step, stepType], Typed[m, memoryType], Typed[b, N0], Typed[j, N0]},
			Implies[ForAll[{Typed[v, N0], Typed[acc, memoryType]}, step[v][acc][b][j] == acc[b][j]], "runBelow"[n, step, m][b][j] == m[b][j]]],
		{"Introduce"[n, step, m, b, j, h], "Induction"[n], "Reflexivity", "Introduce"[p, ih], "Change"[step[p]["runBelow"[p, step, m]][b][j] == m[b][j]],
			"Rewrite"[h[p, "runBelow"[p, step, m]]], "Exact"[ih]}],
	lemma["belowNext", ForAll[{Typed[v, N0], Typed[p, N0]}, Implies[v < p, v < p + 1]], {"Introduce"[v, p, l], "LinearArithmetic"}],
	lemma["belowItself", ForAll[{Typed[p, N0]}, p < p + 1], {"Introduce"[p], "LinearArithmetic"}],
	lemma["belowWithin", ForAll[{Typed[j, N0], Typed[q, N0], Typed[w, N0]}, Implies[j < q, Implies[q <= w, j + 1 <= w]]], {"Introduce"[j, q, w, l, b], "LinearArithmetic"}],
	(* runBelowFrame of a step known to keep the element only in the turns the loop makes *)
	lemma["runBelowFrameWithin",
		ForAll[{Typed[n, N0], Typed[step, stepType], Typed[m, memoryType], Typed[b, N0], Typed[j, N0]},
			Implies[ForAll[{Typed[v, N0], Typed[acc, memoryType]}, Implies[v < n, step[v][acc][b][j] == acc[b][j]]], "runBelow"[n, step, m][b][j] == m[b][j]]],
		{"Introduce"[n, step, m, b, j], "Induction"[n], "Introduce"[h], "Reflexivity",
			"Introduce"[p, ih, h], "Change"[step[p]["runBelow"[p, step, m]][b][j] == m[b][j]], "Rewrite"[h[p, "runBelow"[p, step, m], "belowItself"[p]]],
			"Exact"[ih[Function[{Typed[v, N0], Typed[acc, memoryType], Typed[l, v < p]}, h[v, acc, "belowNext"[v, p, l]]]]]}],
	(* turn i leaves x in element j of buffer o, no other turn touches it, and no turn writes another buffer *)
	lemma["runBelowElement",
		ForAll[{Typed[n, N0], Typed[step, stepType], Typed[m, memoryType], Typed[o, N0], Typed[j, N0], Typed[x, "kernelValue"], Typed[i, N0]},
			Implies[ForAll[{Typed[v, N0], Typed[acc, memoryType], Typed[c, N0], Typed[k, N0]}, Implies[Not[c == o], step[v][acc][c][k] == acc[c][k]]],
			Implies[ForAll[{Typed[acc, memoryType]}, Implies[ForAll[{Typed[c, N0], Typed[k, N0]}, Implies[Not[c == o], acc[c][k] == m[c][k]]], step[i][acc][o][j] == x]],
			Implies[ForAll[{Typed[v, N0], Typed[acc, memoryType]}, Implies[Not[v == i], step[v][acc][o][j] == acc[o][j]]],
			Implies[i < n, "runBelow"[n, step, m][o][j] == x]]]]],
		{"Introduce"[n, step, m, o, j, x, i, inputs, writes, others], "Induction"[n],
			"Introduce"[l], "Exact"["falseElimination"["successorNotLessEqualZero"[i][l]]],
			"Introduce"[p, ih, l], "Change"[step[p]["runBelow"[p, step, m]][o][j] == x], "Cases"["lessEqualTotality"[p, i]],
				"Introduce"[c1], "Have"[e, p == i], "LinearArithmetic", "Rewrite"[e],
					"Exact"[writes["runBelow"[i, step, m], Function[{Typed[c, N0], Typed[k, N0], Typed[hc, Not[c == o]]},
						"runBelowFrame"[i, step, m, c, k, Function[{Typed[v, N0], Typed[acc, memoryType]}, inputs[v, acc, c, k, hc]]]]]],
				"Introduce"[c2], "Have"[ne, Not[p == i]], "Introduce"[q], "LinearArithmetic", "Rewrite"[others[p, "runBelow"[p, step, m], ne]], "Exact"[ih[c2]]}],
	lemma["maximumBelowCongruence",
		ForAll[{Typed[n, N0], Typed[f, N0 -> Rationals], Typed[g, N0 -> Rationals]}, Implies[ForAll[{Typed[v, N0]}, Implies[v < n, f[v] == g[v]]], "maximumBelow"[n, f] == "maximumBelow"[n, g]]],
		{"Introduce"[n, f, g], "Induction"[n], "Introduce"[h], "Reflexivity", "Introduce"[p, ih, h],
			"Change"[chooseNumber["rationalMaximum"["maximumBelow"[p, f], f[p]], f[p], "equal"[p, 0]] == chooseNumber["rationalMaximum"["maximumBelow"[p, g], g[p]], g[p], "equal"[p, 0]]],
			"Rewrite"[ih[Function[{Typed[v, N0], Typed[l, v < p]}, h[v, "belowNext"[v, p, l]]]]], "Rewrite"[h[p, "belowItself"[p]]]}],
	lemma["sumBelowCongruence",
		ForAll[{Typed[n, N0], Typed[f, N0 -> Rationals], Typed[g, N0 -> Rationals]}, Implies[ForAll[{Typed[v, N0]}, Implies[v < n, f[v] == g[v]]], "sumBelow"[n, f] == "sumBelow"[n, g]]],
		{"Introduce"[n, f, g], "Induction"[n], "Introduce"[h], "Reflexivity", "Introduce"[p, ih, h],
			"Change"["rationalAddition"["sumBelow"[p, f], f[p]] == "rationalAddition"["sumBelow"[p, g], g[p]]],
			"Rewrite"[ih[Function[{Typed[v, N0], Typed[l, v < p]}, h[v, "belowNext"[v, p, l]]]]], "Rewrite"[h[p, "belowItself"[p]]]}],
	lemma["valueMaximumBelowCongruence",
		ForAll[{Typed[n, N0], Typed[f, N0 -> "kernelValue"], Typed[g, N0 -> "kernelValue"]},
			Implies[ForAll[{Typed[v, N0]}, Implies[v < n, f[v] == g[v]]], "valueMaximumBelow"[n, f] == "valueMaximumBelow"[n, g]]],
		{"Introduce"[n, f, g], "Induction"[n], "Introduce"[h], "Reflexivity", "Introduce"[p, ih, h],
			"Change"["valueMaximum"["valueMaximumBelow"[p, f], f[p]] == "valueMaximum"["valueMaximumBelow"[p, g], g[p]]],
			"Rewrite"[ih[Function[{Typed[v, N0], Typed[l, v < p]}, h[v, "belowNext"[v, p, l]]]]], "Rewrite"[h[p, "belowItself"[p]]]}],
	lemma["valueSumBelowCongruence",
		ForAll[{Typed[n, N0], Typed[f, N0 -> "kernelValue"], Typed[g, N0 -> "kernelValue"]},
			Implies[ForAll[{Typed[v, N0]}, Implies[v < n, f[v] == g[v]]], "valueSumBelow"[n, f] == "valueSumBelow"[n, g]]],
		{"Introduce"[n, f, g], "Induction"[n], "Introduce"[h], "Reflexivity", "Introduce"[p, ih, h],
			"Change"["valueAdd"["valueSumBelow"[p, f], f[p]] == "valueAdd"["valueSumBelow"[p, g], g[p]]],
			"Rewrite"[ih[Function[{Typed[v, N0], Typed[l, v < p]}, h[v, "belowNext"[v, p, l]]]]], "Rewrite"[h[p, "belowItself"[p]]]}],
	(* a sum of numbers is a number, and so is the maximum of one or more *)
	lemma["valueSumBelowFinite",
		ForAll[{Typed[n, N0], Typed[f, N0 -> Rationals]}, "valueSumBelow"[n, Function[{Typed[v, N0]}, "finite"[f[v]]]] == "finite"["sumBelow"[n, f]]],
		{"Introduce"[n, f], "Induction"[n], "Reflexivity", "Introduce"[p, ih],
			"Change"["valueAdd"["valueSumBelow"[p, Function[{Typed[v, N0]}, "finite"[f[v]]]], "finite"[f[p]]] == "finite"["rationalAddition"["sumBelow"[p, f], f[p]]]],
			"Rewrite"[ih], "Reflexivity"}],
	lemma["valueMaximumBelowNext",
		ForAll[{Typed[p, N0], Typed[f, N0 -> Rationals]}, "valueMaximumBelow"[p + 1, Function[{Typed[v, N0]}, "finite"[f[v]]]] == "finite"["maximumBelow"[p + 1, f]]],
		{"Introduce"[p, f], "Induction"[p], "Reflexivity", "Introduce"[j, ih],
			"Change"["valueMaximum"["valueMaximumBelow"[j + 1, Function[{Typed[v, N0]}, "finite"[f[v]]]], "finite"[f[j + 1]]] == "finite"["rationalMaximum"["maximumBelow"[j + 1, f], f[j + 1]]]],
			"Rewrite"[ih], "Reflexivity"}],
	lemma["valueMaximumBelowFinite",
		ForAll[{Typed[n, N0], Typed[f, N0 -> Rationals]}, Implies[1 <= n, "valueMaximumBelow"[n, Function[{Typed[v, N0]}, "finite"[f[v]]]] == "finite"["maximumBelow"[n, f]]]],
		{"Introduce"[n, f], "Induction"[n],
			"Introduce"[h], "Exact"["falseElimination"["successorNotLessEqualZero"[0][h]]],
			"Introduce"[p, ih, h], "Exact"["valueMaximumBelowNext"[p, f]]}],
	(* a fold over n turns whose terms after turn p are masked is one over the first p + 1: the masked terms of a sum are 0, those
	   of a maximum minus infinity *)
	lemma["belowWithinRow", ForAll[{Typed[v, N0], Typed[j, N0], Typed[p, N0]}, Implies[v < j + 1, Implies[j <= p, v <= p]]], {"Introduce"[v, j, p, l, c], "LinearArithmetic"}],
	lemma["valueSumBelowMasked",
		ForAll[{Typed[n, N0], Typed[p, N0], Typed[f, N0 -> "kernelValue"], Typed[g, N0 -> Rationals]},
			Implies[ForAll[{Typed[v, N0]}, Implies[v <= p, f[v] == "finite"[g[v]]]],
			Implies[ForAll[{Typed[v, N0]}, Implies[p < v, f[v] == "finite"["rationalOfInteger"["integerOfNatural"[0]]]]],
			Implies[p < n, "valueSumBelow"[n, f] == "finite"["sumBelow"[p + 1, g]]]]]],
		{"Introduce"[n, p, f, g, within, beyond], "Induction"[n],
			"Introduce"[l], "Exact"["falseElimination"["successorNotLessEqualZero"[p][l]]],
			"Introduce"[j, ih, l], "Cases"["lessEqualTotality"[j, p]],
				"Introduce"[c], "Have"[e, p == j], "LinearArithmetic", "Rewrite"[e],
					"Exact"["equalityTransitivity"["valueSumBelowCongruence"[j + 1, f, Function[{Typed[v, N0]}, "finite"[g[v]]],
						Function[{Typed[v, N0], Typed[lv, v < j + 1]}, within[v, "belowWithinRow"[v, j, p, lv, c]]]], "valueSumBelowFinite"[j + 1, g]]],
				"Introduce"[c], "Change"["valueAdd"["valueSumBelow"[j, f], f[j]] == "finite"["sumBelow"[p + 1, g]]], "Rewrite"[ih[c]], "Rewrite"[beyond[j, c]],
					"Exact"["finiteCongruence"["rationalAddition"["sumBelow"[p + 1, g], "rationalOfInteger"["integerOfNatural"[0]]], "sumBelow"[p + 1, g], "rationalAdditionZero"["sumBelow"[p + 1, g]]]]}],
	lemma["valueMaximumBelowMasked",
		ForAll[{Typed[n, N0], Typed[p, N0], Typed[f, N0 -> "kernelValue"], Typed[g, N0 -> Rationals]},
			Implies[ForAll[{Typed[v, N0]}, Implies[v <= p, f[v] == "finite"[g[v]]]],
			Implies[ForAll[{Typed[v, N0]}, Implies[p < v, f[v] == "minusInfinity"]],
			Implies[p < n, "valueMaximumBelow"[n, f] == "finite"["maximumBelow"[p + 1, g]]]]]],
		{"Introduce"[n, p, f, g, within, beyond], "Induction"[n],
			"Introduce"[l], "Exact"["falseElimination"["successorNotLessEqualZero"[p][l]]],
			"Introduce"[j, ih, l], "Cases"["lessEqualTotality"[j, p]],
				"Introduce"[c], "Have"[e, p == j], "LinearArithmetic", "Rewrite"[e],
					"Exact"["equalityTransitivity"["valueMaximumBelowCongruence"[j + 1, f, Function[{Typed[v, N0]}, "finite"[g[v]]],
						Function[{Typed[v, N0], Typed[lv, v < j + 1]}, within[v, "belowWithinRow"[v, j, p, lv, c]]]], "valueMaximumBelowNext"[j, g]]],
				"Introduce"[c], "Change"["valueMaximum"["valueMaximumBelow"[j, f], f[j]] == "finite"["maximumBelow"[p + 1, g]]], "Rewrite"[ih[c]], "Rewrite"[beyond[j, c]], "Reflexivity"}],
	(* the comparison of two integers whose difference is that of the natural numbers r and c *)
	lemma["subtractionWithin", ForAll[{Typed[c, N0], Typed[r, N0]}, Implies[c <= r, Subtract[0 + c, r + 0] == 0]],
		{"Introduce"[c, r, h], "Cases"["lessEqualWitness"[c, r, h]], "Introduce"[k, e], "Have"[d, (0 + c) + k == 0 + (r + 0)], "Rewrite"[e], "Ring",
			"Exact"["equalityTransitivity"["subtractionOfRelation"[0 + c, r + 0, 0, k, d], "subtractionZeroLeft"[k]]]}],
	lemma["subtractionBeyond", ForAll[{Typed[c, N0], Typed[r, N0]}, Implies[r < c, "equal"[Subtract[0 + c, r + 0], 0] == "false"]],
		{"Introduce"[c, r, h], "Cases"["lessEqualWitness"[r + 1, c, h]], "Introduce"[k, e], "Have"[d, (0 + c) + 0 == (k + 1) + (r + 0)], "Rewrite"[e], "Ring",
			"Rewrite"["subtractionOfRelation"[0 + c, r + 0, k + 1, 0, d]], "Reflexivity"}],
	lemma["lessValueWithin",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[r, N0], Typed[c, N0]},
			Implies["integerSubtraction"[x, y] == "integerSubtraction"["integerOfNatural"[r], "integerOfNatural"[c]], Implies[c <= r, "integerLessValue"[x, y] == "integerOfNatural"[0]]]],
		{"Introduce"[x, y, r, c, e, h], "Change"[chooseIndex["integerOfNatural"[1], "integerOfNatural"[0], "equal"["integerNormalPair"["integerSubtraction"[x, y]][[2]], 0]] == "integerOfNatural"[0]],
			"Rewrite"[e], "Change"[chooseIndex["integerOfNatural"[1], "integerOfNatural"[0], "equal"[Subtract[0 + c, r + 0], 0]] == "integerOfNatural"[0]],
			"Rewrite"["subtractionWithin"[c, r, h]], "Reflexivity"}],
	lemma["lessValueBeyond",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[r, N0], Typed[c, N0]},
			Implies["integerSubtraction"[x, y] == "integerSubtraction"["integerOfNatural"[r], "integerOfNatural"[c]], Implies[r < c, "integerLessValue"[x, y] == "integerOfNatural"[1]]]],
		{"Introduce"[x, y, r, c, e, h], "Change"[chooseIndex["integerOfNatural"[1], "integerOfNatural"[0], "equal"["integerNormalPair"["integerSubtraction"[x, y]][[2]], 0]] == "integerOfNatural"[1]],
			"Rewrite"[e], "Change"[chooseIndex["integerOfNatural"[1], "integerOfNatural"[0], "equal"[Subtract[0 + c, r + 0], 0]] == "integerOfNatural"[1]],
			"Rewrite"["subtractionBeyond"[c, r, h]], "Reflexivity"}],
	(* rows of width w: another row, or another column, is another element *)
	lemma["rowApart",
		ForAll[{Typed[i, N0], Typed[v, N0], Typed[w, N0], Typed[j, N0], Typed[k, N0]},
			Implies[j + 1 <= w, Implies[k + 1 <= w, Implies[Not[v == i], Not[i w + j == v w + k]]]]],
		{"Introduce"[i, v, w, j, k, b1, b2, h3, q],
			"Cases"["lessEqualTotality"[v, i]],
				"Introduce"[c1], "Cases"["lessEqualTotality"[i, v]],
					"Introduce"[c2], "Have"[e, v == i], "LinearArithmetic", "Exact"[h3[e]],
					"Introduce"[c2], "NonlinearArithmetic",
				"Introduce"[c1], "NonlinearArithmetic"}],
	lemma["columnApart",
		ForAll[{Typed[i, N0], Typed[w, N0], Typed[j, N0], Typed[k, N0]}, Implies["equal"[j, k] == "false", Not[i w + j == i w + k]]],
		{"Introduce"[i, w, j, k, h, q], "Have"[e, j == k], "LinearArithmetic", "Exact"["equalFalse"[j, k, h][e]]}],
	lemma["bothTrueFirst", ForAll[{Typed[x, Booleans], Typed[y, Booleans]}, Implies[InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Booleans], "false", y, x] == "true", x == "true"]],
		{"Introduce"[x, y], "Cases"[x], "Introduce"[h], "Exact"[h], "Introduce"[h], "Reflexivity"}],
	lemma["bothTrueSecond", ForAll[{Typed[x, Booleans], Typed[y, Booleans]}, Implies[InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Booleans], "false", y, x] == "true", y == "true"]],
		{"Introduce"[x, y], "Cases"[x], "Introduce"[h], "Exact"["falseElimination"["falseNotTrue"[h]]], "Introduce"[h], "Exact"[h]}],
	(* every store of s is to buffer o *)
	definition[TypeTheoryDefinition["kstmStoresOnly", Typed[
		Function[{Typed[o, N0], Typed[s, "kstm"]},
			InductiveRecursor["kstm"][Function[{Typed[u, "kstm"]}, Booleans],
				Function[{Typed[b, N0], Typed[i, "uop"], Typed[x, "kval"]}, "equal"[b, o]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kstm"], Typed[ra, Booleans]}, ra],
				Function[{Typed[a, "kstm"], Typed[b, "kstm"], Typed[ra, Booleans], Typed[rb, Booleans]},
					InductiveRecursor[Booleans][Function[{Typed[t, Booleans]}, Booleans], "false", rb, ra]],
				s]],
		N0 -> "kstm" -> Booleans]]],
	lemma["kstmFrame",
		ForAll[{Typed[o, N0], Typed[c, N0], Typed[k, N0], Typed[s, "kstm"]},
			Implies[Not[c == o], Implies["kstmStoresOnly"[o, s] == "true", ForAll[{Typed[m, memoryType], Typed[g, N0 -> Integers]}, "kstmRun"[s][m][g][c][k] == m[c][k]]]]],
		{"Introduce"[o, c, k, s, hc], "Induction"[s],
			"Introduce"[b, i, x, hw, m, g], "Have"[eb, b == o], "Exact"["equalTrue"[b, o, hw]], "Have"[nb, Not[c == b]], "Introduce"[q], "Exact"[hc["equalityTransitivity"[q, eb]]],
				"Exact"["memoryUpdateBuffer"[m, b, "integerNormalPair"["uopValue"[g, i]][[1]], "kvalValue"[m, x][g], c, k, nb]],
			"Introduce"[r, n, a, ih, hw, m, g],
				"Exact"["runBelowFrame"[n, Function[{Typed[v, N0], Typed[acc, memoryType]}, "kstmRun"[a][acc]["envUpdate"[g, r, "integerOfNatural"[v]]]], m, c, k,
					Function[{Typed[v, N0], Typed[acc, memoryType]}, ih[hw, acc, "envUpdate"[g, r, "integerOfNatural"[v]]]]]],
			"Introduce"[a, b, iha, ihb, hw, m, g],
				"Exact"["equalityTransitivity"[
					ihb["bothTrueSecond"["kstmStoresOnly"[o, a], "kstmStoresOnly"[o, b], hw], "kstmRun"[a][m][g], g],
					iha["bothTrueFirst"["kstmStoresOnly"[o, a], "kstmStoresOnly"[o, b], hw], m, g]]]}]
}] //. {choose[f_, t_, b_] :> InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, "kernelValue"], f, t, b],
		chooseNumber[f_, t_, b_] :> InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Rationals], f, t, b],
		chooseIndex[f_, t_, b_] :> InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], f, t, b]} /.
	stepType -> (N0 -> memoryType -> N0 -> N0 -> "kernelValue") /. memoryType -> (N0 -> N0 -> "kernelValue") /. N0 -> NonNegativeIntegers]

KernelValueSizeEnvironment[] := Catch[Fold[TypeTheoryEnvironment[#1, #2[#1]] &, KernelValueEnvironment[], $declarations], unproved]

(* === terms === *)

(* the sizes of a case are n and q, natural numbers up to $bound, which its buffers are sized at.  A theorem's other variables:
   i the row and y the column of an element, m the memory; u1 and u2 run through sums *)
$bound = 16;
$names = <|n -> "n", q -> "k"|>;
typeOf[f : KernelValue`Private`exp2 | KernelValue`Private`log2 | KernelValue`Private`sqrt] := Rationals -> Rationals
typeOf[_] := NonNegativeIntegers
typed[variables_] := Typed[#, typeOf[#]] & /@ variables
(* the memory a kernel runs on holds values, the one the program starts with numbers *)
$memory = NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue";
$numbers = NonNegativeIntegers -> NonNegativeIntegers -> Rationals;

(* a sum's variable, one no sum around it has, and the name of the proof that it is below the size *)
sumVariable[used_] := First[DeleteCases[{u1, u2, u3}, Alternatives @@ used]]
insideOf = <|y -> inside, u1 -> l1, u2 -> l2, u3 -> l3|>;
rowOf = <|u1 -> w1, u2 -> w2, u3 -> w3|>;
boundOf = <|n -> nBound, q -> qBound|>;
positiveOf = <|n -> nPositive, q -> qPositive|>;

(* the form a uop address computes to, its variables' values given by env, numbers or the size's variables *)
addressTerm[i_, env_] := Replace[i, {
	"uopConstant"["integerOfNatural"[c_]] :> c,
	"uopVariable"[r_] :> Lookup[env, r, 0],
	"uopAdd"[a_, b_] :> Replace[{addressTerm[a, env], addressTerm[b, env]}, {{x_Integer, y_Integer} :> x + y, {x_, 0} :> x, {"naturalPlus"[x_, y_Integer], c_Integer} :> "naturalPlus"[x, y + c], {x_, y_} :> "naturalPlus"[x, y]}],
	"uopMultiply"[a_, b_] :> Replace[{addressTerm[a, env], addressTerm[b, env]}, {{x_Integer, y_Integer} :> x y, {_, 0} :> 0, {x_, y_} :> "naturalTimes"[x, y]}],
	_ :> Throw[Failure["Address", <|"Message" -> "No natural number for the address `Term` at a symbolic size.", "Term" -> ToString[Short[i, 3], InputForm]|>], unproved]
}]

(* the integer a condition's uop term computes to, and the polynomial of one *)
integerAt[t_, env_] := Replace[t, {
	"uopConstant"[c_] :> c,
	"uopVariable"[r_] :> "integerOfNatural"[Lookup[env, r, 0]],
	(op : "uopAdd" | "uopMultiply" | "uopSubtract")[a_, b_] :> <|"uopAdd" -> "integerAddition", "uopMultiply" -> "integerMultiplication", "uopSubtract" -> "integerSubtraction"|>[op][integerAt[a, env], integerAt[b, env]],
	"uopLess"[a_, b_] :> "integerLessValue"[integerAt[a, env], integerAt[b, env]],
	_ :> Throw[Failure["Condition", <|"Message" -> "No integer for the condition `Term` at a symbolic size.", "Term" -> ToString[Short[t, 3], InputForm]|>], unproved]
}]
integerPolynomial[t_] := Expand[t /. {"integerOfNatural" -> Identity, "integerNegation" -> Minus, "integerAddition" -> Plus, "integerMultiplication" -> Times, "integerSubtraction" -> Subtract}]

(* the value of a kval term in the memory m, its variables' values given by env *)
valueAt[e_, env_, m_] := Replace[e, {
	"kvalConstant"[c_] :> c,
	"kvalLoad"[b_, i_] :> m[b][addressTerm[i, env]],
	"kvalAdd"[x_, y_] :> "valueAdd"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalMultiply"[x_, y_] :> "valueMultiply"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalReduce"[r_, k_Integer, x_] :> Fold["valueAdd"[#1, #2] &, "finite"[KernelValue`Private`literal[0]], Table[valueAt[x, Append[env, r -> t], m], {t, 0, k - 1}]],
	"kvalReduceMaximum"[r_, k_Integer, x_] :> Fold["valueMaximum"[#1, #2] &, "minusInfinity", Table[valueAt[x, Append[env, r -> t], m], {t, 0, k - 1}]],
	(over : "kvalReduce" | "kvalReduceMaximum")[r_, size_, x_] :> With[{u = sumVariable[Values[env]]},
		If[over === "kvalReduce", "valueSumBelow", "valueMaximumBelow"][size, Function @@ {typed[{u}], valueAt[x, Append[env, r -> u], m]}]],
	"kvalLess"[x_, y_] :> "valueLess"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalSelect"[c_, x_, y_] :> "valueSelect"[valueAt[c, env, m], valueAt[x, env, m], valueAt[y, env, m]],
	"kvalWhere"[c_, x_, y_] :> "valueWhere"[integerAt[c, env], valueAt[x, env, m], valueAt[y, env, m]],
	"kvalApply"[f_, limit_, x_] :> "valueApply"[f, limit, valueAt[x, env, m]],
	_ :> Throw[Failure["Value", <|"Message" -> "No value for `Term` at a symbolic size.", "Term" -> ToString[Short[e, 3], InputForm]|>], unproved]
}]

(* a value in the memory of numbers m computes to "finite"[x], but for its sums and maxima over a size: {"finite"[x], the proofs
   of the equalities that lead there}, the sum or maximum of an inner size first *)
lowered[t_, m_] := With[{steps = exchange[t, sizeFold, loweredFold[m]]}, {finiteForm[If[steps === {}, t, steps[[-1, 1]]], m], steps[[All, 2]]}]
loweredFold[m_][over_, size_, f : HoldPattern[Function[{Typed[u_, _]}, a_]]] := Module[{x, steps, masks = Union @ Cases[{a}, c : "integerLessValue"[__] /; ! FreeQ[c, u] :> c, Infinity]},
	If[masks =!= {}, Return[maskedFold[over, size, f, u, a, masks, m], Module]];
	{x, steps} = lowered[a, m];
	If[! MatchQ[x, "finite"[_]], Throw[Failure["NotFinite", <|"Message" -> "The terms of `Fold` are no numbers.", "Fold" -> ToString[Short[f, 3], InputForm]|>], unproved]];
	With[{g = Function @@ {typed[{u}], x}, number = Function @@ {typed[{u}], First[x]}},
		{"finite"[If[over === "valueSumBelow", "sumBelow", "maximumBelow"][size, number]], transitive[Append[
			If[steps === {}, {}, {(over <> "Congruence")[size, f, g, Function @@ {{Typed[u, NonNegativeIntegers], Typed[insideOf[u], u < size]}, transitive[steps]}]}],
			(over <> "Finite") @@ Join[{size, number}, If[over === "valueSumBelow", {}, {positiveOf[size]}]]]]}]]
(* a fold over a size whose terms are masked after turn r, the row i of the theorem: the mask's conditions, each r < u in some
	form, are 0 up to turn r and 1 after it.  "within1" and "beyond1" are the theorems of the first condition's form, in the rows
	and columns u1 and u2 *)
maskedFold[over_, size_, f_, u_, a_, masks_, m_] := Module[{rows = Union[integerPolynomial[#[[1]]] - integerPolynomial[#[[2]]] + u & /@ masks], r, names, chosen, x, steps, rest, restSteps},
	If[! MatchQ[rows, {i}] || size =!= $rows, Throw[Failure["Mask", <|"Message" -> "The mask `Mask` is not one of the columns after a row's own.", "Mask" -> ToString[Short[masks, 3], InputForm]|>], unproved]];
	r = First[rows]; names = First @ FirstPosition[$masks, #] & /@ (masks /. {r -> u1, u -> u2});
	(* a with each condition's number c in its place, and the steps there *)
	chosen[kind_, c_] := FoldPairList[Function[{term, k}, With[{hole = term /. masks[[k]] -> z, next = term /. masks[[k]] -> "integerOfNatural"[c], name = kind <> ToString[names[[k]]]},
		{{next, "equalityCongruence"[Function[{Typed[z, Integers]}, hole], name[r, u, rowOf[u]]]}, next}]], a, Range[Length[masks]]];
	With[{on = chosen["within", 0], off = chosen["beyond", 1]},
		{x, steps} = lowered[on[[-1, 1]], m]; {rest, restSteps} = lowered[off[[-1, 1]], m];
		If[! MatchQ[{x, over, rest}, {"finite"[_], "valueSumBelow", "finite"[_]} | {"finite"[_], "valueMaximumBelow", "minusInfinity"}],
			Throw[Failure["NotFinite", <|"Message" -> "The terms of `Fold` are no numbers.", "Fold" -> ToString[Short[f, 3], InputForm]|>], unproved]];
		With[{number = Function @@ {typed[{u}], First[x]}, onProof = transitive[Join[on[[All, 2]], steps]],
				offProof = transitive[Join[off[[All, 2]], restSteps, If[over === "valueSumBelow", {"finiteCongruence"[First[rest], KernelValue`Private`literal[0], zeroProof[First[rest]]]}, {}]]]},
			{"finite"[If[over === "valueSumBelow", "sumBelow", "maximumBelow"]["naturalPlus"[r, 1], number]],
				(over <> "Masked")[size, r, f, number, Function @@ {{Typed[u, NonNegativeIntegers], Typed[rowOf[u], u <= r]}, onProof}, Function @@ {{Typed[u, NonNegativeIntegers], Typed[rowOf[u], r < u]}, offProof}, below]}]]]
(* the forms of the conditions u1 < u2 of a program's masks, and their theorems.  $masks holds the forms, $rows the size its rows
   loop over *)
$masks = {};
maskForms[t_] := Select[Union @ Cases[{t}, c : "integerLessValue"[_, _] :> (c /. {i -> u1, FirstCase[c, y | u1 | u2 | u3, u2, Infinity] -> u2}), Infinity],
	Expand[integerPolynomial[#[[1]]] - integerPolynomial[#[[2]]]] === u1 - u2 &]
maskTheorems[env_, c_, k_] := With[{within = "within" <> ToString[k], beyond = "beyond" <> ToString[k],
		withinProof = maskProof[env, c, u2 <= u1, 0, "lessValueWithin"], beyondProof = maskProof[env, c, u1 < u2, 1, "lessValueBeyond"]},
	{TypeTheoryTheorem[within, withinProof], TypeTheoryTheorem[beyond, beyondProof]}]
maskProof[env_, c : "integerLessValue"[a_, b_], order_, value_, theorem_] := With[{claim = Implies[order, c == "integerOfNatural"[value]], tactics = {
		"Introduce"[u1, u2, w1], "Have"[e1, "integerSubtraction"[a, b] == "integerSubtraction"["integerOfNatural"[u1], "integerOfNatural"[u2]]], "Ring", "Exact"[theorem[a, b, u1, u2, e1, w1]]}},
	TypeTheoryProof[ForAll[{Typed[u1, NonNegativeIntegers], Typed[u2, NonNegativeIntegers]}, claim], env, tactics]]

(* the proof that a sum or product of numbers with a factor 0 in each term is 0 *)
zeroProof[t_] := Replace[t, {
	KernelValue`Private`literal[0] :> "equalityReflexivity"[t],
	"rationalMultiplication"[x_, y_] /; zeroQ[x] :> transitive[{"equalityCongruence"[Function @@ {{Typed[z, Rationals]}, "rationalMultiplication"[z, y]}, zeroProof[x]], "rationalMultiplicationZeroLeft"[y]}],
	"rationalMultiplication"[x_, y_] /; zeroQ[y] :> transitive[{"equalityCongruence"[Function @@ {{Typed[z, Rationals]}, "rationalMultiplication"[x, z]}, zeroProof[y]], "rationalMultiplicationZeroRight"[x]}],
	_ :> Throw[Failure["Mask", <|"Message" -> "The masked term `Term` is not 0.", "Term" -> ToString[Short[t, 3], InputForm]|>], unproved]}]
zeroQ[t_] := t === KernelValue`Private`literal[0] || MatchQ[t, "rationalMultiplication"[x_, y_] /; zeroQ[x] || zeroQ[y]]

finiteForm[t_, m_] := Replace[t, {
	"valueWhere"["integerOfNatural"[c_Integer], x_, y_] :> finiteForm[If[c != 0, x, y], m],
	"finiteMemory"[m][b_][k_] :> "finite"[m[b][k]],
	"finite"[_] | "minusInfinity" | "undefined" :> t,
	"valueApply"[f_, limit_, x_] :> KernelValue`Private`operated["valueApply"[f, limit, finiteForm[x, m]]],
	f_[x__] :> KernelValue`Private`operated[f @@ (finiteForm[#, m] & /@ {x})]}]

(* the stores of a statement whose loops all have a number for extent, in order: {address, value, environment} *)
storesOf["kstmStore"[_, i_, x_], env_] := {{i, x, env}}
storesOf["kstmLoop"[r_, k_Integer, s_], env_] := Join @@ Table[storesOf[s, Append[env, r -> t]], {t, 0, k - 1}]
storesOf[s_, _] := Throw[Failure["Loop", <|"Message" -> "The size is no outermost loop of the kernel: `Statement`.", "Statement" -> ToString[Short[s, 3], InputForm]|>], unproved]

(* a spec entry as an integer term, in the form KernelValue.wl's equationTactics bring a kernel's value to; its reads'
   elements may depend on the theorem's variables *)
specAt[e_, m_, used_ : {}] := KernelValue`Private`argumentTerm[e /. {
	KernelValueRead[b_, k_] /; ! IntegerQ[k] :> KernelValue`Private`atom[m[b][KernelValue`Private`naturalTerm[Expand[k]]]],
	(over : sizeSum | sizeMaximum)[size_, f_] :> With[{u = sumVariable[used]}, KernelValue`Private`atom[
		If[over === sizeSum, "sumBelow", "maximumBelow"][KernelValue`Private`naturalTerm[Expand[size]], Function @@ {typed[{u}], specAt[f[u], m, Append[used, u]]}]]]}, m]

(* t with the variables of its sums and maxima named by their depth, as specAt names them, none of them one of used.  A
   variable has its place's name until the names inside its sum are chosen *)
placeOf = <|u1 -> p1, u2 -> p2, u3 -> p3|>;
renamed[(f : "valueSumBelow" | "valueMaximumBelow")[size_, HoldPattern[Function[{Typed[u_, _]}, a_]]], used_] := With[{v = sumVariable[used]},
	f[size, Function @@ {typed[{v}], renamed[a /. u -> placeOf[v], Append[used, v]] /. placeOf[v] -> v}]]
renamed[t_, used_] := If[AtomQ[t] || FreeQ[t, "valueSumBelow" | "valueMaximumBelow"], t, renamed[#, used] & /@ t]

zeros = Function[{Typed[k, NonNegativeIntegers]}, "integerOfNatural"[0]]
holds = "equalityReflexivity"["true"]
fails = "equalityReflexivity"["false"]
reads[t_, m_] := Union @ Cases[{t}, m[b_][k_] :> {b, k}, Infinity]
(* a == z from the proofs of a == b, b == c, ..., y == z *)
transitive[steps_List] := Fold["equalityTransitivity"[#2, #1] &, Last[steps], Reverse[Most[steps]]]

(* a theorem for every memory m, of values or of numbers, and all natural numbers variables, under the hypotheses *)
claimProof[env_, memory_, variables_, hypotheses_, left_, right_, tactics_] := With[
	{binders = Prepend[typed[variables], Typed[m, memory]], claim = Fold[Implies[#2, #1] &, left == right, Reverse[hypotheses]]},
	TypeTheoryProof[ForAll[binders, claim], env, tactics]]

(* kernel l of the program: "kernel1"[n, q] its statement at the sizes, "step1"[n, q][v] the memory turn v of its outermost loop
   leaves, "inner1"[n, q][v][u] the one turn u of the loop inside it leaves *)
kernelName[l_] := "kernel" <> ToString[l]
stepName[l_] := "step" <> ToString[l]
innerName[l_] := "inner" <> ToString[l]
elementName[l_, j_] := "kernel" <> ToString[l] <> "element" <> If[IntegerQ[j], ToString[j], ""]
defined[name_, sizes_, body_, type_] := With[{f = Function @@ {typed[sizes], body}, t = Fold[typeOf[#2] -> #1 &, type, Reverse[sizes]]}, TypeTheoryDefinition[name, Typed[f, t]]]
kernelDefinitions[l_, statement_, sizes_] := Join[{defined[kernelName[l], sizes, statement, "kstm"]}, Replace[statement, {
	"kstmLoop"[r_, _Symbol, body_] :> With[{outer = "envUpdate"[zeros, r, "integerOfNatural"[v]]}, Join[
		{defined[stepName[l], sizes, Function @@ {{Typed[v, NonNegativeIntegers], Typed[acc, $memory]}, "kstmRun"[body][acc][outer]}, NonNegativeIntegers -> $memory -> $memory]},
		Replace[body, {
			"kstmLoop"[r2_, _Symbol, store_] :> {defined[innerName[l], sizes,
				Function @@ {{Typed[v, NonNegativeIntegers], Typed[u, NonNegativeIntegers], Typed[acc, $memory]}, "kstmRun"[store][acc]["envUpdate"[outer, r2, "integerOfNatural"[u]]]},
				NonNegativeIntegers -> NonNegativeIntegers -> $memory -> $memory]},
			_ :> {}}]]],
	_ :> {}}]]

(* the loops over the sizes of a kernel, {rows, columns}: the outermost and, where the columns are a size too, the one inside it *)
loopsOf["kstmLoop"[_, rows_Symbol, "kstmLoop"[_, columns_Symbol, "kstmStore"[__]]]] := {rows, columns}
loopsOf["kstmLoop"[_, rows_Symbol, _]] := {rows, None}
loopsOf[_] := None
hypothesesOf[{rows_, None}] := {i < rows}
hypothesesOf[{rows_, columns_}] := {columns <= $bound, i < rows, y < columns}
hypothesisNames[{_, None}] := {below}
hypothesisNames[{_, columns_}] := {boundOf[columns], below, inside}
elementVariables[{_, None}] := {i}
elementVariables[{_, _}] := {i, y}

(* t with every read of the memory from replaced by to[b, k], {term, proof of the equality} each, as a list of steps.  A sum
   or a maximum over a size that reads it is replaced whole, term by term, so its variable is one that is known to be below the
   size.  With sizeFold for from, the sums and maxima over a size are what is replaced, by to[sum or maximum, size, function] *)
$overSize = "valueSumBelow" | "valueMaximumBelow";
unitsOf[t_, from_] := Which[FreeQ[t, If[from === sizeFold, $overSize, from]], {}, MatchQ[t, $overSize[__]] || MatchQ[t, from[_][_]], {t}, AtomQ[t], {}, True, Union @@ (unitsOf[#, from] & /@ List @@ t)]
exchanged[unit_, sizeFold, to_] := to[Head[unit], unit[[1]], unit[[2]]]
exchanged[unit_, from_, to_] := Replace[unit, {
	from[buffer_][element_] :> to[buffer, element],
	(over : $overSize)[size_, HoldPattern[f : Function[{Typed[u_, _]}, a_]]] :> With[{steps = exchange[a, from, to]}, With[{g = Function @@ {typed[{u}], steps[[-1, 1]]}},
		{over[size, g], (over <> "Congruence")[size, f, g, Function @@ {{Typed[u, NonNegativeIntegers], Typed[insideOf[u], u < size]}, transitive[steps[[All, 2]]]}]}]]}]
exchange[t_, from_, to_] := FoldPairList[Function[{term, unit}, With[{new = exchanged[unit, from, to]}, With[{hole = term /. unit -> z, next = term /. unit -> new[[1]]},
	{{next, "equalityCongruence"[Function[{Typed[z, "kernelValue"]}, hole], new[[2]]]}, next}]]], t, unitsOf[t, from]]
inputsOnly[value_, m_, o_] := If[MemberQ[reads[value, m][[All, 1]], o], Throw[Failure["Reads", <|"Message" -> "The kernel reads the buffer it writes."|>], unproved]]

(* the kernel loops over a size, and its rows have w elements: {value, proof} for element i w + j of buffer o, for every i below
   the size, the value being the one the kernel's graph gives, in the memory m the kernel starts with *)
loopProof[env_, l_, sizes_, o_, statement : "kstmLoop"[r_, rows_, body_], j_Integer] := Module[{at, stored, memories, columns, w, turn, element, apart, elsewhere, swaps, written},
	at[t_] := addressTerm[#[[1]], #[[3]]] & /@ storesOf[body, <|r -> t|>];
	stored[t_] := valueAt[#[[2]], #[[3]], acc] & /@ storesOf[body, <|r -> t|>];
	(* the memory before each store of turn t, and after the last *)
	memories[t_] := FoldList["memoryUpdate"[#1, o, #2[[1]], #2[[2]]] &, acc, Transpose[{at[t], stored[t]}]];
	{w, columns} = columnsOf[at[i]];
	turn = First @ FirstPosition[columns, j]; element = KernelValue`Private`naturalTerm[w i + j];
	(* turn v is not turn i: each store of it is to another row *)
	apart[k_] := If[w === 1, "notEqualSymmetry"[v, i, hv], "rowApart"[i, v, w, j, k, "lessEqualTrue"[j + 1, w, holds], "lessEqualTrue"[k + 1, w, holds], hv]];
	elsewhere = transitive[Append[
		Table["memoryUpdateElement"[memories[v][[k]], o, at[v][[k]], stored[v][[k]], o, element, apart[columns[[k]]]], {k, Length[columns], 1, -1}],
		"equalityReflexivity"[acc[o][element]]]];
	(* turn i: the stores after the element's are to other columns; its value's reads are of other buffers, unchanged since m *)
	inputsOnly[stored[i][[turn]], acc, o];
	swaps = exchange[stored[i][[turn]], acc, {m[#1][#2], same[#1, #2, "equalFalse"[#1, o, fails]]} &];
	written = transitive[Join[
		Table["memoryUpdateElement"[memories[i][[k]], o, at[i][[k]], stored[i][[k]], o, element, "columnApart"[i, w, j, columns[[k]], fails]], {k, Length[columns], turn + 1, -1}],
		{"memoryUpdateSame"[memories[i][[turn]], o, element, stored[i][[turn]]]}, swaps[[All, 2]]]];
	With[{oo = o, el = element, ss = stored[i][[turn]] /. acc -> m, bb = body, rr = r, zz = zeros, hh = holds, elsewhereTerm = elsewhere, writtenTerm = written, step = stepName[l] @@ sizes, size = rows},
		With[{
				inputs = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[hc, Not[c == oo]]},
					"kstmFrame"[oo, c, k, bb, hc, hh, acc, "envUpdate"[zz, rr, "integerOfNatural"[v]]]],
				writes = Function[{Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"],
						Typed[same, ForAll[{Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers]}, Implies[Not[c == oo], acc[c][k] == m[c][k]]]]}, writtenTerm],
				others = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[hv, Not[v == i]]}, elsewhereTerm]},
			{ss, kernelClaim[env, l, sizes, o, loopsOf[statement], el, ss, "runBelowElement"[size, step, m, oo, el, ss, i, inputs, writes, others, below]]}]]
]
kernelClaim[env_, l_, sizes_, o_, loops_, element_, value_, proof_] := claimProof[env, $memory, Join[sizes, elementVariables[loops]], hypothesesOf[loops],
	"kstmRun"[kernelName[l] @@ sizes][m][zeros][o][element], value, {"Introduce" @@ Join[{m}, sizes, elementVariables[loops], hypothesisNames[loops]], "Exact"[proof]}]

(* the columns are a size too: {value, proof} for element i $bound + y, the row's loop inside turn i of the rows' loop.  Turn i's
   loop leaves the element's value there, by "runBelowElement" again; another turn's never comes to it, both columns being below the
   width of a row *)
loopProof[env_, l_, sizes_, o_, statement : "kstmLoop"[r_, rows_, row : "kstmLoop"[r2_, columns_, store : "kstmStore"[_, a_, x_]]], y] := Module[
		{at, stored, element = KernelValue`Private`naturalTerm[$bound i + y], written, apart, elsewhere},
	at[t_, c_] := addressTerm[a, <|r -> t, r2 -> c|>];
	stored[t_, c_, memory_] := valueAt[x, <|r -> t, r2 -> c|>, memory];
	inputsOnly[stored[i, y, acc], acc, o];
	written = transitive[Prepend[
		exchange[stored[i, y, acc2], acc2, With[{other = "equalFalse"[#1, o, fails]}, {m[#1][#2], "equalityTransitivity"[same2[#1, #2, other], same[#1, #2, other]]}] &][[All, 2]],
		"memoryUpdateSame"[acc2, o, element, stored[i, y, acc2]]]];
	apart = "memoryUpdateElement"[acc2, o, at[i, u], stored[i, u, acc2], o, element, "columnApart"[i, $bound, y, u, "equalOfNot"[y, u, "notEqualSymmetry"[u, y, hu]]]];
	elsewhere = "memoryUpdateElement"[acc2, o, at[v, u], stored[v, u, acc2], o, element,
		"rowApart"[i, v, $bound, y, u, "belowWithin"[y, columns, $bound, inside, boundOf[columns]], "belowWithin"[u, columns, $bound, lu, boundOf[columns]], hv]];
	With[{oo = o, el = element, ss = stored[i, y, m], bb = row, st = store, rr = r, rr2 = r2, zz = zeros, hh = holds, elsewhereTerm = elsewhere, writtenTerm = written, apartTerm = apart,
			step = stepName[l] @@ sizes, inner = innerName[l] @@ sizes, size = rows, width = columns},
		With[{
				inputs = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[hc, Not[c == oo]]},
					"kstmFrame"[oo, c, k, bb, hc, hh, acc, "envUpdate"[zz, rr, "integerOfNatural"[v]]]],
				innerInputs = Function[{Typed[u, NonNegativeIntegers], Typed[acc2, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[hc, Not[c == oo]]},
					"kstmFrame"[oo, c, k, st, hc, hh, acc2, "envUpdate"["envUpdate"[zz, rr, "integerOfNatural"[i]], rr2, "integerOfNatural"[u]]]],
				innerWrites = Function[{Typed[acc2, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"],
						Typed[same2, ForAll[{Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers]}, Implies[Not[c == oo], acc2[c][k] == acc[c][k]]]]}, writtenTerm],
				innerOthers = Function[{Typed[u, NonNegativeIntegers], Typed[acc2, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[hu, Not[u == y]]}, apartTerm],
				innerElsewhere = Function[{Typed[u, NonNegativeIntegers], Typed[acc2, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[lu, u < width]}, elsewhereTerm]},
			With[{
					writes = Function[{Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"],
							Typed[same, ForAll[{Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers]}, Implies[Not[c == oo], acc[c][k] == m[c][k]]]]},
						"runBelowElement"[width, inner[i], acc, oo, el, ss, y, innerInputs, innerWrites, innerOthers, inside]],
					others = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> "kernelValue"], Typed[hv, Not[v == i]]},
						"runBelowFrameWithin"[width, inner[v], acc, oo, el, innerElsewhere]]},
				{ss, kernelClaim[env, l, sizes, o, loopsOf[statement], el, ss, "runBelowElement"[size, step, m, oo, el, ss, i, inputs, writes, others, below]]}]]]
]

(* the width w of the rows i w + 0, ..., i w + w - 1 that one turn's stores fill, with their columns in order *)
columnsOf[at_] := With[{w = Length[at]}, With[{columns = KernelValue`Private`polynomial[#] - w i & /@ at},
	If[Sort[columns] =!= Range[0, w - 1] || at =!= (KernelValue`Private`naturalTerm[w i + #] & /@ columns),
		Throw[Failure["Address", <|"Message" -> "One turn's stores are to `Elements`, not to a row.", "Elements" -> at|>], unproved]];
	{w, columns}]]

(* the rows of a kernel that loops over the sizes: {width, columns}, the columns being numbers or y *)
rowsOf[statement : "kstmLoop"[r_, _, body_]] := Replace[loopsOf[statement], {
	{_, None} :> columnsOf[addressTerm[#[[1]], #[[3]]] & /@ storesOf[body, <|r -> i|>]],
	_ :> With[{at = addressTerm[body[[3, 2]], <|r -> i, body[[1]] -> y|>]}, If[at === KernelValue`Private`naturalTerm[$bound i + y], {$bound, {y}},
		Throw[Failure["Address", <|"Message" -> "The store is to `Element`, not to a row's element.", "Element" -> at|>], unproved]]]}]

(* the theorem of kernel l, <|"Output" -> o, "Loops" -> {rows, columns}, "Width" -> w, "Values" -> <|column -> value|>|>, for the
   element at the address k it leaves: {value, proof}, the kernel starting with the given memory *)
kernelElement[l_, kernel_, sizes_, memory_, k_] := Module[{symbolic = kernel["Loops"][[2]] =!= None, element = KernelValue`Private`polynomial[k], row, column},
	(* the row is the theorem's own, or that of a variable known to be below a size: the kernel checks that it is the rows' *)
	{row, column} = FirstCase[{#, Expand[element - kernel["Width"] #]} & /@ Join[{i}, Keys[insideOf]], {_, c_} /; If[symbolic, KeyExistsQ[insideOf, c], KeyExistsQ[kernel["Values"], c]],
		Throw[Failure["Row", <|"Message" -> "A kernel reads element `Element` of an earlier one's output, in no row of it.", "Element" -> k|>], unproved]];
	If[symbolic,
		{renamed[kernel["Values"][y], {row, column}] /. {i -> row, y -> column, m -> memory},
			elementName[l, y] @@ Join[{memory}, sizes, {row, column}, hypothesisNames[kernel["Loops"]] /. {below -> rowBelow[row], inside -> insideOf[column]}]},
		{renamed[kernel["Values"][column], {row}] /. {i -> row, m -> memory}, elementName[l, column] @@ Join[{memory}, sizes, {row, rowBelow[row]}]}]]
rowBelow[row_] := Lookup[insideOf, row, below]

(* the program, every kernel a loop over the same size: element i w + j of the last kernel's output, its value traced back through
   the kernels before *)
programProof[env_, sizes_, kernels_, j_, spec_] := Module[{count = Length[kernels], memory, value, step, steps, traced, last = Last[kernels], bounds, element},
	memory[0] = "finiteMemory"[m]; memory[l_] := memory[l] = "kstmRun"[kernelName[l] @@ sizes][memory[l - 1]][zeros];
	element = KernelValue`Private`naturalTerm[last["Width"] i + j];
	{value, step} = kernelElement[count, last, sizes, memory[count - 1], element];
	steps = {step};
	Do[
		traced = exchange[value, memory[l], Function[{b, k}, If[b === kernels[[l]]["Output"], kernelElement[l, kernels[[l]], sizes, memory[l - 1], k],
			{memory[l - 1][b][k], "kstmFrame"[kernels[[l]]["Output"], b, k, kernelName[l] @@ sizes, "equalFalse"[b, kernels[[l]]["Output"], fails], holds, memory[l - 1], zeros]}]]];
		If[traced =!= {}, value = renamed[traced[[-1, 1]], {}]]; steps = Join[steps, traced[[All, 2]]],
		{l, count - 1, 1, -1}];
	(* the sizes that are an inner loop's: the storage's rows are $bound wide *)
	bounds = Complement[DeleteCases[Union[kernels[[All, "Loops", 2]]], None], {last["Loops"][[2]]}];
	specProof[env, sizes, value, spec, elementVariables[last["Loops"]], Join[# <= $bound & /@ bounds, hypothesesOf[last["Loops"]]], Join[boundOf /@ bounds, hypothesisNames[last["Loops"]]],
		last["Output"], element, steps]
]

(* the element k that the program leaves in buffer o is the number spec: steps lead from it to the value, whose sums and maxima
   over a size are sums and maxima of numbers, a maximum's size being at least 1; then the numbers are equal *)
specProof[env_, sizes_, value_, spec_, variables_, hypotheses_, names_, o_, k_, steps_] := Block[{$rows = FirstCase[hypotheses, HoldPattern[i < size_] :> size]}, Module[{s = specAt[spec, m], x, lowering,
		positive = Union @ Cases[{value}, "valueMaximumBelow"[size_, HoldPattern[Function[{Typed[u_, _]}, a_]]] /; FreeQ[Cases[{a}, "integerLessValue"[__], Infinity], u] :> size, Infinity]},
	{x, lowering} = lowered[value, m];
	claimProof[env, $numbers, Join[sizes, variables], Join[1 <= # & /@ positive, hypotheses], "kstmRun"["program" @@ sizes]["finiteMemory"[m]][zeros][o][k], "finite"[s],
		Join[{"Introduce" @@ Join[{m}, sizes, variables, positiveOf /@ positive, names]}, Replace[x, {
			"finite"[s] :> {"Exact"[transitive[Join[steps, lowering, {"equalityReflexivity"["finite"[s]]}]]]},
			"finite"[number_] :> Join[{"Have"[agrees, number == s]}, KernelValue`Private`equationTactics[number, s, m], {"Exact"[transitive[Join[steps, lowering, {"finiteCongruence"[number, s, agrees]}]]]}],
			(* a value that is no number leaves the goal open *)
			_ :> {}}]]]
]]

(* the sizes are only summed over: element j of an output of numbered extents *)
sumProof[env_, sizes_, o_, statement_, j_, spec_] := Module[{stores = storesOf[statement, <||>], at},
	at = Position[addressTerm[#[[1]], #[[3]]] & /@ stores, j, {1}];
	If[Length[at] =!= 1, Throw[Failure["Element", <|"Message" -> "Element `Column` is stored `Times` times.", "Column" -> j, "Times" -> Length[at]|>], unproved]];
	specProof[env, sizes, valueAt[#[[2]], #[[3]], "finiteMemory"[m]] & @ stores[[at[[1, 1]]]], spec, {}, {}, {}, o, j, {}]
]

(* === cases === *)

(* "Element"[read, index] is the program's value at an output index, sizeSum[n, f] being f[0] + ... + f[n - 1] and
   sizeMaximum[n, f] the largest of them *)
$KernelValueSizeCases = {
	<|"Name" -> "scale and shift", "Program" -> (2 # + 1 &), "Shapes" -> {{n, 4}}, "Output" -> {n, 4}, "Element" -> (2 #1[1][#2] + 1 &)|>,
	<|"Name" -> "row sums", "Program" -> (Total[#, {2}] &), "Shapes" -> {{n, 4}}, "Output" -> {n}, "Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}], {k, 0, 3}]]|>,
	<|"Name" -> "matrix product", "Program" -> Dot, "Shapes" -> {{n, 4}, {4, 3}}, "Output" -> {n, 3},
		"Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}] read[2][{k, at[[2]]}], {k, 0, 3}]]|>,
	<|"Name" -> "relu", "Program" -> TReLU, "Spec" -> (Map[Ramp, #, {2}] &), "Shapes" -> {{n, 4}}, "Output" -> {n, 4}, "Element" -> (Ramp[#1[1][#2]] &)|>,
	<|"Name" -> "two-layer network", "Program" -> (TReLU[#1 . #2] . #3 &), "Spec" -> (Map[Ramp, #1 . #2, {2}] . #3 &), "Shapes" -> {{n, 2}, {2, 3}, {3, 2}}, "Output" -> {n, 2}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, Sum[Ramp[Sum[read[1][{at[[1]], k}] read[2][{k, h}], {k, 0, 1}]] read[3][{h, at[[2]]}], {h, 0, 2}]]|>,
	<|"Name" -> "column sums", "Program" -> (Total[#] &), "Shapes" -> {{n, 4}}, "Output" -> {4}, "Element" -> Function[{read, at}, sizeSum[n, read[1][{#, at[[1]]}] &]]|>,
	<|"Name" -> "matrix product over the size", "Program" -> Dot, "Shapes" -> {{2, n}, {n, 3}}, "Output" -> {2, 3},
		"Element" -> Function[{read, at}, sizeSum[n, read[1][{at[[1]], #}] read[2][{#, at[[2]]}] &]]|>,
	(* a loop over one size, a sum over the other *)
	<|"Name" -> "row sums, n x k", "Program" -> (Total[#, {2}] &), "Shapes" -> {{n, q}}, "Output" -> {n}, "Element" -> Function[{read, at}, sizeSum[q, read[1][{at[[1]], #}] &]]|>,
	<|"Name" -> "column sums, n x k", "Program" -> (Total[#] &), "Shapes" -> {{n, q}}, "Output" -> {q}, "Element" -> Function[{read, at}, sizeSum[n, read[1][{#, at[[1]]}] &]]|>,
	<|"Name" -> "total, n x k", "Program" -> (Total[#, 2] &), "Shapes" -> {{n, q}}, "Output" -> {}, "Element" -> Function[{read, at}, sizeSum[n, Function[row, sizeSum[q, read[1][{row, #}] &]]]]|>,
	<|"Name" -> "matrix product, n x k by k x 3", "Program" -> Dot, "Shapes" -> {{n, q}, {q, 3}}, "Output" -> {n, 3},
		"Element" -> Function[{read, at}, sizeSum[q, read[1][{at[[1]], #}] read[2][{#, at[[2]]}] &]]|>,
	(* a loop over one size inside a loop over the other *)
	<|"Name" -> "scale and shift, n x k", "Program" -> (2 # + 1 &), "Shapes" -> {{n, q}}, "Output" -> {n, q}, "Element" -> (2 #1[1][#2] + 1 &)|>,
	<|"Name" -> "relu, n x k", "Program" -> TReLU, "Spec" -> (Map[Ramp, #, {2}] &), "Shapes" -> {{n, q}}, "Output" -> {n, q}, "Element" -> (Ramp[#1[1][#2]] &)|>,
	<|"Name" -> "transpose, n x k", "Program" -> (2 Transpose[#] &), "Shapes" -> {{n, q}}, "Output" -> {q, n}, "Element" -> (2 #1[1][Reverse[#2]] &)|>,
	<|"Name" -> "broadcast sum, n x k", "Program" -> (#1 + #2 &), "Spec" -> Function[{x, v}, (# + v) & /@ x], "Shapes" -> {{n, q}, {q}}, "Output" -> {n, q},
		"Element" -> Function[{read, at}, read[1][at] + read[2][{at[[2]]}]]|>,
	<|"Name" -> "matrix product, n x 4 by 4 x k", "Program" -> Dot, "Shapes" -> {{n, 4}, {4, q}}, "Output" -> {n, q},
		"Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}] read[2][{k, at[[2]]}], {k, 0, 3}]]|>,
	<|"Name" -> "Gram matrix, n x n", "Program" -> (# . Transpose[#] &), "Shapes" -> {{n, 4}}, "Output" -> {n, n},
		"Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}] read[1][{at[[2]], k}], {k, 0, 3}]]|>,
	(* programs of several kernels with two sizes *)
	<|"Name" -> "network, k inputs", "Program" -> (TReLU[#1 . #2] . #3 &), "Spec" -> (Map[Ramp, #1 . #2, {2}] . #3 &), "Shapes" -> {{n, q}, {q, 3}, {3, 2}}, "Output" -> {n, 2}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, Total[Function[h, Ramp[sizeSum[q, read[1][{at[[1]], #}] read[2][{#, h}] &]] read[3][{h, at[[2]]}]] /@ Range[0, 2]]]|>,
	<|"Name" -> "network, k hidden units", "Program" -> (TReLU[#1 . #2] . #3 &), "Spec" -> (Map[Ramp, #1 . #2, {2}] . #3 &), "Shapes" -> {{n, 2}, {2, q}, {q, 2}}, "Output" -> {n, 2}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, sizeSum[q, Function[h, Ramp[Sum[read[1][{at[[1]], k}] read[2][{k, h}], {k, 0, 1}]] read[3][{h, at[[2]]}]]]]|>,
	(* division, and functions whatever they compute *)
	<|"Name" -> "sigmoid, n x k", "Program" -> TSigmoid, "Spec" -> (1 / (1 + Exp[-#]) &), "Shapes" -> {{n, q}}, "Output" -> {n, q}, "Element" -> (1 / (1 + Exp[-#1[1][#2]]) &)|>,
	<|"Name" -> "rows over their sums, n x k", "Program" -> (Transpose[Transpose[#] / Total[#, {2}]] &), "Spec" -> Map[# / Total[#] &], "Shapes" -> {{n, q}}, "Output" -> {n, q}, "From" -> 1, "Kernels" -> 2,
		"Element" -> Function[{read, at}, read[1][at] / sizeSum[q, read[1][{at[[1]], #}] &]]|>,
	<|"Name" -> "softmax, n x 4", "Program" -> TSoftmax, "Spec" -> Map[KernelValueCases`Private`softmax], "Shapes" -> {{n, 4}}, "Output" -> {n, 4}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, KernelValueCases`Private`softmax[Table[read[1][{at[[1]], k}], {k, 0, 3}]][[at[[2]] + 1]]]|>,
	<|"Name" -> "attention, n queries", "Program" -> (TSoftmax[#1 . Transpose[#2] / 2] . #3 &), "Spec" -> ((KernelValueCases`Private`softmax /@ (#1 . Transpose[#2] / 2)) . #3 &),
		"Shapes" -> {{n, 4}, {2, 4}, {2, 2}}, "Output" -> {n, 2}, "Kernels" -> 5,
		"Element" -> Function[{read, at}, KernelValueCases`Private`softmax[Table[Sum[read[1][{at[[1]], k}] read[2][{h, k}], {k, 0, 3}] / 2, {h, 0, 1}]] . Table[read[3][{h, at[[2]]}], {h, 0, 1}]]|>,
	<|"Name" -> "row maxima, n x k", "Program" -> (TUOpReduce[#, 1, "MAX"] &), "Spec" -> Map[Max], "Shapes" -> {{n, q}}, "Output" -> {n}, "Element" -> Function[{read, at}, sizeMaximum[q, read[1][{at[[1]], #}] &]]|>,
	<|"Name" -> "softmax, n x k", "Program" -> TSoftmax, "Spec" -> Map[KernelValueCases`Private`softmax], "Shapes" -> {{n, q}}, "Output" -> {n, q}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, softmaxOver[q, read[1][{at[[1]], #}] &, at[[2]]]]|>,
	<|"Name" -> "attention, n queries, k keys", "Program" -> (TSoftmax[#1 . Transpose[#2] / 2] . #3 &), "Spec" -> ((KernelValueCases`Private`softmax /@ (#1 . Transpose[#2] / 2)) . #3 &),
		"Shapes" -> {{n, 4}, {q, 4}, {q, 2}}, "Output" -> {n, 2}, "Kernels" -> 5,
		"Element" -> Function[{read, at}, With[{score = Function[h, Sum[read[1][{at[[1]], k}] read[2][{h, k}], {k, 0, 3}] / 2]},
			sizeSum[q, Function[h, softmaxOver[q, score, h] read[3][{h, at[[2]]}]]]]]|>,
	(* attention with a mask: given as numbers to add to the scores, and the causal one, by which row i is attention to the first i + 1 keys *)
	<|"Name" -> "masked attention, n queries, k keys", "Program" -> (TAttention[#1, #2, #3, "Mask" -> #4] &), "Spec" -> ((KernelValueCases`Private`softmax /@ (#1 . Transpose[#2] / 2 + #4)) . #3 &),
		"Shapes" -> {{n, 4}, {q, 4}, {q, 2}, {n, q}}, "Output" -> {n, 2}, "Kernels" -> 5,
		"Element" -> Function[{read, at}, With[{score = Function[h, Sum[read[1][{at[[1]], k}] read[2][{h, k}], {k, 0, 3}] / 2 + read[4][{at[[1]], h}]]},
			sizeSum[q, Function[h, softmaxOver[q, score, h] read[3][{h, at[[2]]}]]]]]|>,
	<|"Name" -> "causal attention, n tokens", "Program" -> (TAttention[#1, #2, #3, "Mask" -> "Causal"] &), "Spec" -> (KernelValueCases`Private`causal[#1 . Transpose[#2] / 2] . #3 &),
		"Shapes" -> {{n, 4}, {n, 4}, {n, 2}}, "Output" -> {n, 2}, "Kernels" -> 5,
		"Element" -> Function[{read, at}, With[{score = Function[h, Sum[read[1][{at[[1]], k}] read[2][{h, k}], {k, 0, 3}] / 2], keys = at[[1]] + 1},
			sizeSum[keys, Function[h, softmaxOver[keys, score, h] read[3][{h, at[[2]]}]]]]]|>,
	<|"Name" -> "causal self-attention, n tokens", "Program" -> (TAttention[#1 . #2, #1 . #3, #1 . #4, "Mask" -> "Causal"] &),
		"Spec" -> (KernelValueCases`Private`causal[(#1 . #2) . Transpose[#1 . #3] / 2] . (#1 . #4) &), "Shapes" -> {{n, 2}, {2, 4}, {2, 4}, {2, 1}}, "Output" -> {n, 1}, "Kernels" -> 8,
		"Element" -> Function[{read, at}, With[{projected = Function[{b, row, column}, Sum[read[1][{row, k}] read[b][{k, column}], {k, 0, 1}]], keys = at[[1]] + 1},
			With[{score = Function[h, Sum[projected[2, at[[1]], c] projected[3, h, c], {c, 0, 3}] / 2]}, sizeSum[keys, Function[h, softmaxOver[keys, score, h] projected[4, h, at[[2]]]]]]]]|>
};
(* element at of the softmax of f[0], ..., f[size - 1] *)
softmaxOver[size_, f_, at_] := Exp[f[at] - sizeMaximum[size, f]] / sizeSum[size, Function[h, Exp[f[h] - sizeMaximum[size, f]]]]

atBound[x_] := x /. {n -> $bound, q -> $bound}
sizesOf[case_] := Select[{n, q}, ! FreeQ[case["Shapes"], #] &]

(* the storage of an argument is sized at the bound, whatever the sizes *)
elementOf[shape_, index_] := Fold[#1 #2[[1]] + #2[[2]] &, 0, Transpose[{atBound[shape], index}]]
readOf[shapes_] := Function[b, Function[index, KernelValueRead[b, Expand[elementOf[shapes[[b]], index]]]]]

(* the case's formula is the Wolfram Language's value of its program where every size is 1, 2 or 3 *)
formulaQ[case_] := AllTrue[Thread[sizesOf[case] -> #] & /@ Tuples[{1, 2, 3}, Length[sizesOf[case]]], Function[values, With[{
		arrays = MapIndexed[Function[{shape, at}, Array[readOf[case["Shapes"]][First[at]][{##} - 1] &, shape /. values]], case["Shapes"]],
		formula = Array[case["Element"][readOf[case["Shapes"]], {##} - 1] &, case["Output"] /. values] //. {sizeSum[size_, f_] :> Sum[f[k], {k, 0, (size /. values) - 1}], sizeMaximum[size_, f_] :> Max[f /@ Range[0, (size /. values) - 1]]}},
	Expand[Flatten[{Lookup[case, "Spec", case["Program"]] @@ arrays}]] === Expand[Flatten[{formula}]]]]]

(* the index of element j of an array of the extents dims *)
indexOf[j_, dims_] := Reverse[FoldPairList[{Mod[#1, #2], Quotient[#1, #2]} &, j, Reverse[dims]]]
declared[env_, declarations_] := With[{new = TypeTheoryEnvironment[env, declarations]}, If[Head[new] =!= TypeTheoryEnvironment, Throw[new, unproved]]; new]
finishedQ[p_] := Head[p] === TypeTheoryProof && p["Goals"] === {}

(* the theorem of a kernel that loops over the sizes, one per column, declared in env: {env, the kernel as programProof takes it} *)
kernelTheorems[env_, l_, sizes_, o_, statement_] := Module[{w, columns, rows},
	{w, columns} = rowsOf[statement]; columns = Sort[columns];
	rows = loopProof[env, l, sizes, o, statement, #] & /@ columns;
	If[! AllTrue[rows[[All, 2]], finishedQ], Throw[Failure["Kernel", <|"Message" -> "Kernel `Kernel` has the open proof `Proof`.", "Kernel" -> l, "Proof" -> SelectFirst[rows[[All, 2]], ! finishedQ[#] &]|>], unproved]];
	{declared[env, MapThread[With[{name = elementName[l, #1]}, TypeTheoryTheorem[name, #2]] &, {columns, rows[[All, 2]]}]],
		<|"Output" -> o, "Loops" -> loopsOf[statement], "Width" -> w, "Values" -> AssociationThread[columns -> rows[[All, 1]]]|>}]

runCase[env_, case_, mutate_ : Identity] := Catch[Block[{$masks = {}}, Module[{t0 = AbsoluteTime[], sizes = sizesOf[case], ids, values, numbers, args, before, result, data, kids, outputs, places, buffer, statements, penv, count = Length[case["Shapes"]],
		at, columns, formula, functions, parameters, kernels = {}, theorem, proofs, checked, numels, accesses},
	If[! formulaQ[case], Throw[Failure["Formula", <|"Message" -> "The case's formula is not the program's value."|>], unproved]];
	TInit[]; ids = AssociationMap[TKVarAlloc[1, $bound] &, sizes]; values = Thread[sizes -> Take[{5, 3}, Length[sizes]]];
	numbers = KernelValueCases`Private`numbersOf[case, atBound[case["Shapes"]]];
	args = MapThread[Function[{x, shape}, Fold[Function[{t, axis}, If[MemberQ[sizes, shape[[axis]]], TSymbolicAxis[t, axis - 1, ids[shape[[axis]]]], t]],
		TTensorCreate[NumericArray[N[x], "Real32"]], Range[Length[shape]]]], {numbers, case["Shapes"]}];
	KeyValueMap[TKVarSet[#2, #1 /. values] &, ids]; before = TKernelCount[];
	result = TWnf[TMaterialize[TNf[case["Program"] @@ args]]];
	data = KernelValueCases`Private`sameDataQ[Normal[TTensorData[result]], Lookup[case, "Spec", case["Program"]] @@ MapThread[Take[#1, Sequence @@ (#2 /. values)] &, {numbers, case["Shapes"]}]];
	kids = Range[before, TKernelCount[] - 1];
	If[Length[kids] =!= Lookup[case, "Kernels", 1], Throw[Failure["Kernels", <|"Message" -> "The program made the kernels `Kernels`.", "Kernels" -> kids|>], unproved]];
	outputs = TKernelTable[][[kids, 2]];
	places = First[KernelValueCases`Private`storageOf[Replace[TTermExpr[#], "TEN"[tid_Integer] :> tid]]] & /@ args;
	(* the program's buffer an input tensor of a kernel reads *)
	buffer[tid_] := With[{storage = KernelValueCases`Private`storageOf[tid]}, Which[
		MemberQ[outputs, tid], count + First @ FirstPosition[outputs, tid],
		MemberQ[kids, storage[[2]]], count + First @ FirstPosition[kids, storage[[2]]],
		MemberQ[places, storage[[1]]], First @ FirstPosition[places, storage[[1]]],
		True, Throw[Failure["Buffer", <|"Message" -> "Tensor `Tensor` is no argument and no kernel's output.", "Tensor" -> tid|>], unproved]]];
	statements = MapIndexed[KernelStatement[#1, Association[Prepend[MapIndexed[First[#2] -> buffer[#1] &, TKernelInputs[kids[[First[#2]]]]], 0 -> count + First[#2]]]] &,
		mutate[TTermExpr[TKernelStoreRoot[#]] /. KeyValueMap["NUM"[15 * 2^28 + #2] -> "NUM"[#1] &, ids] & /@ kids]];
	Scan[If[FailureQ[#], Throw[#, unproved]] &, statements];
	(* an element's index: its row i, and its column a number or y *)
	at[j_] := Which[j === y, {i, y}, MemberQ[sizes, First[case["Output"], None]], Prepend[indexOf[j, Rest[case["Output"]]], i], True, indexOf[j, case["Output"]]];
	columns = If[MemberQ[sizes, First[case["Output"], None]] && IntersectingQ[sizes, Rest[case["Output"]]], {y}, Range[0, Times @@ DeleteCases[case["Output"], n | q] - 1]];
	formula[j_] := case["Element"][readOf[case["Shapes"]], at[j]];
	(* the program's variables: the functions it applies, whatever they compute, and its sizes *)
	functions = KernelValue`Private`unknownFunctionsIn[{statements, specAt[formula[#], m] & /@ columns}]; parameters = Join[functions, sizes];
	penv = declared[env, Join @@ MapIndexed[kernelDefinitions[First[#2], #1, parameters] &, statements]];
	penv = declared[penv, {defined["program", parameters, Fold["kstmThen"[#1, #2] &, Table[kernelName[l] @@ parameters, {l, Length[kids]}]], "kstm"]}];
	proofs = Which[
		! MemberQ[loopsOf /@ statements, None] && SameQ @@ (First[loopsOf[#]] & /@ statements),
			Do[{penv, theorem} = kernelTheorems[penv, l, parameters, count + l, statements[[l]]]; AppendTo[kernels, theorem], {l, Length[kids]}];
			$masks = maskForms[kernels[[All, "Values"]]]; penv = declared[penv, Join @@ MapIndexed[maskTheorems[penv, #1, First[#2]] &, $masks]];
			Table[MemoryConstrained[programProof[penv, parameters, kernels, j, formula[j]], 2*10^9, $Aborted], {j, columns}],
		Length[kids] === 1,
			Table[MemoryConstrained[sumProof[penv, parameters, count + 1, First[statements], j, formula[j]], 2*10^9, $Aborted], {j, columns}],
		True, Throw[Failure["Schedule", <|"Message" -> "Only kernels that all loop over the same size are proved one after another."|>], unproved]];
	numels = Join[AssociationThread[Range[count], Times @@@ atBound[case["Shapes"]]], AssociationThread[count + Range[Length[kids]], TKernelTable[][[kids, 6]]]];
	accesses = Union @ Flatten[Reap[KernelValue`Private`ran[atBound[Fold["kstmThen"[#1, #2] &, statements]], <||>, <||>, m], KernelValue`Private`access][[2]], 1];
	checked = TypeTheoryEnvironment[penv, MapIndexed[TypeTheoryTheorem["element" <> ToString[First[#2]], #1] &, Select[proofs, finishedQ]]];
	<|"Kernels" -> Length[kids], "Elements" -> Length[columns], "Proved" -> Count[proofs, _?finishedQ], "InBounds" -> AllTrue[accesses, 0 <= #[[2]] < Lookup[numels, #[[1]], 0] &], "Checked" -> Head[checked] === TypeTheoryEnvironment, "Data" -> data,
		"Axes" -> (StringReplace[KernelValueCases`Private`axesOf[#], KeyValueMap[ToString[15 * 2^28 + #2] -> $names[#1] &, ids]] & /@ kids),
		"Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Open" -> Select[proofs, ! finishedQ[#] &]|>
]], unproved | KernelValue`Private`kernelValue]

named[name_, row_] := If[FailureQ[row], <|"Name" -> name, "Failure" -> row|>, Prepend[row, "Name" -> name]]

(* TTensorViewDebug answers only with THVM_WL_TENSOR_VIEW_DEBUG set *)
KernelValueSizeCases[env_] := (SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"]; Map[named[#Name, runCase[env, #]] &, $KernelValueSizeCases])

$mutants = {
	{"scale and shift", "+ made *", ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]},
	{"matrix product", "the first load one element on", MapAt[KernelValueCases`Private`nextElement, 1]},
	{"relu", "the comparison turned round", ReplaceAll["UOP"["CMPLT", a_, b_] :> "UOP"["CMPLT", b, a]]},
	{"two-layer network", "the first kernel's * made +", MapAt[ReplaceAll["UOP"["MUL", a_, b_] :> "UOP"["ADD", a, b]], 1]},
	{"column sums", "the load one element on", MapAt[KernelValueCases`Private`nextElement, 1]},
	{"column sums", "the sum over the size's upper bound", ReplaceAll["NUM"[n] -> "NUM"[$bound]]},
	{"row sums, n x k", "the sum over the other size", ReplaceAll["UOP"["RANGE", a_, k_, "NUM"[q]] :> "UOP"["RANGE", a, k, "NUM"[n]]]},
	{"scale and shift, n x k", "+ made *", ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]},
	{"transpose, n x k", "rows and columns not exchanged", Map[Function[store, store /. "UOP"["INDEX_E", b_, _] :> With[{at = store[[3]]}, "UOP"["INDEX_E", b, at] /; True]]]},
	{"broadcast sum, n x k", "the vector read by rows", ReplaceAll["UOP"["INDEX_E", b_, "UOP"["RANGE", "NUM"[1], k_, _]] :> "UOP"["INDEX_E", b, "UOP"["RANGE", "NUM"[0], k, "NUM"[n]]]]},
	{"network, k hidden units", "the first kernel's * made +", MapAt[ReplaceAll["UOP"["MUL", a_, b_] :> "UOP"["ADD", a, b]], 1]},
	{"sigmoid, n x k", "+ made *", ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]},
	{"softmax, n x 4", "the sum's kernel without its maximum", MapAt[ReplaceAll["UOP"["NEG", _] :> "UOP"["CONST", "NUM"["f32", 0]]], 2]},
	{"causal attention, n tokens", "the maximum's kernel without its mask", MapAt[ReplaceAll["UOP"["IWHERE", __] :> "UOP"["CONST", "NUM"["f32", 0]]], 2]},
	{"softmax, n x k", "the maximum over the other size", MapAt[ReplaceAll["UOP"["RANGE", a_, k_, "NUM"[q]] :> "UOP"["RANGE", a, k, "NUM"[n]]], 1]}
};

KernelValueSizeMutants[env_] := (SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Function[mutant, With[{row = named[mutant[[1]] <> ", " <> mutant[[2]], runCase[env, SelectFirst[$KernelValueSizeCases, #Name === mutant[[1]] &], mutant[[3]]]]},
		Append[row, "Refused" -> KernelValueCases`Private`refusedQ[row]]]], $mutants])

End[]
EndPackage[]
