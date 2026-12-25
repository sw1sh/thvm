(* KernelValue.wl - what a program of thvm kernels leaves in memory, in TypeTheory, and
   the proof that it is the Wolfram Language's value of the tensor program.

   "kval" is an inductive type of a kernel's values: an integer constant, a load
   from buffer b at a uop address, +, *, a select on an index condition (IWHERE,
   the form a padded load takes) or on a value (a relu), the comparison of two
   values, and the sum or the maximum of a value over a RANGE variable.
   "kvalValue"[m, e][g] is the exact value of e, an integer, where m[b][k] is element
   k of buffer b and g gives each RANGE variable's value: a load reads m at its
   address's value, a sum is "sumBelow" and a maximum "maximumBelow" over the
   environments "envUpdate"[g, r, v], v running below the variable's extent.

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
   scheduling mark, is its operand; INVALID is 0, as the CPU walker evaluates it
   (src/backend/cpu/uop_walk.c).  A REDUCE folds over the RANGEs in its slots, both
   halves of a split axis among them (uop_reduce_ranges in src/uop/reduce.c); one
   without a RANGE there is refused.  The kernel's loop variables are the RANGEs no
   REDUCE folds.

   KernelValueProve proves, for each element k of the program's output,

     ForAll[m, "kstmRun"[program][m][zeros][output][k] == spec[[k + 1]]]

   by "Change" to the form the left side computes to (the loops run, the sums
   unrolled, every address a literal), then "Ring", which takes a maximum or a select
   as an atom: before it, "Have" and "Rewrite" bring the polynomials inside each to the
   spec's form, and "integerMaximumAssociativity" flattens a maximum of maxima, as an
   unrolled MAX REDUCE computes one.  An element no kernel wrote would
   be m[output][k], which no spec entry is, so the theorem covers the whole output.
   The spec is the Wolfram Language's value of the tensor program on symbolic arrays,
   a polynomial with integer coefficients in the reads m[b][k] and in the Ramp and Max
   of such.  Equal for every integer m, two polynomials are equal as polynomials, so
   where there is no Ramp or Max the kernels compute the program's exact value over
   any commutative ring (the real numbers included).
   The rounding of f32 arithmetic is not modeled here (docs/research/rounding.md
   bounds it for sums).

   Usage, with TypeTheory and UOpCertificate.wl loaded:

     KernelValueProve[KernelValueEnvironment[], {{store, buffers}, ...}, output, spec, numels] *)

BeginPackage["KernelValue`", {"WolframInstitute`TypeTheory`", "UOpCertificate`"}]

KernelValueDeclarations::usage = "KernelValueDeclarations is the list of TypeTheory declarations of the kval and kstm types and their meanings."
KernelValueEnvironment::usage = "KernelValueEnvironment[] is UOpEnvironment[] with KernelValueDeclarations."
KernelValueTerm::usage = "KernelValueTerm[store] is <|\"Address\" -> uop, \"Value\" -> kval, \"Loops\" -> {{axis, extent}, ...}, \"Output\" -> dims|> for a kernel's STORE expression, or a Failure naming the node it cannot translate."
KernelStatement::usage = "KernelStatement[store, buffers] is the kstm of a kernel: its STORE under its loops, the kernel's buffer s (0 the output, s + 1 its input slot s) being the program's buffer buffers[s]; or the Failure of KernelValueTerm."
KernelValueRead::usage = "KernelValueRead[b, k] is a symbolic read of element k of the program's buffer b, the entries of a spec's symbolic arrays."
KernelValueProve::usage = "KernelValueProve[env, {{store, buffers}, ...}, output, spec, numels] proves, for every element k of the buffer output, that the kernels run in order leave spec[[k + 1]] there, a polynomial in KernelValueRead[b, j] and in Ramp and Max of such; numels gives each buffer's element count."

Begin["`Private`"]

