(* KernelValue.wl - a thvm kernel's value in TypeTheory, and the proof that a kernel
   computes the Wolfram Language's value of its tensor program.

   "kval" is an inductive type of a kernel's values: an integer constant, a load
   from buffer b at a uop address, +, *, a select on an index condition (IWHERE,
   the form a padded load takes), and the sum of a value over a RANGE variable
   r < n.  "kvalValue"[m, e][g] is the exact value of e, an integer, where m[b][k]
   is element k of buffer b (buffer 0 is the output, buffer s + 1 the kernel's
   input slot s) and g gives each RANGE variable's value: a load reads m at its
   address's value, and a sum is "sumBelow" over the environments
   "envUpdate"[g, r, v] for v < n.  An address is a natural number: a negative one
   reads element 0, and KernelValueProve checks in the Wolfram Language that every
   load the kernel makes is in bounds.

   KernelValueTerm translates a kernel's STORE, as TTermExpr[TKernelStoreRoot[kid]]
   gives it, into an address (a uop term) and a value (a kval term).  OPT, a
   scheduling mark, is its operand; INVALID is 0, as the CPU walker evaluates it
   (src/backend/cpu/uop_walk.c).  A REDUCE sums over the axes it names and the
   inner halves of split reduce axes it folds, the walker's rule
   (uwalk_split_axes_init): a RANGE under an UNROLL or UPCAST OPT in a REDUCE's
   body that the store address does not use belongs to the REDUCE whose own axis
   it is added to, else to the innermost REDUCE that holds it.  The kernel's loop
   variables are the RANGEs no REDUCE sums.

   KernelValueProve proves, at each point of the loops (an environment g that
   gives each loop variable a value below its extent):

     address   "uopValue"[g, address] == k, by "Decide": the store writes
               output element k
     value     ForAll[m, "kvalValue"[m, value][g] == spec[[k + 1]]], by "Change"
               to the value's computed form (the sum unrolled, every address a
               literal), then "Ring": the stored value is the spec's element k

   and checks that the points' elements k are 0, 1, ..., N - 1, each once.  The
   spec is the Wolfram Language's value of the tensor program on symbolic arrays,
   a polynomial with integer coefficients in the reads m[b][k]; equal for every
   integer m, two such polynomials are equal as polynomials, so the kernel computes
   the program's exact value over any commutative ring (the real numbers
   included).  The rounding of f32 arithmetic is not modeled here
   (docs/research/rounding.md bounds it for sums).

   Usage, with TypeTheory and UOpCertificate.wl loaded:

     KernelValueProve[KernelValueEnvironment[], store, spec, numels] *)

BeginPackage["KernelValue`", {"WolframInstitute`TypeTheory`", "UOpCertificate`"}]

KernelValueDeclarations::usage = "KernelValueDeclarations is the list of TypeTheory declarations of the kval type and its value."
KernelValueEnvironment::usage = "KernelValueEnvironment[] is UOpEnvironment[] with KernelValueDeclarations."
KernelValueTerm::usage = "KernelValueTerm[store] is <|\"Address\" -> uop, \"Value\" -> kval, \"Loops\" -> {{axis, extent}, ...}, \"Output\" -> dims|> for a kernel's STORE expression, or a Failure naming the node it cannot translate."
KernelValueRead::usage = "KernelValueRead[b, k] is a symbolic read of element k of buffer b, the entries of a spec's symbolic arrays."
KernelValueProve::usage = "KernelValueProve[env, store, spec, numels] proves, at every point of the kernel's loops, that the store writes the point's output element k and that the value it stores is spec[[k + 1]], a polynomial in KernelValueRead[b, j]; numels gives each input buffer's element count."

Begin["`Private`"]

KernelValueDeclarations = ReleaseHold[Hold[{
	TypeTheoryInductiveType["kval", TypeUniverse[1], {
		"kvalConstant" -> ForAll[{Typed[c, Integers]}, "kval"],
		"kvalLoad" -> ForAll[{Typed[b, N0], Typed[i, "uop"]}, "kval"],
		"kvalAdd" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalMultiply" -> ForAll[{Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalWhere" -> ForAll[{Typed[c, "uop"], Typed[a, "kval"], Typed[b, "kval"]}, "kval"],
		"kvalReduce" -> ForAll[{Typed[r, N0], Typed[n, N0], Typed[a, "kval"]}, "kval"]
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
				e
			]],
		(N0 -> N0 -> Integers) -> "kval" -> (N0 -> Integers) -> Integers]]
}] /. N0 -> NonNegativeIntegers]

