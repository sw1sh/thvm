(* KernelValueSizes.wl - thvm kernels with a symbolic size, proved for every size at once.

   A tensor axis marked with TSymbolicAxis lifts to a RANGE whose extent is the
   variable's id (KVAR_BASE | id, src/thvm.h), so one kernel runs at every size.  Its
   statement (KernelValue.wl) is then a function "program"[n] of the size, a natural
   number, and the theorem holds for every n and every memory m:

     size axis a loop     ForAll[{m, n, i}, i < n \[Implies]
                            "kstmRun"["program"[n]][m][zeros][output][i w + j] == spec]
     size axis a sum      ForAll[{m, n}, "kstmRun"["program"[n]][m][zeros][output][j] == spec]

   for each j below the row's width w, the spec being an expression in the reads
   m[b][k] and in "sumBelow"[n, f].

   A loop of n turns is no computation, so the first form rests on "runBelowElement",
   proved by induction on n: where turn i leaves x in an element whatever the memory it
   starts from, as long as the other buffers are untouched, and no other turn writes
   that element, the loop leaves x there.  "kstmFrame" gives that a statement leaves
   every buffer it does not store to as it was, "rowApart" and "columnApart" that
   i w + j is another element than v w + k.  A sum over n is compared term by term,
   "sumBelowCongruence".

   A case's "Element" gives the program's value at an output index as a formula in the
   size.  It is checked against the Wolfram Language's value of the program on
   symbolic arrays at sizes 1, 2 and 3.  Every access is checked to be in bounds at the
   size's upper bound, which the buffers are sized at and whose loops hold those of
   every smaller size.

   Kernels that all loop over the size are proved one after another: the value of the
   last, its reads of an earlier kernel's output replaced by what that kernel's theorem
   says is stored there.

   Usage, with THVMLink, TypeTheory, UOpCertificate.wl, KernelValue.wl and
   KernelValueCases.wl loaded:

     KernelValueSizeCases[KernelValueSizeEnvironment[]]   (* one row per case *) *)

BeginPackage["KernelValueSizes`", {"WolframInstitute`TypeTheory`", "WolframInstitute`THVMLink`", "KernelValue`", "KernelValueCases`"}]

KernelValueSizeEnvironment::usage = "KernelValueSizeEnvironment[] is KernelValueEnvironment[] with the theorems about loops of any length."
$KernelValueSizeCases::usage = "$KernelValueSizeCases is the list of tensor programs with a symbolic size whose kernels KernelValueSizeCases proves."
KernelValueSizeCases::usage = "KernelValueSizeCases[env] proves the kernel of every case of $KernelValueSizeCases for every size and gives one row per case."
KernelValueSizeMutants::usage = "KernelValueSizeMutants[env] breaks the kernels of six cases (an operation, a load's address, a comparison, a sum that ignores the size) and gives, for each, its row and whether its proof is refused."

Begin["`Private`"]