KernelValueDeclarations = ReleaseHold[Hold[{
	TypeTheoryInductiveType["kval", TypeUniverse[1], {
		"kvalConstant" -> ForAll[{Typed[c, Integers]}, "kval"],
		"kvalLoad" -> ForAll[{Typed[b, N0], Typed[i, "uop"]}, "kval"],
		"kvalAdd" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalMultiply" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalWhere" -> ForAll[{Typed[c, "uop"], Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalReduce" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"]}, "kval"],
		"kvalLess" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalSelect" -> ForAll[{Typed[c, "kval"], Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		(* over r = 0, ..., n: a maximum has no value over an empty range *)
		"kvalReduceMaximum" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"]}, "kval"]
	}],
	(* g with variable r set to x *)
	TypeTheoryDefinition["envUpdate", Typed[
		Function[{Typed[env, N0 -> Integers], Typed[r, N0], Typed[x, Integers]},
			Function[{Typed[k, N0]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], env[k], x, "equal"[k, r]]]],
		(N0 -> Integers) -> N0 -> Integers -> N0 -> Integers]],
	(* f[0] + f[1] + ... + f[n - 1], added left to right *)
	TypeTheoryDefinition["sumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> Integers]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, Integers], "integerOfNatural"[0],
				Function[{Typed[j, N0], Typed[acc, Integers]}, "integerAddition"[acc, f[j]]], n]],
		N0 -> (N0 -> Integers) -> Integers]],
	(* the maximum of f[0], f[1], ..., f[n], taken left to right *)
	TypeTheoryDefinition["maximumBelow", Typed[
		Function[{Typed[n, N0], Typed[f, N0 -> Integers]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, Integers], f[0],
				Function[{Typed[j, N0], Typed[acc, Integers]}, "integerMaximum"[acc, f[j + 1]]], n]],
		N0 -> (N0 -> Integers) -> Integers]],
	TypeTheoryDefinition["kvalValue", Typed[
		Function[{Typed[memory, N0 -> N0 -> Integers], Typed[e, "kval"]},
			InductiveRecursor["kval"][
				Function[{Typed[u, "kval"]}, (N0 -> Integers) -> Integers],
				Function[{Typed[c, Integers]}, Function[{Typed[env, N0 -> Integers]}, c]],
				Function[{Typed[b, N0], Typed[i, "uop"]},
					Function[{Typed[env, N0 -> Integers]}, memory[b]["integerNormalPair"["uopValue"[env, i]][[1]]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> Integers], Typed[rb, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "integerAddition"[ra[env], rb[env]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> Integers], Typed[rb, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "integerMultiplication"[ra[env], rb[env]]]],
				Function[{Typed[c, "uop"], Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> Integers], Typed[rb, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "integerSelect"["uopValue"[env, c], ra[env], rb[env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"], Typed[ra, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "sumBelow"[n, Function[{Typed[v, N0]}, ra["envUpdate"[env, r, "integerOfNatural"[v]]]]]]],
				Function[{Typed[a, "kval"], Typed[b, "kval"], Typed[ra, (N0 -> Integers) -> Integers], Typed[rb, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "integerLessValue"[ra[env], rb[env]]]],
				Function[{Typed[c, "kval"], Typed[a, "kval"], Typed[b, "kval"], Typed[rc, (N0 -> Integers) -> Integers],
						Typed[ra, (N0 -> Integers) -> Integers], Typed[rb, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "integerSelect"[rc[env], ra[env], rb[env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"], Typed[ra, (N0 -> Integers) -> Integers]},
					Function[{Typed[env, N0 -> Integers]}, "maximumBelow"[n, Function[{Typed[v, N0]}, ra["envUpdate"[env, r, "integerOfNatural"[v]]]]]]],
				e
			]],
		(N0 -> N0 -> Integers) -> "kval" -> (N0 -> Integers) -> Integers]],
	TypeTheoryInductiveType["kstm", TypeUniverse[1], {
		"kstmStore" -> ForAll[{Typed[b, N0], Typed[i, "uop"], Typed[x, "kval"]}, "kstm"],
		"kstmLoop" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[s, "kstm"]}, "kstm"],
		"kstmThen" -> ForAll[{Typed[s, "kstm"], Typed[t, "kstm"]}, "kstm"]
	}],
	(* memory with element k of buffer b set to x *)
	TypeTheoryDefinition["memoryUpdate", Typed[
		Function[{Typed[memory, N0 -> N0 -> Integers], Typed[b, N0], Typed[k, N0], Typed[x, Integers]},
			Function[{Typed[c, N0], Typed[j, N0]},
				InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], memory[c][j],
					InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], memory[c][j], x, "equal"[j, k]], "equal"[c, b]]]],
		(N0 -> N0 -> Integers) -> N0 -> N0 -> Integers -> N0 -> N0 -> Integers]],
	(* step[n - 1] after ... after step[0] *)
	TypeTheoryDefinition["runBelow", Typed[
		Function[{Typed[n, N0], Typed[step, N0 -> (N0 -> N0 -> Integers) -> N0 -> N0 -> Integers], Typed[memory, N0 -> N0 -> Integers]},
			InductiveRecursor[N0][Function[{Typed[j, N0]}, N0 -> N0 -> Integers], memory,
				Function[{Typed[j, N0], Typed[acc, N0 -> N0 -> Integers]}, step[j][acc]], n]],
		N0 -> (N0 -> (N0 -> N0 -> Integers) -> N0 -> N0 -> Integers) -> (N0 -> N0 -> Integers) -> N0 -> N0 -> Integers]],
	TypeTheoryDefinition["kstmRun", Typed[
		Function[{Typed[s, "kstm"]},
			InductiveRecursor["kstm"][
				Function[{Typed[u, "kstm"]}, (N0 -> N0 -> Integers) -> (N0 -> Integers) -> N0 -> N0 -> Integers],
				Function[{Typed[b, N0], Typed[i, "uop"], Typed[x, "kval"]},
					Function[{Typed[memory, N0 -> N0 -> Integers], Typed[env, N0 -> Integers]},
						"memoryUpdate"[memory, b, "integerNormalPair"["uopValue"[env, i]][[1]], "kvalValue"[memory, x][env]]]],
				Function[{Typed[r, N0], Typed[n, N0], Typed[a, "kstm"], Typed[ra, (N0 -> N0 -> Integers) -> (N0 -> Integers) -> N0 -> N0 -> Integers]},
					Function[{Typed[memory, N0 -> N0 -> Integers], Typed[env, N0 -> Integers]},
						"runBelow"[n, Function[{Typed[v, N0], Typed[acc, N0 -> N0 -> Integers]}, ra[acc]["envUpdate"[env, r, "integerOfNatural"[v]]]], memory]]],
				Function[{Typed[a, "kstm"], Typed[b, "kstm"], Typed[ra, (N0 -> N0 -> Integers) -> (N0 -> Integers) -> N0 -> N0 -> Integers],
						Typed[rb, (N0 -> N0 -> Integers) -> (N0 -> Integers) -> N0 -> N0 -> Integers]},
					Function[{Typed[memory, N0 -> N0 -> Integers], Typed[env, N0 -> Integers]}, rb[ra[memory][env]][env]]],
				s
			]],
		"kstm" -> (N0 -> N0 -> Integers) -> (N0 -> Integers) -> N0 -> N0 -> Integers]]
}] /. N0 -> NonNegativeIntegers]

(* a declaration made from the environment before it: a theorem by tactics *)
SetAttributes[lemma, HoldAll]
lemma[name_, statement_, tactics_] := Function[before, With[{given = before}, {TypeTheoryTheorem[name, TypeTheoryProof[statement, given, tactics]]}]]

(* the maximum of two integers, read off the Boolean of x <= y, and max(x, max(y, z)) == max(max(x, y), z): the
   order is transitive, and so is its negation, both on the pairs of natural numbers that represent integers *)
$maximumDeclarations = ReleaseHold[Hold[{
	{TypeTheoryDefinition["integerMaximum", Typed[
		Function[{Typed[x, Integers], Typed[y, Integers]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], x, y, "integerLessEqualQ"[x, y]]],
		Integers -> Integers -> Integers]]} &,
	lemma["pairOrderTransitive",
		ForAll[{Typed[a, N0], Typed[b, N0], Typed[c, N0], Typed[d, N0], Typed[e, N0], Typed[f, N0]}, Implies[a + d <= c + b, Implies[c + f <= e + d, a + f <= e + b]]],
		{"Introduce"[a, b, c, d, e, f, h1, h2], "LinearArithmetic"}],
	lemma["pairOrderTransitiveNot",
		ForAll[{Typed[a, N0], Typed[b, N0], Typed[c, N0], Typed[d, N0], Typed[e, N0], Typed[f, N0]},
			Implies[Not[a + d <= c + b], Implies[Not[c + f <= e + d], Not[a + f <= e + b]]]],
		{"Introduce"[a, b, c, d, e, f, h1, h2, h3],
			"Cases"["lessEqualTotality"[a + d, c + b]], "Introduce"[w], "Exact"[h1[w]], "Introduce"[w1],
			"Cases"["lessEqualTotality"[c + f, e + d]], "Introduce"[v], "Exact"[h2[v]], "Introduce"[v1], "LinearArithmetic"}],
	{TypeTheoryTheorem["lessEqualIncomplete",
		ForAll[{Typed[j, N0], Typed[n, N0]}, Implies[Not[j <= n], "lessEqual"[j, n] == "false"]],
		Function[{Typed[j, N0], Typed[n, N0], Typed[h, Not[j <= n]]},
			InductiveRecursor[Booleans][
				Function[{Typed[b, Booleans]}, Implies["lessEqual"[j, n] == b, "lessEqual"[j, n] == "false"]],
				Function[{Typed[e, "lessEqual"[j, n] == "false"]}, e],
				Function[{Typed[e, "lessEqual"[j, n] == "true"]}, "falseElimination"[h["lessEqualTrue"[j, n, e]]]],
				"lessEqual"[j, n]
			]["equalityReflexivity"["lessEqual"[j, n]]]]]} &,
	lemma["integerLessEqualQTransitive",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[z, Integers]},
			Implies["integerLessEqualQ"[x, y] == "true", Implies["integerLessEqualQ"[y, z] == "true", "integerLessEqualQ"[x, z] == "true"]]],
		{"Introduce"[x, y, z], "Induction"[x], "Introduce"[p], "Induction"[y], "Introduce"[q], "Induction"[z], "Introduce"[r, h1, h2],
			"Exact"["lessEqualComplete"[p[[1]] + r[[2]], r[[1]] + p[[2]], "pairOrderTransitive"[p[[1]], p[[2]], q[[1]], q[[2]], r[[1]], r[[2]],
				"lessEqualTrue"[p[[1]] + q[[2]], q[[1]] + p[[2]], h1], "lessEqualTrue"[q[[1]] + r[[2]], r[[1]] + q[[2]], h2]]]]}],
	lemma["integerLessEqualQTransitiveNot",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[z, Integers]},
			Implies["integerLessEqualQ"[x, y] == "false", Implies["integerLessEqualQ"[y, z] == "false", "integerLessEqualQ"[x, z] == "false"]]],
		{"Introduce"[x, y, z], "Induction"[x], "Introduce"[p], "Induction"[y], "Introduce"[q], "Induction"[z], "Introduce"[r, h1, h2],
			"Exact"["lessEqualIncomplete"[p[[1]] + r[[2]], r[[1]] + p[[2]], "pairOrderTransitiveNot"[p[[1]], p[[2]], q[[1]], q[[2]], r[[1]], r[[2]],
				"lessEqualFalse"[p[[1]] + q[[2]], q[[1]] + p[[2]], h1], "lessEqualFalse"[q[[1]] + r[[2]], r[[1]] + q[[2]], h2]]]]}],
	lemma["integerMaximumFirst",
		ForAll[{Typed[x, Integers], Typed[y, Integers]}, Implies["integerLessEqualQ"[x, y] == "false", "integerMaximum"[x, y] == x]],
		{"Introduce"[x, y, h], "Exact"["equalityCongruence"[Function[{Typed[b, Booleans]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], x, y, b]], h]]}],
	lemma["integerMaximumSecond",
		ForAll[{Typed[x, Integers], Typed[y, Integers]}, Implies["integerLessEqualQ"[x, y] == "true", "integerMaximum"[x, y] == y]],
		{"Introduce"[x, y, h], "Exact"["equalityCongruence"[Function[{Typed[b, Booleans]}, InductiveRecursor[Booleans][Function[{Typed[s, Booleans]}, Integers], x, y, b]], h]]}],
	lemma["integerMaximumCases",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[z, Integers], Typed[b, Booleans], Typed[c, Booleans]},
			Implies["integerLessEqualQ"[x, y] == b, Implies["integerLessEqualQ"[y, z] == c, "integerMaximum"[x, "integerMaximum"[y, z]] == "integerMaximum"["integerMaximum"[x, y], z]]]],
		{"Introduce"[x, y, z, b, c], "Cases"[b],
			"Cases"[c],
				"Introduce"[h1, h2], "Have"[e1, "integerMaximum"[y, z] == y], "Exact"["integerMaximumFirst"[y, z, h2]], "Have"[e2, "integerMaximum"[x, y] == x], "Exact"["integerMaximumFirst"[x, y, h1]],
					"Have"[e3, "integerMaximum"[x, z] == x], "Exact"["integerMaximumFirst"[x, z, "integerLessEqualQTransitiveNot"[x, y, z, h1, h2]]], "RewriteRepeated"[e1, e2, e3],
				"Introduce"[h1, h2], "Have"[e1, "integerMaximum"[y, z] == z], "Exact"["integerMaximumSecond"[y, z, h2]], "Have"[e2, "integerMaximum"[x, y] == x], "Exact"["integerMaximumFirst"[x, y, h1]], "RewriteRepeated"[e1, e2],
			"Cases"[c],
				"Introduce"[h1, h2], "Have"[e1, "integerMaximum"[y, z] == y], "Exact"["integerMaximumFirst"[y, z, h2]], "Have"[e2, "integerMaximum"[x, y] == y], "Exact"["integerMaximumSecond"[x, y, h1]], "RewriteRepeated"[e1, e2],
				"Introduce"[h1, h2], "Have"[e1, "integerMaximum"[y, z] == z], "Exact"["integerMaximumSecond"[y, z, h2]], "Have"[e2, "integerMaximum"[x, y] == y], "Exact"["integerMaximumSecond"[x, y, h1]],
					"Have"[e3, "integerMaximum"[x, z] == z], "Exact"["integerMaximumSecond"[x, z, "integerLessEqualQTransitive"[x, y, z, h1, h2]]], "RewriteRepeated"[e1, e2, e3]}],
	lemma["integerMaximumAssociativity",
		ForAll[{Typed[x, Integers], Typed[y, Integers], Typed[z, Integers]}, "integerMaximum"[x, "integerMaximum"[y, z]] == "integerMaximum"["integerMaximum"[x, y], z]],
		{"Introduce"[x, y, z], "Exact"["integerMaximumCases"[x, y, z, "integerLessEqualQ"[x, y], "integerLessEqualQ"[y, z],
			"equalityReflexivity"["integerLessEqualQ"[x, y]], "equalityReflexivity"["integerLessEqualQ"[y, z]]]]}]
}] /. N0 -> NonNegativeIntegers]