KernelValueEnvironment[] := KernelValueEnvironment[] = TypeTheoryEnvironment[UOpEnvironment[], KernelValueDeclarations]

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
	"UOP"["IWHERE", c_, x_, y_] :> "kvalWhere"[indexTerm[c], valueTerm[x, binders], valueTerm[y, binders]],
	"UOP"["INVALID", ___] :> "kvalConstant"[literal[0]],
	"UOP"["OPT", x_, __] :> valueTerm[x, binders],
	r : "UOP"["REDUCE", body_, "NUM"[0], __] :> Fold["kvalReduce"[#2[[1]], #2[[2]], #1] &, valueTerm[body, binders], Reverse @ binders[r]],
	_ :> untranslated[node]
}]

rangesIn[node_] := Union @ Cases[node, "UOP"["RANGE", "NUM"[a_Integer], _, "NUM"[e_Integer]] :> {a, e}, {0, Infinity}]
reducesIn[node_] := Cases[node, r : "UOP"["REDUCE", __] :> r, {0, Infinity}]
namedAxes["UOP"["REDUCE", _, _, _, axes___]] := Cases[{axes}, "NUM"[a_Integer] :> a]
(* the RANGEs under an UNROLL (0) or UPCAST (1) OPT *)
splitRangesIn[node_] := Union @ Cases[node, "UOP"["OPT", "UOP"["RANGE", "NUM"[a_Integer], __], "NUM"[0 | 1], _] :> a, {0, Infinity}]
(* red owns split axis a when an IADD in its body adds a's OPT to an operand holding one of red's axes *)
ownsSplit[red_, a_] := With[{own = namedAxes[red], opt = "UOP"["OPT", "UOP"["RANGE", "NUM"[a], __], __]},
	! FreeQ[red[[2]], "UOP"["IADD", x_, y_] /; (MatchQ[y, opt] && ! FreeQ[x, "UOP"["RANGE", "NUM"[Alternatives @@ own], __]]) ||
		(MatchQ[x, opt] && ! FreeQ[y, "UOP"["RANGE", "NUM"[Alternatives @@ own], __]])]]

