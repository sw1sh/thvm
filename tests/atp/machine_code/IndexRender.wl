(* ::Package:: *)

(* IndexRender.wl: translation validation of the address expressions thvm's renderers print, against the UOp nodes
   they print and against C's rules for integer arithmetic.

   tests/atp/probe_index_render.c writes, for every kernel of a set of programs, every address as its node table and
   as the C, CUDA and Metal text of rmu_emit_term. For each text, IndexRenderCheck

     parses it: the renderers parenthesize every operation, so the grammar is casts, the binary operators, ? :,
       integer literals, loop variables and /*INVALID*/0;
     erases the casts and compares the tree with the address's node tree ("Faithful");
     gives every subexpression an interval from the loop extents alone, by the bound rules of IndexRules.wl (th.b.*,
       proved in stage 1), and checks that each operation's exact result lies in the range of the type C computes it
       in, that each conversion keeps its value, that no divisor can be 0 and that & joins conditions ("Exact").

   Where both hold, C's evaluation of the text is defined at every point of the loop box and equals the exact value
   of the node, which stage 2 relates to the program (docs/research/machine_code.md). C's long is taken as 64 bits
   (LP64, as on Linux and macOS); Metal's long is 64 bits.

   Usage:

     IndexRenderReport[Get["probe.wl"]]   (* <|"Rows" -> {{target, addresses, operations, wide, faithful, exact}, ...},
                                              "Issues" -> {...}, "Mutants" -> {mutants, rejected}|> *) *)

BeginPackage["IndexRender`"]

IndexRenderParse::usage = "IndexRenderParse[text] is the expression tree of a rendered address."
IndexRenderCheck::usage = "IndexRenderCheck[kernel, {id, c, cuda, metal}] checks one address in the three targets."
IndexRenderMutants::usage = "IndexRenderMutants[kernels] is {mutants, rejected}: one-constant and one-operator mutants of every C text, and how many the faithfulness check rejects."
IndexRenderReport::usage = "IndexRenderReport[kernels] checks every address of a probe's output and counts the outcomes per target."

Begin["`Private`"]

(* type name -> {signed, bits} *)
$types = <|
	"int" -> {True, 32}, "long long" -> {True, 64}, "long" -> {True, 64},
	"unsigned int" -> {False, 32}, "uint" -> {False, 32}, "unsigned" -> {False, 32},
	"unsigned long long" -> {False, 64}, "unsigned long" -> {False, 64}, "ulong" -> {False, 64},
	"short" -> {True, 16}, "unsigned short" -> {False, 16}, "ushort" -> {False, 16},
	"signed char" -> {True, 8}, "char" -> {True, 8}, "unsigned char" -> {False, 8}, "uchar" -> {False, 8}
|>;
$typeWords = Union[Flatten[StringSplit /@ Keys[$types]]];
int = {True, 32};
uint = {False, 32};

typeRange[{True, b_}] := {-2^(b - 1), 2^(b - 1) - 1}
typeRange[{False, b_}] := {0, 2^b - 1}
fits[t_, lo_, hi_] := With[{r = typeRange[t]}, r[[1]] <= lo && hi <= r[[2]]]

(* integer promotion, then the usual arithmetic conversions (C11 6.3.1.1, 6.3.1.8) *)
promote[t : {_, b_}] := If[b < 32, int, t]
common[a_, b_] := Module[{x = promote[a], y = promote[b]},
	Which[
		x === y, x,
		x[[1]] === y[[1]], If[x[[2]] >= y[[2]], x, y],
		True, With[{u = If[x[[1]], y, x], s = If[x[[1]], x, y]},
			Which[u[[2]] >= s[[2]], u, s[[2]] > u[[2]], s, True, {False, s[[2]]}]]
	]]

(* ---- tokens and parse ---- *)

tokens[s_String] := StringCases[s, {
	"/*INVALID*/0" :> {"inv"},
	n : RegularExpression["-?[0-9]+[uUlL]*"] :> {"num", n},
	w : RegularExpression["[A-Za-z_][A-Za-z_0-9]*"] :> {"id", w},
	o : (">>" | "<<" | "==" | "!=" | "<=" | ">=") :> {"op", o},
	o : ("+" | "-" | "*" | "/" | "%" | "<" | ">" | "&" | "|" | "^") :> {"op", o},
	p : ("(" | ")" | "?" | ":" | "[" | "]") :> {p}
}]

