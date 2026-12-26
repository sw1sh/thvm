(* KernelValue.wl - what a program of thvm kernels leaves in memory, in TypeTheory, and
   the proof that it is the Wolfram Language's value of the tensor program.

   "kval" is an inductive type of a kernel's values: a constant, a load from buffer b
   at a uop address, +, *, a function applied to a value, a select on an index
   condition (IWHERE, the form a padded load takes) or on a value (a relu), the
   comparison of two values, and the sum or the maximum of a value over a RANGE
   variable.  "kvalValue"[m, e][g] is the exact value of e, a "kernelValue": "finite"[x]
   for a rational number x, "minusInfinity", or "undefined" for what is neither (plus
   infinity and NaN), which every operation passes on except a select that does not
   take it.  m[b][k] is element k of buffer b and g gives each RANGE variable's value: a
   load reads m at its address's value, a sum is "valueSumBelow" and a maximum
   "valueMaximumBelow", which starts at minus infinity, over the environments
   "envUpdate"[g, r, v], v running below the variable's extent.  An f32 constant is the
   fraction its bits hold, or minus infinity.  RECIP applies the rationals' own inverse
   (0 for the inverse of 0); EXP2, LOG2 and SQRT apply functions that are variables of
   the theorem, which so holds whatever they compute.  Of minus infinity EXP2 and RECIP
   are 0, LOG2 and SQRT undefined.

   "kstm" is an inductive type of statements: a store of a value to buffer b at an
   address, a loop of a RANGE variable r < n over a statement, and one statement
   after another.  "kstmRun"[s][m][g] is the memory s leaves when it starts with m:
   a store changes one element, a loop runs its body for v = 0, ..., n - 1, each run
   on the memory the last one left.  A kernel is a store under its loops, a schedule
   its kernels one after another.  An address is a natural number: a negative one is
   element 0, and KernelValueProve checks in the Wolfram Language that every access
   is in bounds.

   KernelValueTerm translates a kernel's STORE, as TTermExpr[TKernelStoreRoot[kid]]
   gives it, into an address (a uop term) and a value (a kval term).  OPT, a
   scheduling mark, is its operand; INVALID, what a padded load gives outside its
   array, is 0, as the CPU walker evaluates it (src/backend/cpu/uop_walk.c).  A REDUCE folds over the RANGEs in its slots, both
   halves of a split axis among them (uop_reduce_ranges in src/uop/reduce.c); one
   without a RANGE there is refused.  The kernel's loop variables are the RANGEs no
   REDUCE folds.

   KernelValueProve proves, for each element k of the program's output,

     ForAll[{f, m}, "kstmRun"["program"[f]]["finiteMemory"[m]][zeros][output][k] == "finite"[spec[[k + 1]]]]

   for every memory m of rational numbers and all functions f the program applies: the
   output is a number, and that number.  The proof goes by "Change" to the form
   the left side computes to (the loops run, the sums unrolled, every address a
   literal), then "Ring", which takes a maximum, a select or a function's value as an
   atom: before it, "Have" and "Rewrite" bring the polynomials inside each to the spec's
   form, and a maximum's terms, a maximum of maxima among them (an unrolled MAX REDUCE),
   into the spec's order.  An element no kernel wrote would be m[output][k], which no
   spec entry is, so the theorem covers the whole output.
   The spec is the Wolfram Language's value of the tensor program on symbolic arrays,
   in the reads m[b][k], constants and the Ramp, Max, Exp, Log, square roots and inverses
   of such.  A constant that is no integer stands for the f32 nearest it, as the kernel
   holds it, and Exp[x] for exp2 of x times the f32 nearest Log2[E], as thvm lowers it.
   The rounding of f32 arithmetic is not modeled here (docs/research/rounding.md
   bounds it for sums).

   Usage, with TypeTheory and UOpCertificate.wl loaded:

     KernelValueProve[KernelValueEnvironment[], {{store, buffers}, ...}, output, spec, numels] *)

BeginPackage["KernelValue`", {"WolframInstitute`TypeTheory`", "UOpCertificate`"}]

KernelValueDeclarations::usage = "KernelValueDeclarations is the list of TypeTheory declarations of the kval and kstm types and their meanings."
KernelValueEnvironment::usage = "KernelValueEnvironment[] is the rationals' environment with UOpDeclarations and KernelValueDeclarations."
KernelValueTerm::usage = "KernelValueTerm[store] is <|\"Address\" -> uop, \"Value\" -> kval, \"Loops\" -> {{axis, extent}, ...}, \"Output\" -> dims|> for a kernel's STORE expression, or a Failure naming the node it cannot translate."
KernelStatement::usage = "KernelStatement[store, buffers] is the kstm of a kernel: its STORE under its loops, the kernel's buffer s (0 the output, s + 1 its input slot s) being the program's buffer buffers[s]; or the Failure of KernelValueTerm."
KernelValueRead::usage = "KernelValueRead[b, k] is a symbolic read of element k of the program's buffer b, the entries of a spec's symbolic arrays."
KernelValueFloat::usage = "KernelValueFloat[x] is the f32 nearest x, in a spec: a constant that the Wolfram Language does not combine with others."
KernelValueProve::usage = "KernelValueProve[env, {{store, buffers}, ...}, output, spec, numels] proves, for every element k of the buffer output, that the kernels run in order leave spec[[k + 1]] there, a sum of products of KernelValueRead[b, j], constants, and Ramp, Max, Exp, Log, square roots and inverses of such; numels gives each buffer's element count."

Begin["`Private`"]

(* a kernel's values: a number, minus infinity, or a value no theorem says anything of (plus infinity, a NaN), which every
   operation but a select passes on.  Each operation gives a number where its operands are numbers, so that a value computes to
   "finite"[x] with one rational x *)