SetAttributes[lemma, HoldAll]
lemma[name_, statement_, tactics_] := Function[before, With[{given = before}, With[{proof = TypeTheoryProof[statement, given, tactics]},
	If[proof["Goals"] =!= {}, Throw[Failure["OpenLemma", <|"Message" -> "`Lemma` is open: `Goals`.", "Lemma" -> name, "Goals" -> ToString[proof["Goals"], InputForm]|>], sizes]];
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
	lemma["memoryUpdateSame", ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, Integers]}, "memoryUpdate"[m, b, k, x][b][k] == x],
		{"Introduce"[m, b, k, x], "Change"[choose[m[b][k], choose[m[b][k], x, "equal"[k, k]], "equal"[b, b]] == x], "RewriteRepeated"["equalSame"]}],
	lemma["memoryUpdateBuffer",
		ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, Integers], Typed[c, N0], Typed[j, N0]}, Implies[Not[c == b], "memoryUpdate"[m, b, k, x][c][j] == m[c][j]]],
		{"Introduce"[m, b, k, x, c, j, h], "Change"[choose[m[c][j], choose[m[c][j], x, "equal"[j, k]], "equal"[c, b]] == m[c][j]], "Rewrite"["equalOfNot"[c, b, h]], "Reflexivity"}],
	lemma["memoryUpdateElement",
		ForAll[{Typed[m, memoryType], Typed[b, N0], Typed[k, N0], Typed[x, Integers], Typed[c, N0], Typed[j, N0]}, Implies[Not[j == k], "memoryUpdate"[m, b, k, x][c][j] == m[c][j]]],
		{"Introduce"[m, b, k, x, c, j, h], "Change"[choose[m[c][j], choose[m[c][j], x, "equal"[j, k]], "equal"[c, b]] == m[c][j]], "Rewrite"["equalOfNot"[j, k, h]],
			"Cases"["equal"[c, b]], "Reflexivity", "Reflexivity"}],
	lemma["runBelowFrame",
		ForAll[{Typed[n, N0], Typed[step, stepType], Typed[m, memoryType], Typed[b, N0], Typed[j, N0]},
			Implies[ForAll[{Typed[v, N0], Typed[acc, memoryType]}, step[v][acc][b][j] == acc[b][j]], "runBelow"[n, step, m][b][j] == m[b][j]]],
		{"Introduce"[n, step, m, b, j, h], "Induction"[n], "Reflexivity", "Introduce"[p, ih], "Change"[step[p]["runBelow"[p, step, m]][b][j] == m[b][j]],
			"Rewrite"[h[p, "runBelow"[p, step, m]]], "Exact"[ih]}],
	(* turn i leaves x in element j of buffer o, no other turn touches it, and no turn writes another buffer *)
	lemma["runBelowElement",
		ForAll[{Typed[n, N0], Typed[step, stepType], Typed[m, memoryType], Typed[o, N0], Typed[j, N0], Typed[x, Integers], Typed[i, N0]},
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
	lemma["sumBelowCongruence",
		ForAll[{Typed[n, N0], Typed[f, N0 -> Integers], Typed[g, N0 -> Integers]}, Implies[ForAll[{Typed[v, N0]}, f[v] == g[v]], "sumBelow"[n, f] == "sumBelow"[n, g]]],
		{"Introduce"[n, f, g, h], "Induction"[n], "Reflexivity", "Introduce"[p, ih],
			"Change"["integerAddition"["sumBelow"[p, f], f[p]] == "integerAddition"["sumBelow"[p, g], g[p]]], "Rewrite"[ih], "Rewrite"[h[p]]}],
	(* rows of width w: another row, or another column, is another element *)
	lemma["rowApart",
		ForAll[{Typed[i, N0], Typed[v, N0], Typed[w, N0], Typed[j, N0], Typed[k, N0]},
			Implies["lessEqual"[j + 1, w] == "true", Implies["lessEqual"[k + 1, w] == "true", Implies[Not[v == i], Not[i w + j == v w + k]]]]],
		{"Introduce"[i, v, w, j, k, h1, h2, h3, q], "Have"[b1, j + 1 <= w], "Exact"["lessEqualTrue"[j + 1, w, h1]], "Have"[b2, k + 1 <= w], "Exact"["lessEqualTrue"[k + 1, w, h2]],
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
}] //. choose[f_, t_, b_] :> InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], f, t, b] /.
	stepType -> (N0 -> memoryType -> N0 -> N0 -> Integers) /. memoryType -> (N0 -> N0 -> Integers) /. N0 -> NonNegativeIntegers]

KernelValueSizeEnvironment[] := Catch[Fold[TypeTheoryEnvironment[#1, #2[#1]] &, KernelValueEnvironment[], $declarations], sizes]

(* === terms === *)

(* a natural number linear in one variable, written v w + j *)
naturalTerm[a_Integer] := a
naturalTerm[a_] := With[{v = First[Variables[a]]}, With[{w = Coefficient[a, v], j = a /. v -> 0},
	With[{row = If[w === 1, v, "naturalTimes"[v, w]]}, If[j === 0, row, "naturalPlus"[row, j]]]]]

(* the form a uop address computes to, its variables' values given by env, numbers or the size's variables *)
addressTerm[i_, env_] := Replace[i, {
	"uopConstant"["integerOfNatural"[c_]] :> c,
	"uopVariable"[r_] :> Lookup[env, r, 0],
	"uopAdd"[a_, b_] :> Replace[{addressTerm[a, env], addressTerm[b, env]}, {{x_Integer, y_Integer} :> x + y, {x_, 0} :> x, {"naturalPlus"[x_, y_Integer], c_Integer} :> "naturalPlus"[x, y + c], {x_, y_} :> "naturalPlus"[x, y]}],
	"uopMultiply"[a_, b_] :> Replace[{addressTerm[a, env], addressTerm[b, env]}, {{x_Integer, y_Integer} :> x y, {_, 0} :> 0, {x_, y_} :> "naturalTimes"[x, y]}],
	_ :> Throw[Failure["Address", <|"Message" -> "No natural number for the address `Term` at a symbolic size.", "Term" -> ToString[Short[i, 3], InputForm]|>], sizes]
}]
polynomial[t_] := Expand[t /. {"naturalPlus" -> Plus, "naturalTimes" -> Times}]

(* the value of a kval term in the memory m, its variables' values given by env *)
valueAt[e_, env_, m_] := Replace[e, {
	"kvalConstant"[c_] :> c,
	"kvalLoad"[b_, i_] :> m[b][addressTerm[i, env]],
	"kvalAdd"[x_, y_] :> "integerAddition"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalMultiply"[x_, y_] :> "integerMultiplication"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalReduce"[r_, k_Integer, x_] :> Fold["integerAddition"[#1, #2] &, "integerOfNatural"[0], Table[valueAt[x, Append[env, r -> t], m], {t, 0, k - 1}]],
	"kvalReduce"[r_, size, x_] :> With[{summand = valueAt[x, Append[env, r -> v], m]}, "sumBelow"[n, Function[{Typed[v, NonNegativeIntegers]}, summand]]],
	"kvalLess"[x_, y_] :> "integerLessValue"[valueAt[x, env, m], valueAt[y, env, m]],
	"kvalSelect"[c_, x_, y_] :> "integerSelect"[valueAt[c, env, m], valueAt[x, env, m], valueAt[y, env, m]],
	_ :> Throw[Failure["Value", <|"Message" -> "No value for `Term` at a symbolic size.", "Term" -> ToString[Short[e, 3], InputForm]|>], sizes]
}]

(* the stores of a statement whose loops all have a number for extent, in order: {address, value, environment} *)
storesOf["kstmStore"[_, i_, x_], env_] := {{i, x, env}}
storesOf["kstmLoop"[r_, k_Integer, s_], env_] := Join @@ Table[storesOf[s, Append[env, r -> t]], {t, 0, k - 1}]
storesOf[s_, _] := Throw[Failure["Loop", <|"Message" -> "The size is no outermost loop of the kernel: `Statement`.", "Statement" -> ToString[Short[s, 3], InputForm]|>], sizes]

(* a spec entry as an integer term, in the form KernelValue.wl's equationTactics bring a kernel's value to; its reads'
   elements may depend on the size's variables *)
specAt[e_, m_] := KernelValue`Private`specTerm[Expand[e /. {
	KernelValueRead[b_, k_] /; ! IntegerQ[k] :> KernelValue`Private`atom[m[b][naturalTerm[Expand[k]]]],
	sizeSum[f_] :> With[{summand = specAt[f[v], m]}, KernelValue`Private`atom["sumBelow"[n, Function[{Typed[v, NonNegativeIntegers]}, summand]]]]}], m]

zeros = Function[{Typed[k, NonNegativeIntegers]}, "integerOfNatural"[0]]
holds = "equalityReflexivity"["true"]
fails = "equalityReflexivity"["false"]
reads[t_, m_] := Union @ Cases[{t}, m[b_][k_] :> {b, k}, Infinity]
(* a == z from the proofs of a == b, b == c, ..., y == z *)
transitive[steps_List] := Fold["equalityTransitivity"[#2, #1] &, Last[steps], Reverse[Most[steps]]]

(* kernel l of the program: "kernel1"[n] its statement at size n, "step1"[v] the memory turn v of its loop over the size leaves *)
kernelName[l_] := "kernel" <> ToString[l]
stepName[l_] := "step" <> ToString[l]
elementName[l_, j_] := "kernel" <> ToString[l] <> "element" <> ToString[j]
kernelDefinitions[l_, statement_] := With[{name = kernelName[l], p = statement /. size -> n}, Prepend[
	Replace[statement, {"kstmLoop"[r_, size, body_] :> With[{zz = zeros, step = stepName[l]}, {TypeTheoryDefinition[step, Typed[
		Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> Integers]}, "kstmRun"[body][acc]["envUpdate"[zz, r, "integerOfNatural"[v]]]],
		NonNegativeIntegers -> (NonNegativeIntegers -> NonNegativeIntegers -> Integers) -> NonNegativeIntegers -> NonNegativeIntegers -> Integers]]}], _ :> {}}],
	TypeTheoryDefinition[name, Typed[Function[{Typed[n, NonNegativeIntegers]}, p], NonNegativeIntegers -> "kstm"]]]]

(* t with every read of the memory from replaced by to[b, k], {term, proof of the equality} each, as a list of steps *)
exchange[t_, from_, to_] := FoldPairList[Function[{term, read}, With[{new = to @@ read}, With[{hole = term /. from[read[[1]]][read[[2]]] -> z},
	{{term /. from[read[[1]]][read[[2]]] -> new[[1]], "equalityCongruence"[Function[{Typed[z, Integers]}, hole], new[[2]]]}, term /. from[read[[1]]][read[[2]]] -> new[[1]]}]]], t, reads[t, from]]

(* the size axis is the loop r over body: {value, proof} for element i w + j of buffer o, for every i below the size, the value
   being the one the kernel's graph gives, in the memory m the kernel starts with *)
loopProof[env_, l_, o_, "kstmLoop"[r_, size, body_], j_] := Module[{at, stored, memories, columns, w, turn, element, apart, elsewhere, swaps, written},
	at[t_] := addressTerm[#[[1]], #[[3]]] & /@ storesOf[body, <|r -> t|>];
	stored[t_] := valueAt[#[[2]], #[[3]], acc] & /@ storesOf[body, <|r -> t|>];
	(* the memory before each store of turn t, and after the last *)
	memories[t_] := FoldList["memoryUpdate"[#1, o, #2[[1]], #2[[2]]] &, acc, Transpose[{at[t], stored[t]}]];
	{w, columns} = columnsOf[at[i]];
	turn = First @ FirstPosition[columns, j]; element = naturalTerm[w i + j];
	(* turn v is not turn i: each store of it is to another row *)
	apart[k_] := If[w === 1, "notEqualSymmetry"[v, i, hv], "rowApart"[i, v, w, j, k, holds, holds, hv]];
	elsewhere = transitive[Append[
		Table["memoryUpdateElement"[memories[v][[k]], o, at[v][[k]], stored[v][[k]], o, element, apart[columns[[k]]]], {k, Length[columns], 1, -1}],
		"equalityReflexivity"[acc[o][element]]]];
	(* turn i: the stores after the element's are to other columns; its value's reads are of other buffers, unchanged since m *)
	If[MemberQ[reads[stored[i][[turn]], acc][[All, 1]], o], Throw[Failure["Reads", <|"Message" -> "The kernel reads the buffer it writes."|>], sizes]];
	swaps = exchange[stored[i][[turn]], acc, {m[#1][#2], same[#1, #2, "equalFalse"[#1, o, fails]]} &];
	written = transitive[Join[
		Table["memoryUpdateElement"[memories[i][[k]], o, at[i][[k]], stored[i][[k]], o, element, "columnApart"[i, w, j, columns[[k]], fails]], {k, Length[columns], turn + 1, -1}],
		{"memoryUpdateSame"[memories[i][[turn]], o, element, stored[i][[turn]]]}, swaps[[All, 2]]]];
	With[{e = env, oo = o, el = element, ss = stored[i][[turn]] /. acc -> m, bb = body, rr = r, zz = zeros, hh = holds, elsewhereTerm = elsewhere, writtenTerm = written, name = kernelName[l], step = stepName[l]},
		With[{
				inputs = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> Integers], Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers], Typed[hc, Not[c == oo]]},
					"kstmFrame"[oo, c, k, bb, hc, hh, acc, "envUpdate"[zz, rr, "integerOfNatural"[v]]]],
				writes = Function[{Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> Integers],
						Typed[same, ForAll[{Typed[c, NonNegativeIntegers], Typed[k, NonNegativeIntegers]}, Implies[Not[c == oo], acc[c][k] == m[c][k]]]]}, writtenTerm],
				others = Function[{Typed[v, NonNegativeIntegers], Typed[acc, NonNegativeIntegers -> NonNegativeIntegers -> Integers], Typed[hv, Not[v == i]]}, elsewhereTerm]},
			{ss, TypeTheoryProof[
				ForAll[{Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Integers], Typed[n, NonNegativeIntegers], Typed[i, NonNegativeIntegers]},
					Implies[i < n, "kstmRun"[name[n]][m][zz][oo][el] == ss]],
				e, {"Introduce"[m, n, i, below], "Exact"["runBelowElement"[n, step, m, oo, el, ss, i, inputs, writes, others, below]]}]}]]
]

(* the width w of the rows i w + 0, ..., i w + w - 1 that one turn's stores fill, with their columns in order *)
columnsOf[at_] := With[{w = Length[at]}, With[{columns = polynomial[#] - w i & /@ at},
	If[Sort[columns] =!= Range[0, w - 1] || at =!= (naturalTerm[w i + #] & /@ columns),
		Throw[Failure["Address", <|"Message" -> "One turn's stores are to `Elements`, not to a row.", "Elements" -> at|>], sizes]];
	{w, columns}]]

(* the program, every kernel a loop over the size: element i w + j of the last kernel's output.  kernels is {{output, w, <|j -> value|>}, ...},
   each kernel's values in the memory m it starts with; the last kernel's value, its reads traced back through the kernels before *)
programProof[env_, kernels_, j_, spec_] := Module[{count = Length[kernels], memory, value, steps, traced, s, tactics},
	memory[0] = m; memory[l_] := memory[l] = With[{name = kernelName[l], before = memory[l - 1], zz = zeros}, "kstmRun"[name[n]][before][zz]];
	value = kernels[[count, 3]][j] /. m -> memory[count - 1];
	steps = {With[{name = elementName[count, j], before = memory[count - 1]}, name[before, n, i, below]]};
	Do[
		traced = exchange[value, memory[l], Function[{b, k}, If[b === kernels[[l, 1]],
			With[{column = polynomial[k] - kernels[[l, 2]] i}, If[! KeyExistsQ[kernels[[l, 3]], column],
				Throw[Failure["Row", <|"Message" -> "A kernel reads element `Element` of an earlier one's output, not of its own row.", "Element" -> k|>], sizes]];
				{kernels[[l, 3]][column] /. m -> memory[l - 1], elementName[l, column][memory[l - 1], n, i, below]}],
			{memory[l - 1][b][k], "kstmFrame"[kernels[[l, 1]], b, k, kernelName[l][n], "equalFalse"[b, kernels[[l, 1]], fails], holds, memory[l - 1], zeros]}]]];
		If[traced =!= {}, value = traced[[-1, 1]]]; steps = Join[steps, traced[[All, 2]]],
		{l, count - 1, 1, -1}];
	s = specAt[spec, m];
	tactics = If[value === s, {}, Prepend[KernelValue`Private`equationTactics[value, s, m], "Have"[agrees, value == s]]];
	With[{e = env, oo = kernels[[count, 1]], el = naturalTerm[kernels[[count, 2]] i + j], ss = s, zz = zeros,
			tt = Join[{"Introduce"[m, n, i, below]}, tactics, {"Exact"[transitive[Append[steps, If[value === s, "equalityReflexivity"[s], agrees]]]]}]},
		TypeTheoryProof[
			ForAll[{Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Integers], Typed[n, NonNegativeIntegers], Typed[i, NonNegativeIntegers]},
				Implies[i < n, "kstmRun"["program"[n]][m][zz][oo][el] == ss]], e, tt]]
]

(* the tactics that rewrite an address c + a, as a kernel adds a numbered row to a symbolic column, to its form v w + j *)
addressTactics[t_, m_] := Join @@ MapIndexed[With[{a = #1, b = naturalTerm[polynomial[#1]], h = Symbol["KernelValueSizes`Private`h" <> ToString[First[#2]]]},
	Replace[a, {
		"naturalPlus"[0, y_] /; y === b :> {"Have"[h, a == b], "Exact"["naturalAdditionZeroLeft"[y]], "Rewrite"[h]},
		"naturalPlus"[c_Integer, y_] /; "naturalPlus"[y, c] === b :> {"Have"[h, a == b], "Exact"["naturalAdditionCommutes"[c, y]], "Rewrite"[h]},
		_ :> Throw[Failure["Address", <|"Message" -> "The address `Address` has no proof of its form `Form`.", "Address" -> a, "Form" -> b|>], sizes]}]] &,
	Select[Union[reads[t, m][[All, 2]]], # =!= naturalTerm[polynomial[#]] &]]

(* the size axis is a sum: element j of an output of numbered extents *)
sumProof[env_, o_, statement_, j_, spec_] := Module[{stores = storesOf[statement, <||>], at, x, s, tactics},
	at = Position[addressTerm[#[[1]], #[[3]]] & /@ stores, j, {1}];
	If[Length[at] =!= 1, Throw[Failure["Element", <|"Message" -> "Element `Column` is stored `Times` times.", "Column" -> j, "Times" -> Length[at]|>], sizes]];
	x = valueAt[#[[2]], #[[3]], m] & @ stores[[at[[1, 1]]]]; s = specAt[spec, m];
	tactics = If[x === s, {"Reflexivity"}, Replace[{x, s}, {
		{"sumBelow"[n, HoldPattern[Function[_, a_]]], "sumBelow"[n, HoldPattern[Function[_, b_]]]} :>
			Join[{"Change"[x == s], "Apply"["sumBelowCongruence"], "Introduce"[v], "Change"[a == b]}, addressTactics[a, m],
				If[(a /. m[c_][k_] :> m[c][naturalTerm[polynomial[k]]]) === b, {}, {"Ring"}]],
		_ :> {"Change"[x == s], "Ring"}}]];
	With[{e = env, oo = o, jj = j, ss = s, zz = zeros, tt = Prepend[tactics, "Introduce"[m, n]]},
		TypeTheoryProof[
			ForAll[{Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Integers], Typed[n, NonNegativeIntegers]}, "kstmRun"["program"[n]][m][zz][oo][jj] == ss], e, tt]]
]

(* === cases === *)

(* "Element"[read, index] is the program's value at an output index, sizeSum[f] being f[0] + ... + f[n - 1] *)
$KernelValueSizeCases = {
	<|"Name" -> "scale and shift", "Program" -> (2 # + 1 &), "Shapes" -> {{size, 4}}, "Output" -> {size, 4}, "Element" -> (2 #1[1][#2] + 1 &)|>,
	<|"Name" -> "row sums", "Program" -> (Total[#, {2}] &), "Shapes" -> {{size, 4}}, "Output" -> {size}, "Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}], {k, 0, 3}]]|>,
	<|"Name" -> "matrix product", "Program" -> Dot, "Shapes" -> {{size, 4}, {4, 3}}, "Output" -> {size, 3},
		"Element" -> Function[{read, at}, Sum[read[1][{at[[1]], k}] read[2][{k, at[[2]]}], {k, 0, 3}]]|>,
	<|"Name" -> "relu", "Program" -> TReLU, "Spec" -> (Map[Ramp, #, {2}] &), "Shapes" -> {{size, 4}}, "Output" -> {size, 4}, "Element" -> (Ramp[#1[1][#2]] &)|>,
	<|"Name" -> "two-layer network", "Program" -> (TReLU[#1 . #2] . #3 &), "Spec" -> (Map[Ramp, #1 . #2, {2}] . #3 &), "Shapes" -> {{size, 2}, {2, 3}, {3, 2}}, "Output" -> {size, 2}, "Kernels" -> 3,
		"Element" -> Function[{read, at}, Sum[Ramp[Sum[read[1][{at[[1]], k}] read[2][{k, h}], {k, 0, 1}]] read[3][{h, at[[2]]}], {h, 0, 2}]]|>,
	<|"Name" -> "column sums", "Program" -> (Total[#] &), "Shapes" -> {{size, 4}}, "Output" -> {4}, "Element" -> Function[{read, at}, sizeSum[read[1][{#, at[[1]]}] &]]|>,
	<|"Name" -> "matrix product over the size", "Program" -> Dot, "Shapes" -> {{2, size}, {size, 3}}, "Output" -> {2, 3},
		"Element" -> Function[{read, at}, sizeSum[read[1][{at[[1]], #}] read[2][{#, at[[2]]}] &]]|>
};

$bound = 16;
kvarQ[e_] := IntegerQ[e] && e >= 15 * 2^28

(* the storage of an argument is sized at the bound, whatever the size *)
elementOf[shape_, index_] := Fold[#1 #2[[1]] + #2[[2]] &, 0, Transpose[{shape /. size -> $bound, index}]]
readOf[shapes_] := Function[b, Function[index, KernelValueRead[b, Expand[elementOf[shapes[[b]], index]]]]]

(* the case's formula is the Wolfram Language's value of its program at sizes 1, 2 and 3 *)
formulaQ[case_] := AllTrue[{1, 2, 3}, Function[rows, With[{
		arrays = MapIndexed[Function[{shape, at}, Array[readOf[case["Shapes"]][First[at]][{##} - 1] &, shape /. size -> rows]], case["Shapes"]],
		formula = Array[case["Element"][readOf[case["Shapes"]], {##} - 1] &, case["Output"] /. size -> rows] /. sizeSum[f_] :> Sum[f[k], {k, 0, rows - 1}]},
	Expand[Flatten[{Lookup[case, "Spec", case["Program"]] @@ arrays}]] === Expand[Flatten[{formula}]]]]]

(* the index of element j of an array of the extents dims *)
indexOf[j_, dims_] := Reverse[FoldPairList[{Mod[#1, #2], Quotient[#1, #2]} &, j, Reverse[dims]]]
declared[env_, declarations_] := With[{new = TypeTheoryEnvironment[env, declarations]}, If[Head[new] =!= TypeTheoryEnvironment, Throw[new, sizes]]; new]
finishedQ[p_] := Head[p] === TypeTheoryProof && p["Goals"] === {}

(* the theorem of a kernel that loops over the size, one per column, declared in env: {env, {output, w, <|column -> value|>}} *)
kernelTheorems[env_, l_, o_, statement_] := Module[{w = First @ columnsOf[addressTerm[#[[1]], #[[3]]] & /@ storesOf[statement[[3]], <|statement[[1]] -> i|>]], rows},
	rows = Table[loopProof[env, l, o, statement, j], {j, 0, w - 1}];
	If[! AllTrue[rows[[All, 2]], finishedQ], Throw[Failure["Kernel", <|"Message" -> "Kernel `Kernel` has the open proof `Proof`.", "Kernel" -> l, "Proof" -> SelectFirst[rows[[All, 2]], ! finishedQ[#] &]|>], sizes]];
	{declared[env, MapIndexed[With[{name = elementName[l, First[#2] - 1]}, TypeTheoryTheorem[name, #1]] &, rows[[All, 2]]]], {o, w, AssociationThread[Range[0, w - 1] -> rows[[All, 1]]]}}]

runCase[env_, case_, mutate_ : Identity] := Catch[Module[{t0 = AbsoluteTime[], id, numbers, args, before, result, data, kids, outputs, places, buffer, statements, penv, count = Length[case["Shapes"]],
		formula, last, w, kernels = {}, theorem, proofs, checked, numels, accesses},
	If[! formulaQ[case], Throw[Failure["Formula", <|"Message" -> "The case's formula is not the program's value."|>], sizes]];
	TInit[]; id = TKVarAlloc[1, $bound];
	numbers = ArrayReshape[Range[Times @@ #] - Quotient[Times @@ #, 2], #] & /@ (case["Shapes"] /. size -> $bound);
	args = MapThread[With[{t = TTensorCreate[NumericArray[N[#1], "Real32"]]}, If[MemberQ[#2, size], TSymbolicAxis[t, First @ FirstPosition[#2, size] - 1, id], t]] &, {numbers, case["Shapes"]}];
	TKVarSet[id, 5]; before = TKernelCount[];
	result = TWnf[TMaterialize[TNf[case["Program"] @@ args]]];
	data = Flatten[Normal[TTensorData[result]]] == N[Flatten[{Lookup[case, "Spec", case["Program"]] @@ MapThread[Take[#1, Sequence @@ (#2 /. size -> 5)] &, {numbers, case["Shapes"]}]}]];
	kids = Range[before, TKernelCount[] - 1];
	If[Length[kids] =!= Lookup[case, "Kernels", 1], Throw[Failure["Kernels", <|"Message" -> "The program made the kernels `Kernels`.", "Kernels" -> kids|>], sizes]];
	outputs = TKernelTable[][[kids, 2]];
	places = First[KernelValueCases`Private`storageOf[Replace[TTermExpr[#], "TEN"[tid_Integer] :> tid]]] & /@ args;
	(* the program's buffer an input tensor of a kernel reads *)
	buffer[tid_] := With[{at = KernelValueCases`Private`storageOf[tid]}, Which[
		MemberQ[outputs, tid], count + First @ FirstPosition[outputs, tid],
		MemberQ[kids, at[[2]]], count + First @ FirstPosition[kids, at[[2]]],
		MemberQ[places, at[[1]]], First @ FirstPosition[places, at[[1]]],
		True, Throw[Failure["Buffer", <|"Message" -> "Tensor `Tensor` is no argument and no kernel's output.", "Tensor" -> tid|>], sizes]]];
	statements = MapIndexed[KernelStatement[#1, Association[Prepend[MapIndexed[First[#2] -> buffer[#1] &, TKernelInputs[kids[[First[#2]]]]], 0 -> count + First[#2]]]] &,
		mutate[TTermExpr[TKernelStoreRoot[#]] /. "NUM"[e_?kvarQ] :> "NUM"[size] & /@ kids]];
	Scan[If[FailureQ[#], Throw[#, sizes]] &, statements];
	penv = declared[env, Join @@ MapIndexed[kernelDefinitions[First[#2], #1] &, statements]];
	penv = declared[penv, {With[{p = Fold["kstmThen"[#1, #2] &, Table[kernelName[l][n], {l, Length[kids]}]]}, TypeTheoryDefinition["program", Typed[Function[{Typed[n, NonNegativeIntegers]}, p], NonNegativeIntegers -> "kstm"]]]}];
	formula[j_] := case["Element"][readOf[case["Shapes"]], If[MemberQ[case["Output"], size], Prepend[indexOf[j, Rest[case["Output"]]], i], indexOf[j, case["Output"]]]];
	w = Times @@ DeleteCases[case["Output"], size]; last = Last[statements];
	proofs = Which[
		AllTrue[statements, MatchQ["kstmLoop"[_, size, _]]],
			Do[{penv, theorem} = kernelTheorems[penv, l, count + l, statements[[l]]]; AppendTo[kernels, theorem], {l, Length[kids]}];
			Table[MemoryConstrained[programProof[penv, kernels, j, formula[j]], 2*10^9, $Aborted], {j, 0, w - 1}],
		Length[kids] === 1,
			Table[MemoryConstrained[sumProof[penv, count + 1, last, j, formula[j]], 2*10^9, $Aborted], {j, 0, w - 1}],
		True, Throw[Failure["Schedule", <|"Message" -> "Only kernels that all loop over the size are proved one after another."|>], sizes]];
	numels = Join[AssociationThread[Range[count], Times @@@ (case["Shapes"] /. size -> $bound)], AssociationThread[count + Range[Length[kids]], TKernelTable[][[kids, 6]]]];
	accesses = Union @ Flatten[Reap[KernelValue`Private`ran[Fold["kstmThen"[#1, #2] &, statements] /. size -> $bound, <||>, <||>, m], KernelValue`Private`access][[2]], 1];
	checked = TypeTheoryEnvironment[penv, MapIndexed[TypeTheoryTheorem["element" <> ToString[First[#2]], #1] &, Select[proofs, finishedQ]]];
	<|"Kernels" -> Length[kids], "Elements" -> w, "Proved" -> Count[proofs, _?finishedQ], "InBounds" -> AllTrue[accesses, 0 <= #[[2]] < Lookup[numels, #[[1]], 0] &], "Checked" -> Head[checked] === TypeTheoryEnvironment, "Data" -> data,
		"Axes" -> (StringReplace[KernelValueCases`Private`axesOf[#], ToString[15 * 2^28 + id] -> "n"] & /@ kids),
		"Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Open" -> Select[proofs, ! finishedQ[#] &]|>
], sizes]

named[name_, row_] := If[FailureQ[row], <|"Name" -> name, "Failure" -> row|>, Prepend[row, "Name" -> name]]

(* TTensorViewDebug answers only with THVM_WL_TENSOR_VIEW_DEBUG set *)
KernelValueSizeCases[env_] := (SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"]; Map[named[#Name, runCase[env, #]] &, $KernelValueSizeCases])

$mutants = {
	{"scale and shift", "+ made *", ReplaceAll["UOP"["ADD", a_, b_] :> "UOP"["MUL", a, b]]},
	{"matrix product", "the first load one element on", MapAt[KernelValueCases`Private`nextElement, 1]},
	{"relu", "the comparison turned round", ReplaceAll["UOP"["CMPLT", a_, b_] :> "UOP"["CMPLT", b, a]]},
	{"two-layer network", "the first kernel's * made +", MapAt[ReplaceAll["UOP"["MUL", a_, b_] :> "UOP"["ADD", a, b]], 1]},
	{"column sums", "the load one element on", MapAt[KernelValueCases`Private`nextElement, 1]},
	{"column sums", "the sum over the size's upper bound", ReplaceAll["NUM"[size] -> "NUM"[$bound]]}
};

(* what a proof stopped at: its open goals, or the tactic that failed *)
stoppedAt[p_] := Which[Head[p] === TypeTheoryProof, "open goals", FailureQ[p], First[p], True, p]
(* a case that did not reach its proofs refuses nothing, nor does a term the type theory cannot read *)
KernelValueSizeMutants[env_] := (SetEnvironment["THVM_WL_TENSOR_VIEW_DEBUG" -> "1"];
	Map[Function[mutant, With[{row = named[mutant[[1]] <> ", " <> mutant[[2]], runCase[env, SelectFirst[$KernelValueSizeCases, #Name === mutant[[1]] &], mutant[[3]]]]},
		Append[row, "Refused" -> ! KeyExistsQ[row, "Failure"] && row["Open"] =!= {} && ! MemberQ[stoppedAt /@ row["Open"], "ElaborationFailed" | $Aborted]]]], $mutants])

End[]
EndPackage[]