(* a decimal literal's value and type: int, long or long long by value; with u, unsigned int or unsigned long *)
literal[n_String] := Module[{neg = StringStartsQ[n, "-"], digits, unsigned, v, t},
	digits = StringDelete[n, {"-", "u", "U", "l", "L"}];
	unsigned = StringContainsQ[n, "u" | "U"];
	v = FromDigits[digits];
	t = Which[
		unsigned, If[v < 2^32, uint, {False, 64}],
		v < 2^31, int,
		True, {True, 64}];
	{"num", If[neg, -v, v], t}
]

IndexRenderParse[text_String] := Module[{tk = tokens[text], i = 1, peek, take, expect, primary, inner, castAhead, tree},
	peek[] := If[i <= Length[tk], tk[[i]], {"eof"}];
	take[] := tk[[i++]];
	expect[x_] := If[peek[] === x, i++, Throw[Failure["Parse", <|"Text" -> text, "At" -> i, "Expected" -> x|>], "parse"]];
	(* "(" type words ")" *)
	castAhead[] := Module[{j = i + 1, words = {}},
		If[peek[] =!= {"("}, Return[None]];
		While[j <= Length[tk] && MatchQ[tk[[j]], {"id", w_ /; MemberQ[$typeWords, w]}], AppendTo[words, tk[[j, 2]]]; j++];
		If[words =!= {} && j <= Length[tk] && tk[[j]] === {")"} && KeyExistsQ[$types, StringRiffle[words]],
			{StringRiffle[words], j}, None]
	];
	primary[] := Module[{t = peek[], c},
		Which[
			t === {"inv"}, take[]; {"inv"},
			t[[1]] === "num", take[]; literal[t[[2]]],
			t[[1]] === "id",
				take[];
				If[peek[] === {"["}, take[]; With[{e = inner[]}, expect[{"]"}]; {"load", t[[2]], e}], {"var", t[[2]]}],
			t === {"("},
				c = castAhead[];
				If[c =!= None, i = c[[2]] + 1; {"cast", c[[1]], primary[]},
					take[]; With[{e = inner[]}, expect[{")"}]; e]],
			True, Throw[Failure["Parse", <|"Text" -> text, "At" -> i, "Token" -> t|>], "parse"]
		]
	];
	inner[] := Module[{e = primary[], op, b, tv, fv},
		If[MatchQ[peek[], {"op", _}], op = take[][[2]]; b = primary[]; e = {"bin", op, e, b}];
		If[peek[] === {"?"}, take[]; tv = primary[]; expect[{":"}]; fv = primary[]; e = {"sel", e, tv, fv}];
		e
	];
	Catch[
		tree = inner[];
		If[i <= Length[tk], Failure["Parse", <|"Text" -> text, "At" -> i, "Trailing" -> Take[tk, {i, Length[tk]}]|>], tree],
		"parse"]
]

(* ---- faithfulness: the tree with its casts erased against the node tree ---- *)

$opNames = <|"+" -> "IADD", "-" -> "ISUB", "*" -> "IMUL", "/" -> "IDIV", "%" -> "IMOD", "<" -> "ILT", "&" -> "IAND",
	"|" -> "IOR", "^" -> "IXOR", ">>" -> "ISHR", "<<" -> "ISHL"|>;

zeroQ[e_] := MatchQ[e, {"num", 0, _} | {"cast", _, {"num", 0, _}}]

erase[{"cast", _, x_}] := erase[x]
erase[{"num", v_, _}] := {"CONST", v}
erase[{"inv"}] := {"INVALID"}
erase[{"var", name_String}] := If[StringMatchQ[name, "a" ~~ DigitCharacter ..], {"RANGE", FromDigits[StringDrop[name, 1]]}, {"VAR", name}]
erase[{"load", name_, _}] := {"LOAD", name}
(* a guarded division, (b == 0 ? 0 : a / b) *)
erase[{"sel", {"bin", "==", b0_, z_?zeroQ}, z2_?zeroQ, {"bin", op : ("/" | "%"), a_, b1_}}] /; erase[b0] === erase[b1] :=
	{$opNames[op], erase[a], erase[b1]}
erase[{"bin", op_, a_, b_}] := {Lookup[$opNames, op, op], erase[a], erase[b]}
erase[{"sel", c_, t_, f_}] := {"IWHERE", erase[c], erase[t], erase[f]}

nodeTree[nodes_, id_] := Module[{n = nodes[id]},
	Switch[n[[1]],
		"CONST", {"CONST", n[[2]]},
		"RANGE", {"RANGE", n[[2]]},
		"INVALID", {"INVALID"},
		"IWHERE", {"IWHERE", nodeTree[nodes, n[[2]]], nodeTree[nodes, n[[3]]], nodeTree[nodes, n[[4]]]},
		"LEAF", {"LEAF", n[[2]]},
		_, {n[[1]], nodeTree[nodes, n[[2]]], nodeTree[nodes, n[[3]]]}
	]]

(* ---- C's evaluation: an interval and a type for every subexpression, and what makes it inexact ---- *)

issue[kind_, e_] := Sow[<|"Kind" -> kind, "At" -> e|>, "issue"]

(* the value range of x converted to t; an unrepresentable value wraps (unsigned) or is implementation-defined *)
convert[{lo_, hi_, from_}, t_, e_] := If[fits[t, lo, hi], {lo, hi, t}, issue["conversion", e]; Append[typeRange[t], t]]

result[{lo_, hi_}, t_, e_] := If[fits[t, lo, hi], {lo, hi, t},
	issue[If[t[[1]], "signed overflow", "unsigned wrap"], e]; Append[typeRange[t], t]]

corners[f_, {la_, ha_}, {lb_, hb_}] := MinMax[{f[la, lb], f[la, hb], f[ha, lb], f[ha, hb]}]

eval[box_, e : {"num", v_, t_}] := {v, v, t}
eval[box_, {"inv"}] := {0, 0, int}
eval[box_, e : {"var", name_}] := Which[
	KeyExistsQ[box, name], {0, box[name] - 1, uint},
	True, issue["unbound variable", e]; {0, 2^32 - 1, uint}]
eval[box_, e : {"load", _, x_}] := (eval[box, x]; issue["data-dependent", e]; {-2^31, 2^31 - 1, int})
eval[box_, e : {"cast", t_, x_}] := convert[eval[box, x], $types[t], e]
eval[box_, e : {"sel", c_, x_, y_}] := Module[{tx = eval[box, x], ty = eval[box, y], t, cx, cy},
	eval[box, c];
	t = common[tx[[3]], ty[[3]]];
	cx = convert[tx, t, e];
	cy = convert[ty, t, e];
	{Min[cx[[1]], cy[[1]]], Max[cx[[2]], cy[[2]]], t}
]
eval[box_, e : {"bin", op_, a_, b_}] := Module[{ta = eval[box, a], tb = eval[box, b], t, x, y, m},
	Switch[op,
		">>" | "<<",
			t = promote[ta[[3]]];
			If[ta[[1]] < 0 || tb[[1]] =!= tb[[2]] || !(0 <= tb[[1]] < t[[2]]), issue["shift", e]; Return[Append[typeRange[t], t]]];
			If[op === ">>", {BitShiftRight[ta[[1]], tb[[1]]], BitShiftRight[ta[[2]], tb[[1]]], t},
				result[{ta[[1]], ta[[2]]} 2^tb[[1]], t, e]],
		_,
			t = common[ta[[3]], tb[[3]]];
			x = convert[ta, t, e][[;; 2]]; y = convert[tb, t, e][[;; 2]];
			Switch[op,
				"+", result[x + y, t, e],
				"-", result[{x[[1]] - y[[2]], x[[2]] - y[[1]]}, t, e],
				"*", result[corners[Times, x, y], t, e],
				"/", If[y[[1]] <= 0 <= y[[2]], issue["divisor may be 0", e]; Append[typeRange[t], t],
					result[corners[IntegerPart[#1/#2] &, x, y], t, e]],
				"%", If[y[[1]] <= 0 <= y[[2]], issue["divisor may be 0", e]; Append[typeRange[t], t],
					m = Max[Abs[y]] - 1;
					Which[
						x[[1]] >= 0 && x[[2]] < Min[Abs[y]], {x[[1]], x[[2]], t},
						x[[1]] >= 0, {0, Min[x[[2]], m], t},
						x[[2]] <= 0, {Max[x[[1]], -m], 0, t},
						True, {Max[x[[1]], -m], Min[x[[2]], m], t}]],
				"<" | ">" | "==" | "!=" | "<=" | ">=", {0, 1, int},
				"&" | "|" | "^",
					If[!(0 <= x[[1]] && x[[2]] <= 1 && 0 <= y[[1]] && y[[2]] <= 1), issue["bitwise outside conditions", e]];
					Which[
						0 <= x[[1]] && x[[2]] <= 1 && 0 <= y[[1]] && y[[2]] <= 1, {0, 1, t},
						x[[1]] >= 0 && y[[1]] >= 0, {0, If[op === "&", Min[x[[2]], y[[2]]], 2^BitLength[Max[x[[2]], y[[2]]]] - 1], t},
						True, Append[typeRange[t], t]],
				_, issue["operator", e]; Append[typeRange[t], t]
			]
	]
]

(* the operations of a tree and how many compute in 64 bits *)
operations[e_] := Cases[e, {"bin", __}, {0, Infinity}]
wideCount[box_, e_] := Count[operations[e], o_ /; Quiet[Reap[eval[box, o]][[1, 3, 2]]] === 64]

checkText[box_, tree_, text_String] := Module[{p = IndexRenderParse[text], v, issues},
	If[FailureQ[p], Return[<|"Faithful" -> False, "Exact" -> False, "Issues" -> {<|"Kind" -> "parse", "At" -> p|>}, "Operations" -> 0, "Wide" -> 0|>]];
	{v, issues} = Reap[eval[box, p], "issue"];
	issues = Flatten[issues, 1];
	<|"Faithful" -> (erase[p] === tree), "Exact" -> issues === {}, "Issues" -> issues,
		"Operations" -> Length[operations[p]], "Wide" -> wideCount[box, p]|>
]

IndexRenderCheck[kernel_Association, {id_, texts__String}] := Module[{nodes, box, tree},
	nodes = Association[#[[1]] -> Rest[#] & /@ kernel["Nodes"]];
	box = Association[Cases[kernel["Nodes"], {_, "RANGE", ax_, ext_Integer} :> ("a" <> ToString[ax] -> ext)]];
	tree = nodeTree[nodes, id];
	AssociationThread[{"C", "CUDA", "Metal"}, checkText[box, tree, #] & /@ {texts}]
]

(* a constant one larger, or a + turned into -, in each address's C text: each mutant must stop being faithful *)
mutants[c_String] := DeleteCases[{
	StringReplace[c, RegularExpression["\\((int|long long|long)\\)\\((-?[0-9]+)\\)"] :> "(" <> "$1" <> ")(" <> ToString[ToExpression["$2"] + 1] <> ")", 1],
	StringReplace[c, " + " -> " - ", 1]}, c]

IndexRenderMutants[kernels_List] := Module[{all},
	all = Flatten[Table[
		With[{nodes = Association[#[[1]] -> Rest[#] & /@ k["Nodes"]]},
			Table[!(erase[IndexRenderParse[m]] === nodeTree[nodes, a[[1]]]), {m, mutants[a[[2]]]}]],
		{k, kernels}, {a, k["Addresses"]}]];
	{Length[all], Count[all, True]}
]

IndexRenderReport[kernels_List] := Module[{checks, rows, issues},
	checks = Flatten[Table[
		With[{c = IndexRenderCheck[k, a]}, <|"Program" -> k["Program"], "Kernel" -> k["Kernel"], "Text" -> a[[2]], "Check" -> c|>],
		{k, kernels}, {a, k["Addresses"]}]];
	rows = Table[
		{target, Length[checks], Total[#["Check", target, "Operations"] & /@ checks], Total[#["Check", target, "Wide"] & /@ checks],
			Count[checks, c_ /; c["Check", target, "Faithful"]], Count[checks, c_ /; c["Check", target, "Exact"]]},
		{target, {"C", "CUDA", "Metal"}}];
	issues = Flatten[Table[
		If[!c["Check", target, "Faithful"] || !c["Check", target, "Exact"],
			{<|"Target" -> target, "Program" -> c["Program"], "Kernel" -> c["Kernel"], "Faithful" -> c["Check", target, "Faithful"],
				"Kinds" -> Union[#["Kind"] & /@ c["Check", target, "Issues"]], "Text" -> c["Text"]|>}, {}],
		{c, checks}, {target, {"C", "CUDA", "Metal"}}]];
	<|"Rows" -> rows, "Issues" -> issues, "Mutants" -> IndexRenderMutants[kernels]|>
]

End[]

EndPackage[]