KernelValueDeclarations = ReleaseHold[Hold[{
	TypeTheoryInductiveType["kernelValue", TypeUniverse[1], {"finite" -> ForAll[{Typed[x, Q]}, "kernelValue"], "minusInfinity" -> "kernelValue", "undefined" -> "kernelValue"}],
	TypeTheoryTheorem["finiteCongruence", ForAll[{Typed[x, Q], Typed[y, Q]}, Implies[x == y, "finite"[x] == "finite"[y]]],
		Function[{Typed[x, Q], Typed[y, Q], Typed[h, x == y]}, "equalityCongruence"[Function[{Typed[z, Q]}, "finite"[z]], h]]],
	TypeTheoryDefinition["valueAdd", Typed[
		Function[{Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalAddition"[a, b]]], "minusInfinity", "undefined", y]],
			cases[Function[{Typed[b, Q]}, "minusInfinity"], "minusInfinity", "undefined", y], "undefined", x]],
		V -> V -> V]],
	(* minus infinity times a positive number is itself *)
	TypeTheoryDefinition["valueMultiply", Typed[
		Function[{Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalMultiplication"[a, b]]], choose["undefined", "minusInfinity", "rationalLessQ"[zero, a]], "undefined", y]],
			cases[Function[{Typed[b, Q]}, choose["undefined", "minusInfinity", "rationalLessQ"[zero, b]]], "undefined", "undefined", y], "undefined", x]],
		V -> V -> V]],
	TypeTheoryDefinition["valueMaximum", Typed[
		Function[{Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalMaximum"[a, b]]], "finite"[a], "undefined", y]], y, "undefined", x]],
		V -> V -> V]],
	TypeTheoryDefinition["valueLess", Typed[
		Function[{Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalLessValue"[a, b]]], "finite"[zero], "undefined", y]],
			cases[Function[{Typed[b, Q]}, "finite"[one]], "finite"[zero], "undefined", y], "undefined", x]],
		V -> V -> V]],
	(* x where the index condition c is not 0, else y, and the same for a value c *)
	TypeTheoryDefinition["valueWhere", Typed[
		Function[{Typed[c, Integers], Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalWhere"[c, a, b]]], choose[x, "minusInfinity", indexZero[c]], choose[x, "undefined", indexZero[c]], y]],
			choose["minusInfinity", y, indexZero[c]], choose["undefined", y, indexZero[c]], x]],
		Integers -> V -> V -> V]],
	TypeTheoryDefinition["valueSelect", Typed[
		Function[{Typed[c, V], Typed[x, V], Typed[y, V]}, cases[
			Function[{Typed[q, Q]}, cases[
				Function[{Typed[a, Q]}, cases[Function[{Typed[b, Q]}, "finite"["rationalSelect"[q, a, b]]], choose[x, "minusInfinity", numberZero[q]], choose[x, "undefined", numberZero[q]], y]],
				choose["minusInfinity", y, numberZero[q]], choose["undefined", y, numberZero[q]], x]], x, "undefined", c]],
		V -> V -> V -> V]],
	(* f of a number, its limit at minus infinity *)
	TypeTheoryDefinition["valueApply", Typed[
		Function[{Typed[f, Q -> Q], Typed[limit, V], Typed[x, V]}, cases[Function[{Typed[a, Q]}, "finite"[f[a]]], limit, "undefined", x]],
		(Q -> Q) -> V -> V -> V]],
	(* f[0] + ... + f[n - 1], and the maximum of these, minus infinity where n is 0, taken left to right as a kernel does *)
	TypeTheoryDefinition["valueSumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> V]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, V], "finite"[zero], Function[{Typed[j, N0], Typed[acc, V]}, "valueAdd"[acc, f[j]]], n]],
		N0 -> (N0 -> V) -> V]],
	TypeTheoryDefinition["valueMaximumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> V]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, V], "minusInfinity", Function[{Typed[j, N0], Typed[acc, V]}, "valueMaximum"[acc, f[j]]], n]],
		N0 -> (N0 -> V) -> V]],
	(* a memory of numbers, the one a program starts with *)
	TypeTheoryDefinition["finiteMemory", Typed[
		Function[{Typed[memory, N0 -> N0 -> Q]}, Function[{Typed[b, N0], Typed[k, N0]}, "finite"[memory[b][k]]]], (N0 -> N0 -> Q) -> N0 -> N0 -> V]],
	TypeTheoryInductiveType["kval", TypeUniverse[1], {
		"kvalConstant" -> ForAll[{Typed[c, V]}, "kval"],
		"kvalLoad" -> ForAll[{Typed[b, N0], Typed[i, "uop"]}, "kval"],
		"kvalAdd" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalMultiply" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalWhere" -> ForAll[{Typed[c, "uop"], Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalReduce" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"]}, "kval"],
		"kvalLess" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalSelect" -> ForAll[{Typed[c, "kval"], Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalReduceMaximum" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"]}, "kval"],
		"kvalApply" -> ForAll[{Typed[f, Q -> Q], Typed[limit, V], Typed[a, "kval"]}, "kval"]
	}],
	(* g with variable r set to x *)
	TypeTheoryDefinition["envUpdate", Typed[
		Function[{Typed[env, N0 -> Integers], Typed[r, N0], Typed[x, Integers]},
			Function[{Typed[k, N0]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], env[k], x, "equal"[k, r]]]],
		(N0 -> Integers) -> N0 -> Integers -> N0 -> Integers]],
	(* f[0] + f[1] + ... + f[n - 1], added left to right *)
	TypeTheoryDefinition["sumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> Q]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, Q], "rationalOfInteger"["integerOfNatural"[0]],
				Function[{Typed[j, N0], Typed[acc, Q]}, "rationalAddition"[acc, f[j]]], n]],
		N0 -> (N0 -> Q) -> Q]],
	(* the maximum of f[0], f[1], ..., f[n - 1], taken left to right; 0 where n is *)
	TypeTheoryDefinition["maximumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> Q]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, Q], "rationalOfInteger"["integerOfNatural"[0]],
				Function[{Typed[j, N0], Typed[acc, Q]},
					InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], "rationalMaximum"[acc, f[j]], f[j], "equal"[j, 0]]], n]],
		N0 -> (N0 -> Q) -> Q]],
	TypeTheoryDefinition["kvalValue", Typed[
		Function[{Typed[memory, N0 -> N0 -> V], Typed[e, "kval"]},
			InductiveRecursor["kval"][
				Function[{Typed[u, "kval"]}, (N0 -> Integers) -> V],
				Function[{Typed[c, V]}, Function[{Typed[env, N0 -> Integers]}, c]],
				Function[{Typed[b, N0], Typed[i, "uop"]},
					Function[{Typed[env, N0 -> Integers]}, memory[b]["integerNormalPair"["uopValue"[env, i]][[1]]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> V], Typed[rb, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueAdd"[ra[env], rb[env]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> V], Typed[rb, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueMultiply"[ra[env], rb[env]]]],
				Function[{Typed[c, "uop"], Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> V], Typed[rb, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueWhere"["uopValue"[env, c], ra[env], rb[env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"], Typed[ra, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueSumBelow"[n, Function[{Typed[v, N0]}, ra["envUpdate"[env, r, "integerOfNatural"[v]]]]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> V], Typed[rb, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueLess"[ra[env], rb[env]]]],
				Function[{Typed[c, "kval"], Typed[a, "kval"], Typed[b, "kval"], Typed[rc, (N0 -> Integers) -> V],
						Typed[ra, (N0 -> Integers) -> V], Typed[rb, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueSelect"[rc[env], ra[env], rb[env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"], Typed[ra, (N0 -> Integers) -> V]},
					Function[{Typed[env, N0 -> Integers]}, "valueMaximumBelow"[n, Function[{Typed[v, N0]}, ra["envUpdate"[env, r, "integerOfNatural"[v]]]]]]],
				Function[{Typed[f, Q -> Q], Typed[limit, V], Typed[a, "kval"], Typed[ra, (N0 -> Integers) -> V]}, Function[{Typed[env, N0 -> Integers]}, "valueApply"[f, limit, ra[env]]]],
				e
			]],
		(N0 -> N0 -> V) -> "kval" -> (N0 -> Integers) -> V]],
	TypeTheoryInductiveType["kstm", TypeUniverse[1], {
		"kstmStore" -> ForAll[{Typed[b, N0], Typed[i, "uop"], Typed[x, "kval"]}, "kstm"],
		"kstmLoop" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[s, "kstm"]}, "kstm"],
		"kstmThen" -> ForAll[{Typed[s, "kstm"], Typed[t, "kstm"]}, "kstm"]
	}],
	(* memory with element k of buffer b set to x *)
	TypeTheoryDefinition["memoryUpdate", Typed[
		Function[{Typed[memory, N0 -> N0 -> V], Typed[b, N0], Typed[k, N0], Typed[x, V]},
			Function[{Typed[c, N0], Typed[j, N0]},
				InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, V], memory[c][j],
					InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, V], memory[c][j], x, "equal"[j, k]], "equal"[c, b]]]],
		(N0 -> N0 -> V) -> N0 -> N0 -> V -> N0 -> N0 -> V]],
	(* step[n - 1] after ... after step[0] *)
	TypeTheoryDefinition["runBelow", Typed[
		Function[{Typed[n, N0], Typed[step, N0 -> (N0 -> N0 -> V) -> N0 -> N0 -> V], Typed[memory, N0 -> N0 -> V]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, N0 -> N0 -> V], memory,
				Function[{Typed[j, N0], Typed[acc, N0 -> N0 -> V]}, step[j][acc]], n]],
		N0 -> (N0 -> (N0 -> N0 -> V) -> N0 -> N0 -> V) -> (N0 -> N0 -> V) -> N0 -> N0 -> V]],
	TypeTheoryDefinition["kstmRun", Typed[
		Function[{Typed[s, "kstm"]},
			InductiveRecursor["kstm"][
				Function[{Typed[u, "kstm"]}, (N0 -> N0 -> V) -> (N0 -> Integers) -> N0 -> N0 -> V],
				Function[{Typed[b, N0], Typed[i, "uop"], Typed[x, "kval"]},
					Function[{Typed[memory, N0 -> N0 -> V], Typed[env, N0 -> Integers]},
						"memoryUpdate"[memory, b, "integerNormalPair"["uopValue"[env, i]][[1]], "kvalValue"[memory, x][env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kstm"], Typed[ra, (N0 -> N0 -> V) -> (N0 -> Integers) -> N0 -> N0 -> V]},
					Function[{Typed[memory, N0 -> N0 -> V], Typed[env, N0 -> Integers]},
						"runBelow"[n, Function[{Typed[v, N0], Typed[acc, N0 -> N0 -> V]}, ra[acc]["envUpdate"[env, r, "integerOfNatural"[v]]]], memory]]],
				Function[{Typed[a, "kstm"], Typed[b, "kstm"], Typed[ra, (N0 -> N0 -> V) -> (N0 -> Integers) -> N0 -> N0 -> V],
						Typed[rb, (N0 -> N0 -> V) -> (N0 -> Integers) -> N0 -> N0 -> V]},
					Function[{Typed[memory, N0 -> N0 -> V], Typed[env, N0 -> Integers]}, rb[ra[memory][env]][env]]],
				s
			]],
		"kstm" -> (N0 -> N0 -> V) -> (N0 -> Integers) -> N0 -> N0 -> V]]
}] //. {indexZero[c_] :> "integerEqual"[c, "integerOfNatural"[0]], numberZero[q_] :> "rationalEqual"[q, zero], cases[f_, i_, u_, x_] :> InductiveRecursor["kernelValue"][Function[{Typed[s, V]}, V], f, i, u, x], choose[f_, t_, b_] :> InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, V], f, t, b]} /.
	{zero -> "rationalOfInteger"["integerOfNatural"[0]], one -> "rationalOfInteger"["integerOfNatural"[1]]} /. {N0 -> NonNegativeIntegers, Q -> Rationals, V -> "kernelValue"}]