KernelValueEnvironment[] := KernelValueEnvironment[] = TypeTheoryEnvironment[
	Fold[TypeTheoryEnvironment[#1, #2[#1]] &, UOpEnvironment[], $maximumDeclarations], KernelValueDeclarations]

literal[v_Integer?NonNegative] := "integerOfNatural"[v]
literal[v_Integer] := "integerNegation"["integerOfNatural"[-v]]

untranslated[node_] := Throw[Failure["Untranslated", <|"Message" -> "No kval or uop term for the node `Node`.",
	"Node" -> ToString[Short[node, 3], InputForm]|>], kernelValue]

$uopConstructors = <|"IADD" -> "uopAdd", "ISUB" -> "uopSubtract", "IMUL" -> "uopMultiply", "IDIV" -> "uopQuotient",
	"IMOD" -> "uopRemainder", "ILT" -> "uopLess", "IAND" -> "uopAnd"|>

indexTerm[node_] := Replace[node, {
	"UOP"["CONST", "NUM"[v_Integer]] :> "uopConstant"[literal[v]],
	"UOP"["RANGE", "NUM"[axis_Integer], __] :> "uopVariable"[axis],
	"UOP"["OPT", x_, __] :> indexTerm[x],
	"UOP"["INVALID", ___] :> "uopConstant"[literal[0]],
	"UOP"[op_String /; KeyExistsQ[$uopConstructors, op], x_, y_] :> $uopConstructors[op][indexTerm[x], indexTerm[y]],
	"UOP"["IWHERE", c_, x_, y_] :> "uopWhere"[indexTerm[c], indexTerm[x], indexTerm[y]],
	_ :> untranslated[node]
}]

(* a float constant's bits, as the integer it holds *)
floatConstant[dtype_, bits_Integer] := With[{x = First @ ImportByteArray[ByteArray[Reverse @ IntegerDigits[bits, 256, 4]], "Real32"]},
	If[dtype === "f32" && x == Round[x], Round[x], untranslated["NUM"[dtype, bits]]]]

instance["UOP"["BUFFER", _, _, _, "NUM"[inst_Integer], ___]] := inst
instance[node_] := untranslated[node]

valueTerm[node_, binders_] := Replace[node, {
	"UOP"["CONST", "NUM"[v_Integer]] :> "kvalConstant"[literal[v]],
	"UOP"["CONST", "NUM"[dt_String, bits_Integer]] :> "kvalConstant"[literal[floatConstant[dt, bits]]],
	"UOP"["INDEX_E", buf_, addr_] :> "kvalLoad"[instance[buf], indexTerm[addr]],
	"UOP"["ADD", x_, y_] :> "kvalAdd"[valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["MUL", x_, y_] :> "kvalMultiply"[valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["NEG", x_] :> "kvalMultiply"["kvalConstant"[literal[-1]], valueTerm[x, binders]],
	"UOP"["CMPLT", x_, y_] :> "kvalLess"[valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["IWHERE", c_, x_, y_] :> If[FreeQ[c, "INDEX_E" | "CMPLT"], "kvalWhere"[indexTerm[c], valueTerm[x, binders], valueTerm[y, binders]],
		"kvalSelect"[valueTerm[c, binders], valueTerm[x, binders], valueTerm[y, binders]]],
	"UOP"["INVALID", ___] :> "kvalConstant"[literal[0]],
	"UOP"["OPT", x_, __] :> valueTerm[x, binders],
	r : "UOP"["REDUCE", body_, "NUM"[0], __] :> Fold["kvalReduce"[#2[[1]], #2[[2]], #1] &, valueTerm[body, binders], Reverse @ binders[r]],
	r : "UOP"["REDUCE", body_, "NUM"[1], __] :> Fold["kvalReduceMaximum"[#2[[1]], #2[[2]] - 1, #1] &, valueTerm[body, binders], Reverse @ binders[r]],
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

(* the form "kvalValue"[memory, e][env] computes to, with every address a natural literal;
   memory gives the elements written so far, {buffer, element} -> term, over m.  Sow's
   each access's buffer and element *)
computed[e_, env_, memory_, m_] := Replace[e, {
	"kvalConstant"[c_] :> c,
	"kvalLoad"[b_, i_] :> With[{a = indexValue[i, env]}, Sow[{b, a}, access]; Lookup[memory, Key[{b, a}], m[b][a]]],
	"kvalAdd"[x_, y_] :> "integerAddition"[computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalMultiply"[x_, y_] :> "integerMultiplication"[computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalWhere"[c_, x_, y_] :> If[indexValue[c, env] != 0, computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalReduce"[r_, n_, x_] :> Fold["integerAddition"[#1, #2] &, literal[0], Table[computed[x, Append[env, r -> v], memory, m], {v, 0, n - 1}]],
	"kvalLess"[x_, y_] :> "integerLessValue"[computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalSelect"[c_, x_, y_] :> "integerSelect"[computed[c, env, memory, m], computed[x, env, memory, m], computed[y, env, memory, m]],
	"kvalReduceMaximum"[r_, n_, x_] :> Fold["integerMaximum"[#1, #2] &, Table[computed[x, Append[env, r -> v], memory, m], {v, 0, n}]]
}]

(* the elements written once s has run *)
ran[s_, env_, memory_, m_] := Replace[s, {
	"kstmStore"[b_, i_, x_] :> With[{k = indexValue[i, env]}, Sow[{b, k}, access]; Append[memory, {b, k} -> computed[x, env, memory, m]]],
	"kstmLoop"[r_, n_, t_] :> Fold[ran[t, Append[env, r -> #2], #1, m] &, memory, Range[0, n - 1]],
	"kstmThen"[t_, u_] :> ran[u, env, ran[t, env, memory, m], m]
}]

(* a spec entry as an integer term in m; atom[t] is the term t itself *)
specTerm[e_, m_] := Replace[e, {
	KernelValueRead[b_Integer, k_Integer?NonNegative] :> m[b][k],
	n_Integer :> literal[n],
	x_Plus :> Fold["integerAddition"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	x_Times :> Fold["integerMultiplication"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	Power[x_, k_Integer?Positive] :> Fold["integerMultiplication"[#1, #2] &, ConstantArray[specTerm[x, m], k]],
	atom[t_] :> t,
	Ramp[x_] :> With[{t = specTerm[Expand[x], m]}, "integerSelect"["integerLessValue"[literal[0], t], t, literal[0]]],
	x_Max :> Fold["integerMaximum"[#1, #2] &, specTerm[Expand[#], m] & /@ List @@ x],
	_ :> Throw[Failure["SpecTerm", <|"Message" -> "The spec entry `Entry` is not a polynomial with integer coefficients in reads, Ramp and Max.",
		"Entry" -> ToString[Short[e, 3], InputForm]|>], kernelValue]
}]

zeroEnvironment = Function[{Typed[k, NonNegativeIntegers]}, "integerOfNatural"[0]]

finishedQ[p_TypeTheoryProof] := p["Goals"] === {}
finishedQ[_] := False

(* the expression whose specTerm the term t equals by "Ring" *)
expression[t_, m_] := Replace[t, {
	"integerOfNatural"[n_Integer] :> n,
	"integerNegation"[x_] :> - expression[x, m],
	"integerAddition"[x_, y_] :> expression[x, m] + expression[y, m],
	"integerMultiplication"[x_, y_] :> expression[x, m] expression[y, m],
	m[b_][k_Integer] :> KernelValueRead[b, k],
	_ :> atom[t]
}]

(* t with the polynomials inside its maxima, selects and comparisons in specTerm's form; Sow's
   each {polynomial, its form}, the inner ones first *)
normalized[t_, m_] := Replace[t, {
	(f : "integerAddition" | "integerMultiplication")[x_, y_] :> f[normalized[x, m], normalized[y, m]],
	(f : "integerMaximum")[x_, y_] :> f[normalizedArgument[x, m], normalizedArgument[y, m]],
	(f : "integerSelect" | "integerLessValue")[x__] :> f @@ (normalizedArgument[#, m] & /@ {x})
}]
normalizedArgument[t : "integerMaximum"[__], m_] := normalized[t, m]
normalizedArgument[t_, m_] := With[{n = normalized[t, m]}, With[{c = specTerm[Expand[expression[n, m]], m]}, If[c =!= n, Sow[{n, c}, normal]]; c]]

flatMaximum[t_] := t //. "integerMaximum"[x_, "integerMaximum"[y_, z_]] :> "integerMaximum"["integerMaximum"[x, y], z]

(* the tactics that take u == s to no goal; a "Rewrite" closes a goal whose sides it makes the same *)
equationTactics[u_, s_, m_] := Module[{n, rewrites, flat},
	{n, rewrites} = Reap[normalized[u, m], normal];
	rewrites = DeleteDuplicates @ Flatten[rewrites, 1];
	flat = flatMaximum[n];
	Join[{"Change"[u == s]},
		Join @@ MapIndexed[With[{h = Symbol["h" <> ToString[First[#2]]], a = #1[[1]], b = #1[[2]]}, {"Have"[h, a == b], "Ring", "Rewrite"[h]}] &, rewrites],
		If[flat === n, {}, {"RewriteRepeated"["integerMaximumAssociativity"]}],
		If[flat === s && (rewrites =!= {} || flat =!= n), {}, {"Ring"}]]
]

elementProof[env_, output_, k_, u_, s_] := With[{e = env, l = "kstmRun"["program"][m][zeroEnvironment][output][k], uu = u, ss = s,
		tactics = If[u === s, {"Introduce"[m], "Reflexivity"}, Prepend[equationTactics[u, s, m], "Introduce"[m]]]},
	TypeTheoryProof[ForAll[{Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Integers]}, l == ss], e, tactics]]

KernelValueProve[env_, kernels_List, output_, spec_List, numels_Association] := Catch[Module[
	{t0 = AbsoluteTime[], statements = KernelStatement @@@ kernels, program, penv, memory, accesses, elements = Range[0, Length[spec] - 1], proofs, checked},
	Scan[If[FailureQ[#], Throw[#, kernelValue]] &, statements];
	program = Fold["kstmThen"[#1, #2] &, statements];
	penv = With[{p = program}, TypeTheoryEnvironment[env, {TypeTheoryDefinition["program", Typed[p, "kstm"]]}]];
	If[Head[penv] =!= TypeTheoryEnvironment, Throw[penv, kernelValue]];
	{memory, accesses} = Reap[ran[program, <||>, <||>, m], access];
	proofs = Function[k, With[{u = Lookup[memory, Key[{output, k}], m[output][k]], s = specTerm[spec[[k + 1]], m]},
		MemoryConstrained[elementProof[penv, output, k, u, s], 2*10^9, $Aborted]]] /@ elements;
	If[MemberQ[proofs, $Aborted], Throw[Failure["Memory", <|"Message" -> "An element's proof ran out of memory."|>], kernelValue]];
	(* the kernel checks each finished proof as it declares it a theorem *)
	checked = TypeTheoryEnvironment[penv, MapIndexed[TypeTheoryTheorem["element" <> ToString[First[#2]], #1] &, Select[proofs, finishedQ]]];
	<|"Kernels" -> Length[kernels], "Elements" -> Length[spec], "Proved" -> Count[proofs, _?finishedQ],
		"InBounds" -> AllTrue[Union @ Flatten[accesses, 1], 0 <= #[[2]] < Lookup[numels, #[[1]], 0] &],
		"Checked" -> Head[checked] === TypeTheoryEnvironment, "Seconds" -> Round[AbsoluteTime[] - t0, 0.01],
		"Failed" -> Pick[elements, finishedQ /@ proofs, False]|>
], kernelValue]

End[]
EndPackage[]