(* each REDUCE's summed axes, {axis, extent}, named axes first *)
reduceBinders[store_] := Module[{reds = reducesIn[store[[4]]], extents = Association[Rule @@@ rangesIn[store]], addressAxes, split, owner},
	addressAxes = rangesIn[store[[3]]][[All, 1]];
	split = Complement[Union @@ (splitRangesIn[#[[2]]] & /@ reds), addressAxes];
	owner = Association @ Table[a -> SelectFirst[reds, ownsSplit[#, a] &,
		First[Select[reds, ! FreeQ[#[[2]], "UOP"["RANGE", "NUM"[a], __]] &], None]], {a, split}];
	Association @ Table[r -> ({#, extents[#]} & /@ DeleteDuplicates @ Join[namedAxes[r], Keys @ Select[owner, # === r &]]), {r, reds}]
]

(* reducesIn lists inner REDUCEs before the ones holding them *)
KernelValueTerm[store : "UOP"["STORE", buf_, addr_, value_]] := Catch[Module[{binders = reduceBinders[store], bound},
	Replace[SelectFirst[reducesIn[value], ! MatchQ[#, "UOP"["REDUCE", _, "NUM"[0], __]] &], r : "UOP"[__] :> untranslated[r]];
	bound = Union @ Flatten[Values[binders][[All, All, 1]]];
	<|"Address" -> indexTerm[addr], "Value" -> valueTerm[value, binders], "Loops" -> Select[rangesIn[store], ! MemberQ[bound, First[#]] &],
		"Output" -> {instance[buf], Cases[buf, "NUM"[d_Integer] :> d][[5 ;;]]}|>
], kernelValue]
KernelValueTerm[other_] := Failure["NotAStore", <|"Message" -> "`Node` is not a kernel's STORE.", "Node" -> ToString[Short[other, 3], InputForm]|>]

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

(* the form "kvalValue"[m, e][env] computes to, with every address a natural literal; Sow's
   each load's buffer and address *)
computed[e_, env_, m_] := Replace[e, {
	"kvalConstant"[c_] :> c,
	"kvalLoad"[b_, i_] :> With[{a = indexValue[i, env]}, Sow[{b, a}, load]; m[b][a]],
	"kvalAdd"[x_, y_] :> "integerAddition"[computed[x, env, m], computed[y, env, m]],
	"kvalMultiply"[x_, y_] :> "integerMultiplication"[computed[x, env, m], computed[y, env, m]],
	"kvalWhere"[c_, x_, y_] :> If[indexValue[c, env] != 0, computed[x, env, m], computed[y, env, m]],
	"kvalReduce"[r_, n_, x_] :> Fold["integerAddition"[#1, #2] &, literal[0], Table[computed[x, Append[env, r -> v], m], {v, 0, n - 1}]]
}]

(* a spec entry as an integer term in m *)
specTerm[e_, m_] := Replace[e, {
	KernelValueRead[b_Integer, k_Integer?NonNegative] :> m[b][k],
	n_Integer :> literal[n],
	x_Plus :> Fold["integerAddition"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	x_Times :> Fold["integerMultiplication"[#1, #2] &, specTerm[#, m] & /@ List @@ x],
	Power[x_, k_Integer?Positive] :> Fold["integerMultiplication"[#1, #2] &, ConstantArray[specTerm[x, m], k]],
	_ :> Throw[Failure["SpecTerm", <|"Message" -> "The spec entry `Entry` is not a polynomial with integer coefficients in reads.",
		"Entry" -> ToString[Short[e, 3], InputForm]|>], kernelValue]
}]

zeroEnvironment = Function[{Typed[k, NonNegativeIntegers]}, "integerOfNatural"[0]]
environmentTerm[point_] := Fold["envUpdate"[#1, #2[[1]], literal[#2[[2]]]] &, zeroEnvironment, point]

finishedQ[p_TypeTheoryProof] := p["Goals"] === {}
finishedQ[_] := False

pointProofs[env_, term_, point_, k_, spec_] := Module[{g = environmentTerm[point], loads, u, s, address, value},
	address = With[{e = env, st = "uopValue"[g, term["Address"]] == literal[k]}, TypeTheoryProof[st, e, {"Decide"}]];
	{u, loads} = Reap[computed[term["Value"], Association[Rule @@@ point], m], load];
	s = specTerm[spec, m];
	value = With[{e = env, l = "kvalValue"[m, term["Value"]][g], uu = u, ss = s,
			tactics = If[u === s, {"Introduce"[m], "Reflexivity"}, {"Introduce"[m], "Change"[u == s], "Ring"}]},
		TypeTheoryProof[ForAll[{Typed[m, NonNegativeIntegers -> NonNegativeIntegers -> Integers]}, l == ss], e, tactics]];
	<|"Point" -> point, "Element" -> k, "Address" -> address, "Value" -> value, "Loads" -> Union @ Flatten[loads, 1]|>
]

KernelValueProve[env_, store_, spec_List, numels_Association] := Catch[Module[
	{t0 = AbsoluteTime[], term = KernelValueTerm[store], points, rows, elements, outBounds, checked},
	If[FailureQ[term], Throw[term, kernelValue]];
	points = Tuples[Function[{loop}, Table[{loop[[1]], v}, {v, 0, loop[[2]] - 1}]] /@ term["Loops"]];
	elements = indexValue[term["Address"], Association[Rule @@@ #]] & /@ points;
	If[! MatchQ[elements, {___Integer?NonNegative}] || Max[elements] >= Length[spec],
		Throw[Failure["Address", <|"Message" -> "The store writes outside the spec's elements.", "Elements" -> elements|>], kernelValue]];
	rows = MapThread[MemoryConstrained[pointProofs[env, term, #1, #2, spec[[#2 + 1]]], 2*10^9, $Aborted] &, {points, elements}];
	If[MemberQ[rows, $Aborted], Throw[Failure["Memory", <|"Message" -> "A point's proof ran out of memory."|>], kernelValue]];
	outBounds = Select[Union @ Flatten[rows[[All, "Loads"]], 1], ! (0 <= #[[2]] < Lookup[numels, #[[1]], 0]) &];
	(* the kernel checks each finished proof as it declares it a theorem *)
	checked = TypeTheoryEnvironment[env, Flatten @ MapIndexed[
		{TypeTheoryTheorem["address" <> ToString[First[#2]], #1["Address"]], TypeTheoryTheorem["value" <> ToString[First[#2]], #1["Value"]]} &,
		Select[rows, finishedQ[#Address] && finishedQ[#Value] &]]];
	<|"Points" -> Length[points], "Loops" -> term["Loops"],
		"Addresses" -> Count[rows, r_ /; finishedQ[r["Address"]]], "Values" -> Count[rows, r_ /; finishedQ[r["Value"]]],
		"Covered" -> Sort[elements] === Range[0, Length[spec] - 1], "InBounds" -> outBounds === {},
		"Checked" -> Head[checked] === TypeTheoryEnvironment, "Seconds" -> Round[AbsoluteTime[] - t0, 0.01],
		"Failed" -> Select[rows, ! (finishedQ[#Address] && finishedQ[#Value]) &][[All, {"Point", "Element"}]]|>
], kernelValue]

End[]
EndPackage[]