(* a declaration made from the environment before it: a theorem by tactics *)
SetAttributes[lemma, HoldAll]
lemma[name_, statement_, tactics_] := Function[before, With[{given = before}, {TypeTheoryTheorem[name, TypeTheoryProof[statement, given, tactics]]}]]

(* the operations of values on the rationals.  A maximum is read off the Boolean of x <= y.  It is associative, since the
   order and its negation are transitive, and commutative, since the order is total and antisymmetric *)
$valueDeclarations = ReleaseHold[Hold[{
	{
		(* x < y as 1 or 0 *)
		TypeTheoryDefinition["rationalLessValue", Typed[
			Function[{Typed[x, Q], Typed[y, Q]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], zero, one, "rationalLessQ"[x, y]]], Q -> Q -> Q]],
		(* x where c is not 0, else y, c a value or an index condition *)
		TypeTheoryDefinition["rationalSelect", Typed[
			Function[{Typed[c, Q], Typed[x, Q], Typed[y, Q]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], x, y, "rationalEqual"[c, zero]]], Q -> Q -> Q -> Q]],
		TypeTheoryDefinition["rationalWhere", Typed[
			Function[{Typed[c, Integers], Typed[x, Q], Typed[y, Q]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], x, y, "integerEqual"[c, "integerOfNatural"[0]]]],
			Integers -> Q -> Q -> Q]],
		TypeTheoryDefinition["rationalMaximum", Typed[
			Function[{Typed[x, Q], Typed[y, Q]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], x, y, "rationalLessEqualQ"[x, y]]], Q -> Q -> Q]],
		TypeTheoryTheorem["rationalLessEqualQIncomplete",
			ForAll[{Typed[x, Q], Typed[y, Q]}, Implies[Not[x <= y], "rationalLessEqualQ"[x, y] == "false"]],
			Function[{Typed[x, Q], Typed[y, Q], Typed[h, Not[x <= y]]},
				InductiveRecursor[Booleans][
					Function[{Typed[b, Booleans]}, Implies["rationalLessEqualQ"[x, y] == b, "rationalLessEqualQ"[x, y] == "false"]],
					Function[{Typed[e, "rationalLessEqualQ"[x, y] == "false"]}, e],
					Function[{Typed[e, "rationalLessEqualQ"[x, y] == "true"]}, "falseElimination"[h["rationalLessEqualQTrue"[x, y, e]]]],
					"rationalLessEqualQ"[x, y]
				]["equalityReflexivity"["rationalLessEqualQ"[x, y]]]]]
	} &,
	lemma["rationalLessEqualQTransitive",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[z, Q]},
			Implies["rationalLessEqualQ"[x, y] == "true", Implies["rationalLessEqualQ"[y, z] == "true", "rationalLessEqualQ"[x, z] == "true"]]],
		{"Introduce"[x, y, z, h1, h2], "Exact"["rationalNonNegativeQComplete"["rationalSubtraction"[z, x], "rationalDifferenceOfLessEqual"[x, z,
			"rationalLessEqualTransitivity"[x, y, z, "rationalLessEqualQTrue"[x, y, h1], "rationalLessEqualQTrue"[y, z, h2]]]]]}],
	lemma["rationalLessEqualQTransitiveNot",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[z, Q]},
			Implies["rationalLessEqualQ"[x, y] == "false", Implies["rationalLessEqualQ"[y, z] == "false", "rationalLessEqualQ"[x, z] == "false"]]],
		{"Introduce"[x, y, z, h1, h2], "Apply"["rationalLessEqualQIncomplete"], "Introduce"[l], "Cases"["rationalLessEqualTotality"[y, z]],
			"Introduce"[w], "Exact"["rationalLessEqualQFalse"[y, z, h2][w]],
			"Introduce"[w], "Exact"["rationalLessEqualQFalse"[x, y, h1]["rationalLessEqualTransitivity"[x, z, y, l, w]]]}],
	lemma["rationalMaximumFirst",
		ForAll[{Typed[x, Q], Typed[y, Q]}, Implies["rationalLessEqualQ"[x, y] == "false", "rationalMaximum"[x, y] == x]],
		{"Introduce"[x, y, h], "Exact"["equalityCongruence"[Function[{Typed[b, Booleans]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], x, y, b]], h]]}],
	lemma["rationalMaximumSecond",
		ForAll[{Typed[x, Q], Typed[y, Q]}, Implies["rationalLessEqualQ"[x, y] == "true", "rationalMaximum"[x, y] == y]],
		{"Introduce"[x, y, h], "Exact"["equalityCongruence"[Function[{Typed[b, Booleans]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Q], x, y, b]], h]]}],
	lemma["rationalMaximumCases",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[z, Q], Typed[b, Booleans], Typed[c, Booleans]},
			Implies["rationalLessEqualQ"[x, y] == b, Implies["rationalLessEqualQ"[y, z] == c, "rationalMaximum"[x, "rationalMaximum"[y, z]] == "rationalMaximum"["rationalMaximum"[x, y], z]]]],
		{"Introduce"[x, y, z, b, c], "Cases"[b],
			"Cases"[c],
				"Introduce"[h1, h2], "Have"[e1, "rationalMaximum"[y, z] == y], "Exact"["rationalMaximumFirst"[y, z, h2]], "Have"[e2, "rationalMaximum"[x, y] == x], "Exact"["rationalMaximumFirst"[x, y, h1]],
					"Have"[e3, "rationalMaximum"[x, z] == x], "Exact"["rationalMaximumFirst"[x, z, "rationalLessEqualQTransitiveNot"[x, y, z, h1, h2]]], "RewriteRepeated"[e1, e2, e3],
				"Introduce"[h1, h2], "Have"[e1, "rationalMaximum"[y, z] == z], "Exact"["rationalMaximumSecond"[y, z, h2]], "Have"[e2, "rationalMaximum"[x, y] == x], "Exact"["rationalMaximumFirst"[x, y, h1]], "RewriteRepeated"[e1, e2],
			"Cases"[c],
				"Introduce"[h1, h2], "Have"[e1, "rationalMaximum"[y, z] == y], "Exact"["rationalMaximumFirst"[y, z, h2]], "Have"[e2, "rationalMaximum"[x, y] == y], "Exact"["rationalMaximumSecond"[x, y, h1]], "RewriteRepeated"[e1, e2],
				"Introduce"[h1, h2], "Have"[e1, "rationalMaximum"[y, z] == z], "Exact"["rationalMaximumSecond"[y, z, h2]], "Have"[e2, "rationalMaximum"[x, y] == y], "Exact"["rationalMaximumSecond"[x, y, h1]],
					"Have"[e3, "rationalMaximum"[x, z] == z], "Exact"["rationalMaximumSecond"[x, z, "rationalLessEqualQTransitive"[x, y, z, h1, h2]]], "RewriteRepeated"[e1, e2, e3]}],
	lemma["rationalMaximumAssociativity",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[z, Q]}, "rationalMaximum"[x, "rationalMaximum"[y, z]] == "rationalMaximum"["rationalMaximum"[x, y], z]],
		{"Introduce"[x, y, z], "Exact"["rationalMaximumCases"[x, y, z, "rationalLessEqualQ"[x, y], "rationalLessEqualQ"[y, z],
			"equalityReflexivity"["rationalLessEqualQ"[x, y]], "equalityReflexivity"["rationalLessEqualQ"[y, z]]]]}],
	lemma["rationalMaximumCommutativityCases",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[b, Booleans], Typed[c, Booleans]},
			Implies["rationalLessEqualQ"[x, y] == b, Implies["rationalLessEqualQ"[y, x] == c, "rationalMaximum"[x, y] == "rationalMaximum"[y, x]]]],
		{"Introduce"[x, y, b, c], "Cases"[b],
			"Cases"[c],
				"Introduce"[h1, h2], "Cases"["rationalLessEqualTotality"[x, y]],
					"Introduce"[w], "Exact"["falseElimination"["rationalLessEqualQFalse"[x, y, h1][w]]],
					"Introduce"[w], "Exact"["falseElimination"["rationalLessEqualQFalse"[y, x, h2][w]]],
				"Introduce"[h1, h2], "Exact"["equalityTransitivity"["rationalMaximumFirst"[x, y, h1], "equalitySymmetry"["rationalMaximumSecond"[y, x, h2]]]],
			"Cases"[c],
				"Introduce"[h1, h2], "Exact"["equalityTransitivity"["rationalMaximumSecond"[x, y, h1], "equalitySymmetry"["rationalMaximumFirst"[y, x, h2]]]],
				"Introduce"[h1, h2], "Have"[e, x == y], "Exact"["rationalLessEqualAntisymmetry"[x, y, "rationalLessEqualQTrue"[x, y, h1], "rationalLessEqualQTrue"[y, x, h2]]],
					"Exact"["equalityTransitivity"["rationalMaximumSecond"[x, y, h1], "equalityTransitivity"["equalitySymmetry"[e], "equalitySymmetry"["rationalMaximumSecond"[y, x, h2]]]]]}],
	lemma["rationalMaximumCommutativity",
		ForAll[{Typed[x, Q], Typed[y, Q]}, "rationalMaximum"[x, y] == "rationalMaximum"[y, x]],
		{"Introduce"[x, y], "Exact"["rationalMaximumCommutativityCases"[x, y, "rationalLessEqualQ"[x, y], "rationalLessEqualQ"[y, x],
			"equalityReflexivity"["rationalLessEqualQ"[x, y]], "equalityReflexivity"["rationalLessEqualQ"[y, x]]]]}],
	(* two neighbors of a maximum taken left to right change places *)
	lemma["rationalMaximumExchange",
		ForAll[{Typed[x, Q], Typed[y, Q], Typed[z, Q]}, "rationalMaximum"["rationalMaximum"[x, y], z] == "rationalMaximum"["rationalMaximum"[x, z], y]],
		{"Introduce"[x, y, z], "Exact"["equalityTransitivity"["equalitySymmetry"["rationalMaximumAssociativity"[x, y, z]],
			"equalityTransitivity"["equalityCongruence"[Function[{Typed[w, Q]}, "rationalMaximum"[x, w]], "rationalMaximumCommutativity"[y, z]], "rationalMaximumAssociativity"[x, z, y]]]]}]
}] /. {zero -> "rationalOfInteger"["integerOfNatural"[0]], one -> "rationalOfInteger"["integerOfNatural"[1]]} /. {N0 -> NonNegativeIntegers, Q -> Rationals}]

KernelValueEnvironment[] := KernelValueEnvironment[] = TypeTheoryEnvironment[
	Fold[TypeTheoryEnvironment[#1, #2[#1]] &, TypeTheoryEnvironment[TypeTheoryEnvironment["Rationals"], UOpDeclarations], $valueDeclarations], KernelValueDeclarations]

(* an index, and a value: an integer, or a fraction with a denominator d > 1, the pair of its numerator and d - 1 *)
indexLiteral[v_Integer?NonNegative] := "integerOfNatural"[v]
indexLiteral[v_Integer] := "integerNegation"["integerOfNatural"[-v]]
literal[v_Integer] := "rationalOfInteger"[indexLiteral[v]]
literal[v_Rational?Positive] := "rationalOfPair"["pair"[indexLiteral[Numerator[v]], Denominator[v] - 1]]
literal[v_Rational] := "rationalNegation"[literal[-v]]

untranslated[node_] := Throw[Failure["Untranslated", <|"Message" -> "No kval or uop term for the node `Node`.",
	"Node" -> ToString[Short[node, 3], InputForm]|>], kernelValue]

(* an i32 constant, given by its 32 bits *)
signed[v_] := If[2^31 <= v < 2^32, v - 2^32, v]
(* ADD, MUL and CMPLT too are index operations where their operands are indices *)
$uopConstructors = <|"IADD" -> "uopAdd", "ISUB" -> "uopSubtract", "IMUL" -> "uopMultiply", "ADD" -> "uopAdd", "MUL" -> "uopMultiply", "IDIV" -> "uopQuotient",
	"IMOD" -> "uopRemainder", "ILT" -> "uopLess", "CMPLT" -> "uopLess", "IAND" -> "uopAnd"|>

indexTerm[node_] := Replace[node, {
	"UOP"["CONST", "NUM"[v_Integer]] :> "uopConstant"[indexLiteral[signed[v]]],
	"UOP"["RANGE", "NUM"[axis_Integer], __] :> "uopVariable"[axis],
	"UOP"["OPT", x_, __] :> indexTerm[x],
	"UOP"["INVALID", ___] :> "uopConstant"[indexLiteral[0]],
	"UOP"[op_String /; KeyExistsQ[$uopConstructors, op], x_, y_] :> $uopConstructors[op][indexTerm[x], indexTerm[y]],
	"UOP"["IWHERE", c_, x_, y_] :> "uopWhere"[indexTerm[c], indexTerm[x], indexTerm[y]],
	_ :> untranslated[node]
}]

(* the value an f32 constant's bits hold, and the f32 nearest a number, both exact *)
floatConstant["f32", bits_Integer] := With[{x = First @ ImportByteArray[ByteArray[Reverse @ IntegerDigits[bits, 256, 4]], "Real32"]},
	Which[MachineNumberQ[x], "finite"[literal[SetPrecision[x, Infinity]]], x === -Infinity, "minusInfinity", True, "undefined"]]
floatConstant[dtype_, bits_] := untranslated["NUM"[dtype, bits]]
nearestFloat[x_] := SetPrecision[First @ Normal @ NumericArray[{N[x]}, "Real32"], Infinity]

(* the function each unary node applies and its value at minus infinity: the inverse is the rationals' own, with 0 for the
   inverse of 0, and the others are variables of the theorem, which holds whatever they compute *)
$functions = <|"RECIP" -> {"rationalInverse", "finite"[literal[0]]}, "EXP2" -> {exp2, "finite"[literal[0]]}, "LOG2" -> {log2, "undefined"}, "SQRT" -> {sqrt, "undefined"}|>;
unknownFunctionsIn[t_] := Select[{exp2, log2, sqrt}, ! FreeQ[t, #] &]

instance["UOP"["BUFFER", _, _, _, "NUM"[inst_Integer], ___]] := inst
instance[node_] := untranslated[node]

valueTerm[node_, binders_] := Replace[node, {
	"UOP"["CONST", "NUM"[v_Integer]] :> "kvalConstant"["finite"[literal[signed[v]]]],
	"UOP"["CONST", "NUM"[dt_String, bits_Integer]] :> "kvalConstant"[floatConstant[dt, bits]],
	"UOP"["INDEX_E", buf_, addr_] :> "kvalLoad"[instance[buf], indexTerm[addr]],
	"UOP"["ADD", x_, y_] :> "kvalAdd"[valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["MUL", x_, y_] :> "kvalMultiply"[valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["NEG", x_] :> "kvalMultiply"["kvalConstant"["finite"[literal[-1]]], valueTerm[x, binders]],
	"UOP"[op_String /; KeyExistsQ[$functions, op], x_] :> "kvalApply"[Sequence @@ $functions[op], valueTerm[x, binders]],
	"UOP"["CMPLT", x_, y_] :> "kvalLess"[valueTerm[x, binders], valueTerm[y, binders]],
	(* the condition is one on indices where it is an index term *)
	"UOP"["IWHERE", c_, x_, y_] :> With[{index = Catch[indexTerm[c], kernelValue]}, If[FailureQ[index],
		"kvalSelect"[valueTerm[c, binders], valueTerm[x, binders], valueTerm[y, binders]], "kvalWhere"[index, valueTerm[x, binders], valueTerm[y, binders]]]],
	"UOP"["INVALID", ___] :> "kvalConstant"["finite"[literal[0]]],
	"UOP"["OPT", x_, __] :> valueTerm[x, binders],
	r : "UOP"["REDUCE", body_, "NUM"[0], __] :> Fold["kvalReduce"[#2[[1]], #2[[2]], #1] &, valueTerm[body, binders], Reverse @ binders[r]],
	r : "UOP"["REDUCE", body_, "NUM"[1], __] :> Fold["kvalReduceMaximum"[#2[[1]], #2[[2]], #1] &, valueTerm[body, binders], Reverse @ binders[r]],
	_ :> untranslated[node]
}]

(* an extent is a number, or KernelValueSizes.wl's symbol for a symbolic size *)
rangesIn[node_] := Union @ Cases[node, "UOP"["RANGE", "NUM"[a_Integer], _, "NUM"[e_]] :> {a, e}, {0, Infinity}]
reducesIn[node_] := Cases[node, r : "UOP"["REDUCE", __] :> r, {0, Infinity}]
(* the axes a REDUCE folds, {axis, extent}: the RANGEs in its slots *)
foldedAxes[r : "UOP"["REDUCE", _, _, _, slots__]] := If[AnyTrue[{slots}, FreeQ[#, "UOP"["RANGE", __]] &], untranslated[r], rangesIn[{slots}]]
foldedAxes[r_] := untranslated[r]

KernelValueTerm[store : "UOP"["STORE", buf_, addr_, value_]] := Catch[Module[{binders = AssociationMap[foldedAxes, reducesIn[value]], bound},
	bound = Union @ Flatten[Values[binders][[All, All, 1]]];
	<|"Address" -> indexTerm[addr], "Value" -> valueTerm[value, binders], "Loops" -> Select[rangesIn[store], ! MemberQ[bound, First[#]] &],
		"Output" -> {instance[buf], Cases[buf, "NUM"[d_Integer] :> d][[5 ;;]]}|>
], kernelValue]
KernelValueTerm[other_] := Failure["NotAStore", <|"Message" -> "`Node` is not a kernel's STORE.", "Node" -> ToString[Short[other, 3], InputForm]|>]

KernelStatement[store_, buffers_] := Replace[KernelValueTerm[store], t_Association :>
	Fold["kstmLoop"[#2[[1]], #2[[2]], #1] &, "kstmStore"[buffers[t["Output"][[1]]], t["Address"],
		t["Value"] /. "kvalLoad"[b_, i_] :> "kvalLoad"[buffers[b], i]], Reverse @ t["Loops"]]]

(* the integer an index term has at the point env (C's truncating / and %, as uopValue) *)
indexValue[t_, env_] := Replace[t, {
	"uopConstant"["integerOfNatural"[v_]] :> v,
	"uopConstant"["integerNegation"["integerOfNatural"[v_]]] :> -v,
	"uopVariable"[a_] :> Lookup[env, a, 0],
	"uopAdd"[x_, y_] :> indexValue[x, env] + indexValue[y, env],
	"uopSubtract"[x_, y_] :> indexValue[x, env] - indexValue[y, env],
	"uopMultiply"[x_, y_] :> indexValue[x, env] indexValue[y, env],
	"uopQuotient"[x_, y_] :> With[{a = indexValue[x, env], b = indexValue[y, env]}, If[b == 0, 0, IntegerPart[a / b]]],
	"uopRemainder"[x_, y_] :> With[{a = indexValue[x, env], b = indexValue[y, env]}, If[b == 0, a, a - b IntegerPart[a / b]]],
	"uopLess"[x_, y_] :> Boole[indexValue[x, env] < indexValue[y, env]],
	"uopAnd"[x_, y_] :> indexValue[x, env] indexValue[y, env],
	"uopWhere"[c_, x_, y_] :> If[indexValue[c, env] != 0, indexValue[x, env], indexValue[y, env]]
}]

(* the number a constant term holds *)
numberOf[t_] := Replace[t, {
	"rationalOfInteger"["integerOfNatural"[n_Integer]] :> n, "rationalOfInteger"["integerNegation"["integerOfNatural"[n_Integer]]] :> -n,
	"rationalOfPair"["pair"[n_, d_Integer]] :> numberOf["rationalOfInteger"[n]] / (d + 1), "rationalNegation"[x_] :> - numberOf[x],
	"rationalAddition"[x_, y_] :> numberOf[x] + numberOf[y], "rationalMultiplication"[x_, y_] :> numberOf[x] numberOf[y], _ :> Indeterminate}]
positiveQ[t_] := TrueQ[numberOf[t] > 0]

(* the value an operation on values computes to; "undefined" also where that depends on a number not known *)
operated[t_] := Replace[t, {
	"valueAdd"["finite"[a_], "finite"[b_]] :> "finite"["rationalAddition"[a, b]],
	"valueMultiply"["finite"[a_], "finite"[b_]] :> "finite"["rationalMultiplication"[a, b]],
	"valueMaximum"["finite"[a_], "finite"[b_]] :> "finite"["rationalMaximum"[a, b]],
	"valueLess"["finite"[a_], "finite"[b_]] :> "finite"["rationalLessValue"[a, b]],
	"valueSelect"["finite"[c_], x_, y_] /; NumericQ[numberOf[c]] :> If[numberOf[c] != 0, x, y],
	"valueSelect"["finite"[c_], "finite"[a_], "finite"[b_]] :> "finite"["rationalSelect"[c, a, b]],
	"valueApply"[f_, _, "finite"[a_]] :> "finite"[f[a]],
	"valueAdd"["minusInfinity", "finite"[_] | "minusInfinity"] | "valueAdd"["finite"[_], "minusInfinity"] :> "minusInfinity",
	("valueMultiply"["minusInfinity", "finite"[a_]] | "valueMultiply"["finite"[a_], "minusInfinity"]) /; positiveQ[a] :> "minusInfinity",
	"valueMaximum"["minusInfinity", x_] | "valueMaximum"[x : "finite"[_], "minusInfinity"] :> x,
	"valueLess"["minusInfinity", "finite"[_]] :> "finite"[literal[1]], "valueLess"["finite"[_] | "minusInfinity", "minusInfinity"] :> "finite"[literal[0]],
	"valueSelect"["minusInfinity", x_, _] :> x,
	"valueApply"[_, limit_, "minusInfinity"] :> limit,
	_ :> "undefined"
}]

(* the value "kvalValue"["finiteMemory"[m], e][env] computes to, with every address a natural literal; memory gives the
   elements written so far, {buffer, element} -> value.  Sow's each access's buffer and element *)
computed[e_, env_, memory_, m_] := Replace[e, {
	"kvalConstant"[c_] :> c,
	"kvalLoad"[b_, i_] :> With[{a = indexValue[i, env]}, Sow[{b, a}, access]; Lookup[memory, Key[{b, a}], "finite"[m[b][a]]]],
	"kvalAdd"[x_, y_] :> operated["valueAdd"[computed[x, env, memory, m], computed[y, env, memory, m]]],
	"kvalMultiply"[x_, y_] :> operated["valueMultiply"[computed[x, env, memory, m], computed[y, env, memory, m]]],
	"kvalWhere"[c_, x_, y_] :> If[indexValue[c, env] != 0, computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalReduce"[r_, n_, x_] :> Fold[operated["valueAdd"[#1, #2]] &, "finite"[literal[0]], Table[computed[x, Append[env, r -> v], memory, m], {v, 0, n - 1}]],
	"kvalLess"[x_, y_] :> operated["valueLess"[computed[x, env, memory, m], computed[y, env, memory, m]]],
	"kvalSelect"[c_, x_, y_] :> operated["valueSelect"[computed[c, env, memory, m], computed[x, env, memory, m], computed[y, env, memory, m]]],
	"kvalReduceMaximum"[r_, n_, x_] :> Fold[operated["valueMaximum"[#1, #2]] &, "minusInfinity", Table[computed[x, Append[env, r -> v], memory, m], {v, 0, n - 1}]],
	"kvalApply"[f_, limit_, x_] :> operated["valueApply"[f, limit, computed[x, env, memory, m]]]
}]

(* the elements written once s has run *)
ran[s_, env_, memory_, m_] := Replace[s, {
	"kstmStore"[b_, i_, x_] :> With[{k = indexValue[i, env]}, Sow[{b, k}, access]; Append[memory, {b, k} -> computed[x, env, memory, m]]],
	"kstmLoop"[r_, n_, t_] :> Fold[ran[t, Append[env, r -> #2], #1, m] &, memory, Range[0, n - 1]],
	"kstmThen"[t_, u_] :> ran[u, env, ran[t, env, memory, m], m]
}]

(* a spec entry as a term of rationals in m; atom[t] is the term t itself.  A constant that is no integer is the f32 nearest
   it, as a kernel holds it, and the Wolfram Language's functions are the kernels': E^x is exp2 of x times the f32 nearest
   Log2[E], Log[x] the f32 nearest Log[2] times log2 of x *)
specTerm[e_, m_] := Replace[e, {
	KernelValueRead[b_Integer, k_Integer?NonNegative] :> m[b][k],
	n_Integer :> literal[n],
	KernelValueFloat[x_] | (x : _Rational | _Real) :> literal[nearestFloat[x]],
	x_Plus :> Fold["rationalAddition"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	Power[E, x_] :> exp2[argumentTerm[KernelValueFloat[Log2[E]] x, m]],
	Log[x_] :> "rationalMultiplication"[literal[nearestFloat[Log[2]]], log2[argumentTerm[x, m]]],
	Power[x_, Rational[1, 2]] :> sqrt[argumentTerm[x, m]],
	Power[x_, k_?Negative] :> "rationalInverse"[argumentTerm[Power[x, -k], m]],
	x_Times :> Fold["rationalMultiplication"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	Power[x_, k_Integer?Positive] :> Fold["rationalMultiplication"[#1, #2] &, ConstantArray[specTerm[x, m], k]],
	atom[t_] :> t,
	Ramp[x_] :> With[{t = argumentTerm[x, m]}, "rationalSelect"["rationalLessValue"[literal[0], t], t, literal[0]]],
	x_Max :> maximumOf[Sort[argumentTerm[#, m] & /@ List @@ x]],
	_ :> Throw[Failure["SpecTerm", <|"Message" -> "The spec entry `Entry` is no sum or product of reads, constants, Ramp, Max, Exp, Log, square roots and inverses of such.",
		"Entry" -> ToString[Short[e, 3], InputForm]|>], kernelValue]
}]
argumentTerm[x_, m_] := canonical[specTerm[x, m], m]

(* t, whose arguments of functions, maxima and selects are canonical, as a sum of products in the Wolfram Language's order:
   equal polynomials in the same atoms have one form *)
canonical[t_, m_] := specTerm[Expand[expression[t, m]], m]

zeroEnvironment = Function[{Typed[k, NonNegativeIntegers]}, "integerOfNatural"[0]]

finishedQ[p_TypeTheoryProof] := p["Goals"] === {}
finishedQ[_] := False

(* the expression whose specTerm the term t equals by "Ring", which computes with integers and takes any other constant for
   an atom *)
expression[t_, m_] := Replace[t, {
	"rationalOfInteger"["integerOfNatural"[n_Integer]] :> n,
	"rationalOfInteger"["integerNegation"["integerOfNatural"[n_Integer]]] :> -n,
	"rationalNegation"[x_] :> - expression[x, m],
	"rationalAddition"[x_, y_] :> expression[x, m] + expression[y, m],
	"rationalMultiplication"[x_, y_] :> expression[x, m] expression[y, m],
	m[b_][k_Integer] :> KernelValueRead[b, k],
	_ :> atom[t]
}]

(* a maximum taken left to right, and the terms of one taken in any order *)
maximumOf[terms_List] := Fold["rationalMaximum"[#1, #2] &, terms]
maximumTerms["rationalMaximum"[x_, y_]] := Join[maximumTerms[x], maximumTerms[y]]
maximumTerms[t_] := {t}

(* a natural number linear in its variables, written v w + u + j, the larger coefficients first, and the polynomial of one *)
naturalTerm[a_Integer] := a
naturalTerm[a_] := With[{variables = SortBy[Variables[a], - Coefficient[a, #] &]}, With[{rest = a /. Thread[variables -> 0]},
	Fold["naturalPlus"[#1, #2] &, Join[Replace[Coefficient[a, #], {1 -> #, w_ :> "naturalTimes"[#, w]}] & /@ variables, If[rest === 0, {}, {rest}]]]]]
polynomial[t_] := Expand[t /. {"naturalPlus" -> Plus, "naturalTimes" -> Times}]

(* t with the polynomials inside its functions, maxima, selects, comparisons, sums and maxima over a size canonical, its
   addresses in naturalTerm's form and its maxima taken left to right in the Wolfram Language's order of their terms; Sow's
   each {term, its form}, the inner ones first, those inside a sum or a maximum over a size being left to its own proof *)
normalized[t_, m_] := Replace[t, {
	(f : "rationalAddition" | "rationalMultiplication")[x_, y_] :> f[normalized[x, m], normalized[y, m]],
	"rationalMaximum"[__] :> formSown[maximumNormalized[t, m], maximumOf[Sort[maximumTerms[#]]] &],
	(f : "rationalSelect" | "rationalLessValue" | "rationalInverse" | exp2 | log2 | sqrt)[x__] :> f @@ (normalizedArgument[#, m] & /@ {x}),
	(f : "sumBelow" | "maximumBelow")[size_, HoldPattern[Function[{u_}, x_]]] :>
		formSown[t, With[{form = First @ Reap[canonical[normalized[x, m], m], normal]}, f[size, Function @@ {{u}, form}]] &],
	m[b_][k_] /; ! IntegerQ[k] :> formSown[t, m[b][naturalTerm[polynomial[k]]] &]
}]
maximumNormalized["rationalMaximum"[x_, y_], m_] := "rationalMaximum"[maximumNormalized[x, m], maximumNormalized[y, m]]
maximumNormalized[t_, m_] := normalizedArgument[t, m]
normalizedArgument[t_, m_] := formSown[normalized[t, m], canonical[#, m] &]
formSown[t_, form_] := With[{c = form[t]}, If[c =!= t, Sow[{t, c}, normal]]; c]

(* the tactics that prove that t is equal to its form: a maximum's terms are taken left to right, then sorted by exchanges of
   neighbors; a sum or a maximum over a size is compared term by term *)
formTactics[t : "rationalMaximum"[__], _, _] := Module[{terms = maximumTerms[t], tactics = {}},
	If[maximumOf[terms] =!= t, AppendTo[tactics, "RewriteRepeated"["rationalMaximumAssociativity"]]];
	Do[If[Order[terms[[k]], terms[[k + 1]]] === -1,
			AppendTo[tactics, "Rewrite"[If[k === 1, "rationalMaximumCommutativity"[terms[[1]], terms[[2]]],
				"rationalMaximumExchange"[maximumOf[Take[terms, k - 1]], terms[[k]], terms[[k + 1]]]]]];
			terms[[{k, k + 1}]] = terms[[{k + 1, k}]]],
		{pass, Length[terms] - 1}, {k, Length[terms] - pass}];
	tactics
]
formTactics[(f : "sumBelow" | "maximumBelow")[_, HoldPattern[Function[{Typed[u_, _]}, x_]]], _[_, HoldPattern[Function[_, y_]]], m_] :=
	Join[{"Apply"[f <> "Congruence"], "Introduce"[u, hypothesisName[]]}, rewriteTactics[x, y, m]]
formTactics[m_[b_][k_], m_[b_][form_], m_] := {"Exact"["equalityCongruence"[Function[{Typed[z, NonNegativeIntegers]}, m[b][z]], Replace[k, {
	"naturalPlus"[0, form] :> "naturalAdditionZeroLeft"[form],
	"naturalPlus"[c_Integer, x_] /; form === "naturalPlus"[x, c] :> "naturalAdditionCommutes"[c, x],
	_ :> Throw[Failure["Address", <|"Message" -> "The address `Address` has no proof of its form `Form`.", "Address" -> k, "Form" -> form|>], kernelValue]}]]]}
formTactics[_, _, _] := {"Ring"}

(* the tactics that take u == s to no goal.  A "Rewrite" changes every instance of a term, in the goal and so in the
   terms still to be rewritten, and closes a goal whose sides it makes the same *)
equationTactics[s_, s_, _] := {"Reflexivity"}
equationTactics[u_, s_, m_] := Block[{$hypotheses = 0}, rewriteTactics[u, s, m]]
hypothesisName[] := Symbol["h" <> ToString[++$hypotheses]]
rewriteTactics[u_, s_, m_] := Module[{rewrites = Flatten[Reap[normalized[u, m], normal][[2]], 1], goal = {u, s}, done = {}, tactics = {"Change"[u == s]}},
	Do[With[{a = Fold[ReplaceAll, rewrite[[1]], done], b = rewrite[[2]]},
		If[a =!= b && ! FreeQ[goal, a] && ! SameQ @@ goal, With[{h = hypothesisName[]},
			tactics = Join[tactics, {"Have"[h, a == b]}, formTactics[a, b, m], {"Rewrite"[h]}]; AppendTo[done, a -> b]; goal = goal /. a -> b]]],
		{rewrite, rewrites}];
	If[SameQ @@ goal && done =!= {}, tactics, Append[tactics, "Ring"]]
]

(* a definition or a theorem at its variables, the unknown functions among them *)
applied[name_, {}] := name
applied[name_, variables_] := name @@ variables
functionTypes[functions_] := Typed[#, Rationals -> Rationals] & /@ functions

elementProof[env_, functions_, output_, k_, u_, s_] := With[{binders = Append[functionTypes[functions], Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Rationals]],
		claim = "kstmRun"[applied["program", functions]]["finiteMemory"[m]][zeroEnvironment][output][k] == "finite"[s],
		(* a value that is no number leaves its goal open *)
		tactics = Prepend[Replace[u, {"finite"[s] :> {"Reflexivity"}, "finite"[x_] :> Join[{"Change"[u == "finite"[s]], "Apply"["finiteCongruence"]}, equationTactics[x, s, m]], _ :> {}}],
			"Introduce" @@ Append[functions, m]]},
	TypeTheoryProof[ForAll[binders, claim], env, tactics]]

KernelValueProve[env_, kernels_List, output_, spec_List, numels_Association] := Catch[Module[
	{t0 = AbsoluteTime[], statements = KernelStatement @@@ kernels, terms, program, functions, penv, memory, accesses, elements = Range[0, Length[spec] - 1], proofs, checked},
	Scan[If[FailureQ[#], Throw[#, kernelValue]] &, statements];
	program = Fold["kstmThen"[#1, #2] &, statements];
	terms = specTerm[#, m] & /@ spec; functions = unknownFunctionsIn[{program, terms}];
	penv = With[{p = If[functions === {}, program, Function @@ {functionTypes[functions], program}], type = Nest[(Rationals -> Rationals) -> # &, "kstm", Length[functions]]},
		TypeTheoryEnvironment[env, {TypeTheoryDefinition["program", Typed[p, type]]}]];
	If[Head[penv] =!= TypeTheoryEnvironment, Throw[penv, kernelValue]];
	{memory, accesses} = Reap[ran[program, <||>, <||>, m], access];
	proofs = Function[k, With[{u = Lookup[memory, Key[{output, k}], "finite"[m[output][k]]], s = terms[[k + 1]]},
		MemoryConstrained[elementProof[penv, functions, output, k, u, s], 2*10^9, $Aborted]]] /@ elements;
	If[MemberQ[proofs, $Aborted], Throw[Failure["Memory", <|"Message" -> "An element's proof ran out of memory."|>], kernelValue]];
	(* the kernel checks each finished proof as it declares it a theorem *)
	checked = TypeTheoryEnvironment[penv, MapIndexed[TypeTheoryTheorem["element" <> ToString[First[#2]], #1] &, Select[proofs, finishedQ]]];
	<|"Kernels" -> Length[kernels], "Elements" -> Length[spec], "Proved" -> Count[proofs, _?finishedQ],
		"InBounds" -> AllTrue[Union @ Flatten[accesses, 1], 0 <= #[[2]] < Lookup[numels, #[[1]], 0] &],
		"Checked" -> Head[checked] === TypeTheoryEnvironment, "Seconds" -> Round[AbsoluteTime[] - t0, 0.01],
		"Open" -> Select[proofs, ! finishedQ[#] &]|>
], kernelValue]

End[]
EndPackage[]
