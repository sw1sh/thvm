(* IndexRulesCheck.wl - the rules of IndexRules.wl as proof problems, and their
   decision inside the Wolfram Language.

   A rule becomes a tree ({"add", a, b}, {"div", "floor", a, b}, ...), then:

     IndexRuleProblems[rule]   the rule itself and grid instances of it (its
                               constants fixed to small values, which leaves
                               linear integer arithmetic)
     IndexRuleTPTP[p, style]   TPTP typed arithmetic (TFA); style "Builtin" uses
                               $quotient_f/$remainder_f (floor) or _t
                               (truncation), "Axioms" uninterpreted functions
                               with their defining axioms
     IndexRuleCheck[p, mode]   the WL verdict: FindInstance over the integers
                               (each division a quotient and remainder variable
                               with their defining constraints) for "Z", "C"
                               and "W"; SatisfiabilityInstances over a
                               bit-blasted form ("Bits", 32 bits for thvm, 64
                               for tinygrad) for rules with bitwise operators;
                               an exact search near 2^53 ("Float") for rules
                               that round through a double

   A problem states: the hypotheses, plus "every divisor of the left side is
   nonzero", imply "every divisor of the right side is nonzero" and LHS == RHS.
   "Z" reads the integers as unbounded.  "C" is thvm's rendered C int: every
   variable is an int32, every runtime +, -, *, / and % of the left side fits
   in int32 (C leaves the rest undefined), and those of the right side must fit
   too.  "W" wraps every runtime operation to int32, as two's-complement
   hardware does, so a rule refuted in "C" but proved in "W" only adds an
   overflow that the hardware computes through.  In "C" and "W" the hypotheses
   are exact (the simplifier's i64 checks) and iconst[e] wraps e to int32 as
   uop_iconst does. *)

BeginPackage["IndexRulesCheck`", {"IndexRules`"}]

IndexRuleProblems::usage = "IndexRuleProblems[rule] gives the problems of a rule Association: the rule and its grid instances."
IndexRuleTPTP::usage = "IndexRuleTPTP[problem, \"Builtin\" | \"Axioms\"] gives the TPTP TFA text of a problem."
IndexRuleCheck::usage = "IndexRuleCheck[problem, mode] decides a problem inside the Wolfram Language; mode is \"Z\", \"C\", \"W\", \"Bits\" or \"Float\"."
IndexRuleModes::usage = "IndexRuleModes[problem] gives the modes IndexRuleCheck applies to a problem."
IndexRuleTPTPQ::usage = "IndexRuleTPTPQ[problem] is True when the problem has a TPTP form."

Begin["`Private`"]

(* ---------------------------------------------------------------- held expressions to trees *)

SetAttributes[tr, HoldAllComplete]

cmpName = <|Less -> "lt", LessEqual -> "le", Greater -> "gt", GreaterEqual -> "ge", Equal -> "eq", Unequal -> "ne"|>

trList[h_Hold] := List @@ (tr /@ h)

tr[n_Integer] := {"num", n}
tr[True] := {"true"}
tr[False] := {"false"}
tr[s_Symbol] := {"var", SymbolName[Unevaluated[s]]}
tr[Plus[a_]] := tr[a]
tr[Plus[a__, Times[-1, b_]]] := {"sub", tr[Plus[a]], tr[b]}
tr[Plus[a__, b_]] := {"add", tr[Plus[a]], tr[b]}
tr[Times[-1, a_]] := {"neg", tr[a]}
tr[Times[a_]] := tr[a]
tr[Times[a__, b_]] := {"mul", tr[Times[a]], tr[b]}
tr[Quotient[a_, b_]] := {"div", "floor", tr[a], tr[b]}
tr[Mod[a_, b_]] := {"mod", "floor", tr[a], tr[b]}
tr[cdiv[a_, b_]] := {"div", "trunc", tr[a], tr[b]}
tr[cmod[a_, b_]] := {"mod", "trunc", tr[a], tr[b]}
tr[ceilq[a_, b_]] := {"neg", {"div", "floor", {"neg", tr[a]}, tr[b]}}
tr[pyceil[a_, b_]] := {"pyceil", tr[a], tr[b]}
tr[pyfloor[a_, b_]] := {"pyfloor", tr[a], tr[b]}
tr[iconst[a_]] := {"host", tr[a]}
tr[If[c_, t_, f_]] := {"ite", tr[c], tr[t], tr[f]}
tr[where[c_, t_, f_]] := {"ite", {"ne", tr[c], {"num", 0}}, tr[t], tr[f]}
tr[Max[a__]] := {"max", trList[Hold[a]]}
tr[Min[a__]] := {"min", trList[Hold[a]]}
tr[Abs[a_]] := {"abs", tr[a]}
tr[(h : Less | LessEqual | Greater | GreaterEqual | Equal | Unequal)[a_, b_]] := {cmpName[h], tr[a], tr[b]}
tr[(h : Less | LessEqual | Greater | GreaterEqual | Equal | Unequal)[a_, b_, c__]] := {"and", {tr[h[a, b]], tr[h[b, c]]}}
tr[Inequality[a_, op_, b_]] := tr[op[a, b]]
tr[Inequality[a_, op_, b_, rest__]] := {"and", {tr[op[a, b]], tr[Inequality[b, rest]]}}
tr[And[a__]] := {"and", trList[Hold[a]]}
tr[Or[a__]] := {"or", trList[Hold[a]]}
tr[Not[a_]] := {"not", tr[a]}
tr[Implies[a_, b_]] := {"or", {{"not", tr[a]}, tr[b]}}
tr[BitAnd[a_, b_]] := {"band", tr[a], tr[b]}
tr[BitOr[a_, b_]] := {"bor", tr[a], tr[b]}
tr[BitXor[a_, b_]] := {"bxor", tr[a], tr[b]}
tr[BitNot[a_]] := {"bnot", tr[a]}
tr[BitShiftRight[a_, b_]] := {"shr", tr[a], tr[b]}
tr[BitShiftLeft[a_, b_]] := {"shl", tr[a], tr[b]}
tr[(f : F | G)[a_]] := {"app", SymbolName[Unevaluated[f]], tr[a]}
tr[e_] := Throw[Failure["Unparsed", <|"MessageTemplate" -> "no tree form for `1`", "MessageParameters" -> {HoldForm[e]}|>], "tree"]

held[rule_, key_] := Extract[rule, Key[key], Hold]

boolOps = {"lt", "le", "gt", "ge", "eq", "ne", "and", "or", "not", "iff", "true", "false", "bvar"}

boolQ[t_List] := MemberQ[boolOps, First[t]]

divisorsOf[t_] := Join[
    Cases[t, {"div" | "mod", _String, _, d_} :> d, {0, Infinity}],
    Cases[t, {"pyceil" | "pyfloor", _, d_} :> d, {0, Infinity}]
]

varsOf[t_] := Union[Cases[t, {"var", n_String} :> n, {0, Infinity}]]

nz[d_] := {"ne", d, {"num", 0}}

(* The trees of a rule: hypotheses, the conclusion, the definedness conditions. *)
ruleTrees[rule_Association] := Catch[Block[{
    bools = Lookup[rule, "Booleans", {}],
    fix, hyps, lhs, rhs, concl, lhsDivs, rhsDivs
},
    fix = ReplaceAll[{"var", n_String} /; MemberQ[bools, n] :> {"bvar", n}];
    hyps = If[KeyExistsQ[rule, "Hypotheses"], fix /@ Replace[held[rule, "Hypotheses"], Hold[{hs___}] :> trList[Hold[hs]]], {}];
    If[ KeyExistsQ[rule, "Conclusion"],
        lhs = rhs = None;
        concl = fix[tr @@ held[rule, "Conclusion"]];
        lhsDivs = divisorsOf[concl];
        rhsDivs = {}
        ,
        lhs = fix[tr @@ held[rule, "LHS"]];
        rhs = fix[tr @@ held[rule, "RHS"]];
        concl = If[boolQ[lhs], {"iff", lhs, rhs}, {"eq", lhs, rhs}];
        lhsDivs = divisorsOf[lhs];
        rhsDivs = Complement[divisorsOf[rhs], lhsDivs]
    ];
    <|
        "Hyps" -> hyps,
        "Defs" -> nz /@ Join[divisorsOf[hyps], lhsDivs],
        "RDefs" -> nz /@ rhsDivs,
        "LHS" -> lhs, "RHS" -> rhs, "Concl" -> concl,
        "Bools" -> bools
    |>
], "tree"]

(* ---------------------------------------------------------------- numeric evaluation *)

cdivN[a_, b_] := Sign[a] Sign[b] Quotient[Abs[a], Abs[b]]

evalT[t_, env_] := Replace[t, {
    {"num", n_} :> n,
    {"var", n_} :> env[n],
    {"true"} :> True,
    {"false"} :> False,
    {"neg", a_} :> -evalT[a, env],
    {"add", a_, b_} :> evalT[a, env] + evalT[b, env],
    {"sub", a_, b_} :> evalT[a, env] - evalT[b, env],
    {"mul", a_, b_} :> evalT[a, env] evalT[b, env],
    {"band", a_, b_} :> BitAnd[evalT[a, env], evalT[b, env]],
    {"bor", a_, b_} :> BitOr[evalT[a, env], evalT[b, env]],
    {"bxor", a_, b_} :> BitXor[evalT[a, env], evalT[b, env]],
    {"bnot", a_} :> BitNot[evalT[a, env]],
    {"shl", a_, b_} :> evalT[a, env] 2^evalT[b, env],
    {"shr", a_, b_} :> Floor[evalT[a, env] / 2^evalT[b, env]],
    {"div" | "mod", sem_, a_, b_} :> Block[{x = evalT[a, env], y = evalT[b, env], q},
        If[y == 0, Throw[Missing["Undefined"], "undef"]];
        q = If[sem === "floor", Quotient[x, y], cdivN[x, y]];
        If[First[t] === "div", q, x - y q]
    ],
    {"pyceil", a_, b_} :> Ceiling[SetPrecision[N[evalT[a, env] / evalT[b, env]], Infinity]],
    {"pyfloor", a_, b_} :> Floor[SetPrecision[N[evalT[a, env] / evalT[b, env]], Infinity]],
    {"min", l_} :> Min[evalT[#, env] & /@ l],
    {"max", l_} :> Max[evalT[#, env] & /@ l],
    {"abs", a_} :> Abs[evalT[a, env]],
    {"host", a_} :> evalT[a, env],
    {"ite", c_, a_, b_} :> If[TrueQ[evalT[c, env]], evalT[a, env], evalT[b, env]],
    {"lt", a_, b_} :> evalT[a, env] < evalT[b, env],
    {"le", a_, b_} :> evalT[a, env] <= evalT[b, env],
    {"gt", a_, b_} :> evalT[a, env] > evalT[b, env],
    {"ge", a_, b_} :> evalT[a, env] >= evalT[b, env],
    {"eq", a_, b_} :> evalT[a, env] == evalT[b, env],
    {"ne", a_, b_} :> evalT[a, env] != evalT[b, env],
    {"and", l_} :> AllTrue[l, TrueQ[evalT[#, env]] &],
    {"or", l_} :> AnyTrue[l, TrueQ[evalT[#, env]] &],
    {"not", a_} :> ! TrueQ[evalT[a, env]],
    {"iff", a_, b_} :> TrueQ[evalT[a, env]] === TrueQ[evalT[b, env]]
}]

(* The value of a variable-free arithmetic term, or None. *)
numT[t_] := If[ FreeQ[t, {"var" | "bvar" | "app" | "host" | "pyceil" | "pyfloor", ___}],
    Catch[Replace[evalT[t, <||>], Except[_Integer] -> None], "undef", None &],
    None
]

(* ---------------------------------------------------------------- problems: the rule and grid instances *)

substT[t_, env_] := ReplaceAll[t, {"var", n_String} /; KeyExistsQ[env, n] :> {"num", env[n]}]

(* Hypotheses v == number (either way round) fix v; substitute until none is left. *)
foldT[t_] := ReplaceAll[t, s : {"add" | "sub" | "mul" | "neg" | "div" | "mod", ___} /; IntegerQ[numT[s]] :> {"num", numT[s]}]

propagate[p_] := FixedPoint[
    Function[q0, Block[{q = mapTrees[q0, foldT], fixed},
        fixed = Association @ Cases[q["Hyps"],
        {"eq", {"var", v_}, {"num", n_}} | {"eq", {"num", n_}, {"var", v_}} :> (v -> n)];
        If[fixed === <||>, q, Join[mapTrees[q, substT[#, fixed] &], <|"Instance" -> Join[q["Instance"], fixed]|>]]
    ]],
    p
]

mapTrees[p_, f_] := Join[p, <|
    "Hyps" -> f /@ p["Hyps"], "Defs" -> f /@ p["Defs"], "RDefs" -> f /@ p["RDefs"],
    "LHS" -> If[p["LHS"] === None, None, f[p["LHS"]]], "RHS" -> If[p["RHS"] === None, None, f[p["RHS"]]],
    "Concl" -> f[p["Concl"]]
|>]

constPool = {-6, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 6, 8, 12}

gridEnvs[p_, consts_List, limit_ : 3] := Block[{only, tuples, ok},
    only = Select[Join[p["Hyps"], p["Defs"]], SubsetQ[consts, varsOf[#]] &];
    tuples = If[ Length[constPool]^Length[consts] <= 40000,
        Tuples[constPool, Length[consts]],
        BlockRandom[RandomChoice[constPool, {40000, Length[consts]}], RandomSeeding -> 1]
    ];
    ok = Select[AssociationThread[consts, #] & /@ tuples,
        Function[env, Catch[AllTrue[only, TrueQ[evalT[#, env]] &], "undef", False &]]];
    If[Length[ok] <= limit, ok, ok[[Round[Range[limit] (Length[ok] / (limit + 1))]]]]
]

(* Edge instances of a thvm rule: constants near the int32 limits for which
   some constant the rule folds on the host (iconst) falls outside int32, the
   case uop_iconst truncates. *)
edgePool = {-2^31, -2^30, -65536, -3, -1, 1, 2, 3, 46341, 65536, 2^30, 2^31 - 1}

edgeEnvs[p_, consts_List, limit_ : 3] := Block[{only, hosts, ok},
    only = Select[Join[p["Hyps"], p["Defs"]], SubsetQ[consts, varsOf[#]] &];
    hosts = Cases[{p["LHS"], p["RHS"]}, {"host", e_} :> e, {0, Infinity}];
    If[hosts === {} || Length[edgePool]^Length[consts] > 40000, Return[{}]];
    ok = Select[AssociationThread[consts, #] & /@ Tuples[edgePool, Length[consts]],
        Function[env, Catch[AllTrue[only, TrueQ[evalT[#, env]] &], "undef", False &] &&
            AnyTrue[hosts, With[{v = numT[substT[#, env]]}, IntegerQ[v] && ! inRange[v]] &]]];
    If[Length[ok] <= limit, ok, ok[[Round[Range[limit] (Length[ok] / (limit + 1))]]]]
]

(* A runtime CONST is an int32: an instance whose left side holds a larger
   number is no program. *)
int32ProgramQ[p_] := AllTrue[Cases[p["LHS"], {"num", n_} :> n, {0, Infinity}], inRange]

instances[base_, envs_, tag_] := Select[MapIndexed[
    Function[{env, i}, propagate[Join[mapTrees[base, substT[#, env] &],
        <|"Name" -> base["Name"] <> tag <> ToString[First[i]], "Instance" -> env|>]]],
    envs
], int32ProgramQ]

IndexRuleProblems[rule_Association] := Block[{t = ruleTrees[rule], base, consts},
    If[FailureQ[t], Return[{<|"Name" -> rule["ID"], "Rule" -> rule, "Failure" -> t|>}]];
    base = Join[t, <|"Name" -> rule["ID"], "Rule" -> rule, "Instance" -> <||>|>];
    consts = Lookup[rule, "Constants", {}];
    Join[{base},
        If[consts === {}, {}, instances[base, gridEnvs[base, consts], ".g"]],
        If[consts === {} || ! StringStartsQ[rule["ID"], "th."], {}, instances[base, edgeEnvs[base, consts], ".e"]]
    ]
]

thvmQ[p_] := StringStartsQ[p["Rule"]["ID"], "th."]

bitwiseQ[p_] := ! FreeQ[{p["Hyps"], p["Concl"]}, {"band" | "bor" | "bxor" | "bnot" | "shl" | "shr", ___}]

floatModelQ[p_] := ! FreeQ[p["Concl"], {"pyceil" | "pyfloor", ___}]

IndexRuleTPTPQ[p_] := ! KeyExistsQ[p, "Failure"] && ! bitwiseQ[p] && ! floatModelQ[p]

IndexRuleModes[p_] := Which[
    KeyExistsQ[p, "Failure"], {},
    floatModelQ[p], {"Float"},
    bitwiseQ[p], {"Bits"},
    thvmQ[p] && p["LHS"] =!= None, {"Z", "C", "W"},
    True, {"Z"}
]

(* ---------------------------------------------------------------- TPTP TFA *)

liftIte[f_] := Replace[f, {
    {op : "and" | "or", l_} :> {op, liftIte /@ l},
    {"not", a_} :> {"not", liftIte[a]},
    {"iff", a_, b_} :> {"iff", liftIte[a], liftIte[b]},
    atom_ :> Block[{x = FirstCase[atom, s : {"ite" | "min" | "max" | "abs", ___} /; ! boolQ[s], None, {0, Infinity}], c, t, e},
        Switch[x,
            None, atom,
            (* P(min(l)) is: for some i, l[i] <= every l[j] and P(l[i]) *)
            {"min" | "max", _}, {"or", Function[li, {"and", Append[
                {If[First[x] === "min", "le", "ge"], li, #} & /@ DeleteCases[Last[x], li],
                liftIte[atom /. x -> li]
            ]}] /@ DeleteDuplicates[Last[x]]},
            _,
            {c, t, e} = Rest[toIte[x]];
            {"and", {{"or", {liftIte[{"not", c}], liftIte[atom /. x -> t]}}, {"or", {liftIte[c], liftIte[atom /. x -> e]}}}}
        ]
    ]
}]

toIte[x_] := Replace[x, {
    {"ite", c_, t_, e_} :> x,
    {"abs", a_} :> {"ite", {"ge", a, {"num", 0}}, a, {"neg", a}},
    {op : "min" | "max", l_} :> Fold[{"ite", {If[op === "min", "le", "ge"], #1, #2}, #1, #2} &, l]
}]

tptpAxioms = <|
    "floor" -> "tff(qf_type, type, qf: ($int * $int) > $int).
tff(rf_type, type, rf: ($int * $int) > $int).
tff(qf_def, axiom, ![X: $int, Y: $int]: (Y != 0 => X = $sum($product(Y, qf(X, Y)), rf(X, Y)))).
tff(rf_pos, axiom, ![X: $int, Y: $int]: ($greater(Y, 0) => ($lesseq(0, rf(X, Y)) & $less(rf(X, Y), Y)))).
tff(rf_neg, axiom, ![X: $int, Y: $int]: ($less(Y, 0) => ($less(Y, rf(X, Y)) & $lesseq(rf(X, Y), 0)))).",
    "trunc" -> "tff(qt_type, type, qt: ($int * $int) > $int).
tff(rt_type, type, rt: ($int * $int) > $int).
tff(qt_def, axiom, ![X: $int, Y: $int]: (Y != 0 => X = $sum($product(Y, qt(X, Y)), rt(X, Y)))).
tff(rt_pp, axiom, ![X: $int, Y: $int]: (($greatereq(X, 0) & $greater(Y, 0)) => ($lesseq(0, rt(X, Y)) & $less(rt(X, Y), Y)))).
tff(rt_pn, axiom, ![X: $int, Y: $int]: (($greatereq(X, 0) & $less(Y, 0)) => ($lesseq(0, rt(X, Y)) & $less(rt(X, Y), $uminus(Y))))).
tff(rt_np, axiom, ![X: $int, Y: $int]: (($less(X, 0) & $greater(Y, 0)) => ($less($uminus(Y), rt(X, Y)) & $lesseq(rt(X, Y), 0)))).
tff(rt_nn, axiom, ![X: $int, Y: $int]: (($less(X, 0) & $less(Y, 0)) => ($less(Y, rt(X, Y)) & $lesseq(rt(X, Y), 0))))."
|>

tptpT[t_, builtin_] := Replace[t, {
    {"num", n_} :> ToString[n],
    {"var", n_} :> "V" <> n,
    {"neg", a_} :> "$uminus(" <> tptpT[a, builtin] <> ")",
    {op : "add" | "sub" | "mul", a_, b_} :> Lookup[<|"add" -> "$sum", "sub" -> "$difference", "mul" -> "$product"|>, op] <>
        "(" <> tptpT[a, builtin] <> ", " <> tptpT[b, builtin] <> ")",
    {op : "div" | "mod", sem_, a_, b_} :> Block[{s = If[sem === "floor", "f", "t"]},
        If[builtin, If[op === "div", "$quotient_", "$remainder_"] <> s, If[op === "div", "q", "r"] <> s] <>
            "(" <> tptpT[a, builtin] <> ", " <> tptpT[b, builtin] <> ")"
    ],
    {"host", a_} :> tptpT[a, builtin],
    {"app", f_, a_} :> "f_" <> f <> "(" <> tptpT[a, builtin] <> ")",
    other_ :> Throw[other, "tptp"]
}]

tptpF[t_, builtin_] := Replace[t, {
    {"true"} :> "$true",
    {"false"} :> "$false",
    {"bvar", n_} :> "p_" <> n,
    {op : "lt" | "le" | "gt" | "ge", a_, b_} :> Lookup[<|"lt" -> "$less", "le" -> "$lesseq", "gt" -> "$greater", "ge" -> "$greatereq"|>, op] <>
        "(" <> tptpT[a, builtin] <> ", " <> tptpT[b, builtin] <> ")",
    {"eq", a_, b_} :> tptpT[a, builtin] <> " = " <> tptpT[b, builtin],
    {"ne", a_, b_} :> tptpT[a, builtin] <> " != " <> tptpT[b, builtin],
    {"and", {}} :> "$true",
    {"or", {}} :> "$false",
    {"and" | "or", {a_}} :> tptpF[a, builtin],
    {op : "and" | "or", l_} :> "(" <> StringRiffle[tptpF[#, builtin] & /@ l, If[op === "and", " & ", " | "]] <> ")",
    {"not", a_} :> "~(" <> tptpF[a, builtin] <> ")",
    {"iff", a_, b_} :> "(" <> tptpF[a, builtin] <> " <=> " <> tptpF[b, builtin] <> ")",
    other_ :> Throw[other, "tptp"]
}]

assumption[p_] := {"and", Join[p["Hyps"], p["Defs"]]}

goal[p_] := {"and", Append[p["RDefs"], p["Concl"]]}

IndexRuleTPTP[p_, style_String] := Catch[tptpProblem[p, style], "tptp",
    Failure["NoTPTP", <|"MessageTemplate" -> "`1`: no TPTP form for `2`", "MessageParameters" -> {p["Name"], #1}|>] &]

tptpProblem[p_, style_String] := Block[{
    builtin = style === "Builtin",
    body = liftIte[{"or", {{"not", assumption[p]}, goal[p]}}],
    vars, sems, funs
},
    vars = varsOf[{p["Hyps"], p["Defs"], p["RDefs"], p["Concl"]}];
    sems = Union[Cases[body, {"div" | "mod", s_String, _, _} :> s, {0, Infinity}]];
    funs = Union[Cases[body, {"app", f_, _} :> f, {0, Infinity}]];
    StringRiffle[Flatten[{
        "% " <> p["Name"] <> "  " <> p["Rule"]["Source"] <> "  (" <> ToLowerCase[p["Rule"]["Division"]] <> " division, " <>
            If[builtin, "TPTP built-in division", "axiomatized division"] <> ")",
        If[KeyExistsQ[p["Rule"], "Note"], "% " <> p["Rule"]["Note"], {}],
        If[p["Instance"] =!= <||>, "% instance " <> ToString[Normal[p["Instance"]], InputForm], {}],
        If[builtin, {}, tptpAxioms /@ sems],
        "tff(p_" <> # <> "_type, type, p_" <> # <> ": $o)." & /@ p["Bools"],
        "tff(f_" <> # <> "_type, type, f_" <> # <> ": $int > $int)." & /@ funs,
        "tff(rule, conjecture, " <> If[vars === {}, "", "![" <> StringRiffle[("V" <> # <> ": $int") & /@ vars, ", "] <> "]: "] <>
            tptpF[body, builtin] <> ")."
    }], "\n"] <> "\n"
]

(* ---------------------------------------------------------------- the integer decision: FindInstance *)

$int32 = {-2^31, 2^31 - 1}

inRange[v_] := $int32[[1]] <= v <= $int32[[2]]

(* wlT gives the integer value of a term; definitions of the auxiliary
   variables are sown with tag "def", the auxiliary variables with "aux", and
   in C mode the range constraint of each runtime operation with "range". *)
(* One value per subterm (memo, which checkZC localizes), so a shared subterm
   gets one set of auxiliary variables; its range constraints are sown again
   at every occurrence, because an occurrence under a where only constrains
   inputs that select it. *)
wlT[t_, ctx_] := With[{k = {t, ctx["host"], ctx["mode"]}},
    If[ KeyExistsQ[memo, k],
        Scan[Sow[#, "range"] &, memo[k][[2]]]; memo[k][[1]],
        Block[{v, rs},
            {v, rs} = Reap[wlT0[t, ctx], "range"];
            rs = Flatten[rs];
            memo[k] = {v, rs};
            Scan[Sow[#, "range"] &, rs];
            v
        ]
    ]
]

wlAny[t_, ctx_] := If[boolQ[t], wlF[t, ctx], wlT[t, ctx]]

auxVar[name_] := With[{v = Unique["IndexRulesCheck`Private`A" <> name]}, Sow[v, "aux"]; v]

(* The value of a runtime operation: in "C" it must fit in int32 (sown with
   tag "range"), in "W" it wraps as two's-complement hardware does. *)
ranged[v_, ctx_] := Which[
    ctx["host"], v,
    ctx["mode"] === "C", Sow[inRange[v], "range"]; v,
    ctx["mode"] === "W", wrap32[v],
    True, v
]

wrap32[v_Integer] := Mod[v + 2^31, 2^32] - 2^31

wrap32[v_] := Block[{w = auxVar["w"], k = auxVar["k"]}, Sow[v == w + 2^32 k && inRange[w], "def"]; w]

wlT0[t_, ctx_] := Replace[t, {
    {"num", n_} :> n,
    {"var", n_} :> ctx["var"][n],
    {"neg", a_} :> ranged[-wlT[a, ctx], ctx],
    {"add", a_, b_} :> ranged[wlT[a, ctx] + wlT[b, ctx], ctx],
    {"sub", a_, b_} :> ranged[wlT[a, ctx] - wlT[b, ctx], ctx],
    {"mul", a_, b_} :> ranged[wlT[a, ctx] wlT[b, ctx], ctx],
    {op : "div" | "mod", sem_, a_, b_} /; IntegerQ[numT[a]] && IntegerQ[numT[b]] && numT[b] != 0 :>
        ranged[evalT[t, <||>], ctx],
    {op : "div" | "mod", sem_, a_, b_} :> Block[{x = wlT[a, ctx], y = wlT[b, ctx], q = auxVar["q"], r = auxVar["r"]},
        Sow[y == 0 || (x == y q + r && If[ sem === "floor",
            (y > 0 && 0 <= r && r < y) || (y < 0 && y < r && r <= 0),
            (x >= 0 && 0 <= r && (r < y || r < -y)) || (x < 0 && r <= 0 && (-y < r || y < r))
        ]), "def"];
        ranged[If[op === "div", q, r], ctx]
    ],
    {"host", a_} :> Block[{v = wlT[a, Append[ctx, "host" -> True]], w, k},
        If[MemberQ[{"C", "W"}, ctx["mode"]], wrap32[v], v]
    ],
    {"ite", c_, a_, b_} :> Block[{v = auxVar["v"], cf = wlF[c, ctx], va, vb, ra, rb},
        {va, ra} = Reap[wlT[a, ctx], "range"];
        {vb, rb} = Reap[wlT[b, ctx], "range"];
        Sow[Implies[cf, And @@ Flatten[ra]] && Implies[! cf, And @@ Flatten[rb]], "range"];
        Sow[(cf && v == va) || (! cf && v == vb), "def"];
        v
    ],
    {op : "min" | "max", l_} :> wlT[toIte[t], ctx],
    {"abs", a_} :> wlT[toIte[t], ctx],
    {"app", f_, a_} :> Block[{v = auxVar[f], arg = wlT[a, ctx]},
        Sow[{f, arg, v}, "app"];
        v
    ],
    {"pyceil" | "pyfloor", a_, b_} :> Block[{x = wlT[a, ctx], y = wlT[b, ctx]},
        If[ IntegerQ[x] && IntegerQ[y],
            If[First[t] === "pyceil", Ceiling, Floor][SetPrecision[N[x / y], Infinity]],
            Throw["float model needs numeric arguments", "unsupported"]
        ]
    ],
    other_ :> Throw[other, "unsupported"]
}]

wlF[t_, ctx_] := Replace[t, {
    {"true"} :> True,
    {"false"} :> False,
    {"bvar", n_} :> ctx["var"]["bool$" <> n] == 1,
    {"lt", a_, b_} :> wlT[a, ctx] < wlT[b, ctx],
    {"le", a_, b_} :> wlT[a, ctx] <= wlT[b, ctx],
    {"gt", a_, b_} :> wlT[a, ctx] > wlT[b, ctx],
    {"ge", a_, b_} :> wlT[a, ctx] >= wlT[b, ctx],
    {"eq", a_, b_} :> wlT[a, ctx] == wlT[b, ctx],
    {"ne", a_, b_} :> wlT[a, ctx] != wlT[b, ctx],
    {"and", l_} :> And @@ (wlF[#, ctx] & /@ l),
    {"or", l_} :> Or @@ (wlF[#, ctx] & /@ l),
    {"not", a_} :> ! wlF[a, ctx],
    {"iff", a_, b_} :> Equivalent[wlF[a, ctx], wlF[b, ctx]],
    other_ :> Throw[other, "unsupported"]
}]

(* Ackermann constraints for the unknown functions: equal arguments, equal values. *)
ackermann[apps_] := And @@ Flatten[Table[
    If[apps[[i, 1]] === apps[[j, 1]], Implies[apps[[i, 2]] == apps[[j, 2]], apps[[i, 3]] == apps[[j, 3]]], True],
    {i, Length[apps]}, {j, i + 1, Length[apps]}
]]

checkZC[p_, mode_, limit_] := Catch[Block[{
    names = varsOf[{p["Hyps"], p["Defs"], p["RDefs"], p["Concl"]}],
    vars, ctx, reaped, assume, lhsRange, goalF, goalRange, lv, rv, formula, aux, defs, apps, all, res, t0 = AbsoluteTime[],
    memo = <||>
},
    vars = AssociationMap[Symbol["IndexRulesCheck`V`" <> StringReplace[#, "$" -> "B"]] &,
        Join[names, "bool$" <> # & /@ p["Bools"]]];
    ctx = <|"var" -> vars, "mode" -> mode, "host" -> False|>;
    (* hypotheses are the simplifier's exact host checks *)
    (* the left side is the program: in "C" and "W" it computes without overflow;
       the right side must then fit too ("C") or wraps ("W") *)
    reaped = Reap[
        assume = wlF[assumption[p], Append[ctx, "host" -> True]];
        If[ p["LHS"] === None,
            lhsRange = goalRange = {};
            goalF = wlF[goal[p], ctx],
            {lv, lhsRange} = Reap[wlAny[p["LHS"], Append[ctx, "mode" -> If[mode === "W", "C", mode]]], "range"];
            {rv, goalRange} = Reap[wlAny[p["RHS"], ctx], "range"];
            goalF = And @@ (wlF[#, ctx] & /@ p["RDefs"]) && If[boolQ[p["LHS"]], Equivalent[lv, rv], lv == rv]
        ],
        {"aux", "def", "app"}
    ];
    {aux, defs, apps} = Flatten[#, 1] & /@ reaped[[2]];
    formula = assume && And @@ Flatten[lhsRange] && And @@ defs && ackermann[apps] &&
        ! (goalF && And @@ Flatten[goalRange]) &&
        If[MemberQ[{"C", "W"}, mode], And @@ (inRange /@ Values[vars]), True] &&
        And @@ (0 <= # <= 1 & /@ vars /@ ("bool$" <> # & /@ p["Bools"]));
    all = Join[Values[vars], aux];
    (* FindInstance decides linear integer arithmetic; with a product of two
       unknowns (a symbolic divisor, say) it can grow without bound, so such a
       problem is left to the provers and the grid instances. *)
    If[ nonlinearQ[formula, all],
        Throw[<|"Status" -> "Nonlinear", "Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Model" -> None|>, "decided"]
    ];
    (* a closed formula (every unknown fixed by the instance) is decided by evaluation *)
    If[ all === {},
        Throw[<|"Status" -> Switch[formula, False, "Proved", True, "Refuted", _, "Unknown"],
            "Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Model" -> If[formula === True, <||>, None]|>, "decided"]
    ];
    res = TimeConstrained[MemoryConstrained[Quiet[FindInstance[formula, all, Integers]], 2^30, $Aborted], limit, $Aborted];
    (* FindInstance sometimes answers with a point that is no solution; Reduce decides those *)
    If[ MatchQ[res, {{__Rule}}] && ! (MatchQ[res, {{(_ -> _Integer) ..}}] && TrueQ[formula /. First[res]]),
        res = Replace[TimeConstrained[MemoryConstrained[Quiet[Reduce[formula, all, Integers]], 2^30, $Aborted], limit, $Aborted],
            {False -> {}, $Aborted -> $Aborted, _ -> res}]
    ];
    <|"Status" -> Which[
            res === {}, "Proved",
            MatchQ[res, {{(_ -> _Integer) ..}}] && TrueQ[formula /. First[res]], "Refuted",
            MatchQ[res, {{__Rule}}], "BadModel",
            res === $Aborted, "Timeout",
            True, "Unknown"
        ],
        "Seconds" -> Round[AbsoluteTime[] - t0, 0.01],
        "Model" -> If[MatchQ[res, {{(_ -> _Integer) ..}}], AssociationThread[Keys[vars], Values[vars] /. First[res]], None]
    |>
], "unsupported" | "decided", If[#2 === "decided", #1, <|"Status" -> "Unsupported", "Seconds" -> 0, "Model" -> ToString[#1, InputForm]|>] &]

nonlinearQ[formula_, vars_] := AnyTrue[
    Cases[formula, (Equal | Unequal | Less | LessEqual | Greater | GreaterEqual)[a_, b_] :> a - b, {0, Infinity}],
    Function[e, ! PolynomialQ[e, vars] || Max[0, Total /@ CoefficientRules[e, vars][[All, 1]]] > 1]
]

(* ---------------------------------------------------------------- the bit-level decision: SatisfiableQ *)

(* A w-bit value is a list of w Boolean expressions, least significant first.
   Each gate output is a fresh variable defined by an equivalence, sown with
   tag "cnf", so carries and muxes do not grow the formula exponentially. *)
gate[e_] := If[BooleanQ[e], e, With[{b = Unique["IndexRulesCheck`Private`g"]}, Sow[Equivalent[b, e], "cnf"]; b]]

bitsOfInt[n_, w_] := Reverse[IntegerDigits[Mod[n, 2^w], 2, w]] /. {1 -> True, 0 -> False}

intOfBits[bits_] := Block[{u = FromDigits[Reverse[Boole /@ bits], 2], w = Length[bits]}, If[u >= 2^(w - 1), u - 2^w, u]]

addBits[a_, b_, cin_] := Block[{c = cin},
    Table[With[{s = gate[Xor[a[[i]], b[[i]], c]]}, c = gate[(a[[i]] && b[[i]]) || (c && Xor[a[[i]], b[[i]]])]; s], {i, Length[a]}]
]

negBits[a_] := addBits[Not /@ a, ConstantArray[False, Length[a]], True]

mulBits[a_, b_] := Fold[
    Function[{acc, j}, addBits[acc, Join[ConstantArray[False, j - 1], gate[# && b[[j]]] & /@ Take[a, Length[a] - j + 1]], False]],
    ConstantArray[False, Length[a]], Range[Length[a]]
]

(* a << s and a >> s (arithmetic) for a w-bit amount s (w a power of two), a
   barrel shifter; an amount of w or more, or a negative one, shifts every bit
   out, leaving 0 or the sign bits. *)
shiftBits[a_, s_, dir_] := Block[{w = Length[a], nb, fill, out = a, big},
    nb = Round[Log2[w]];
    fill = If[dir === "l", False, Last[a]];
    Do[With[{k = 2^(j - 1), prev = out, sj = s[[j]]},
        out = Table[gate[(sj && If[ dir === "l",
            If[i - k >= 1, prev[[i - k]], False],
            If[i + k <= w, prev[[i + k]], fill]
        ]) || (! sj && prev[[i]])], {i, w}]
    ], {j, nb}];
    big = gate[Or @@ s[[nb + 1 ;;]]];
    gate[(big && fill) || (! big && #)] & /@ out
]

ltBits[a_, b_] := Block[{ea = Append[a, Last[a]], eb = Append[b, Last[b]]}, Last[addBits[ea, Not /@ eb, True]]]

eqBits[a_, b_] := And @@ MapThread[Equivalent, {a, b}]

iteBits[c_, a_, b_] := MapThread[gate[(c && #1) || (! c && #2)] &, {a, b}]

blT[t_, ctx_] := Block[{w = ctx["w"]}, Replace[t, {
    {"num", n_} :> bitsOfInt[n, w],
    {"var", n_} :> With[{bits = ctx["var"][n]}, If[ctx["host"], Join[bits, ConstantArray[Last[bits], w - ctx["w0"]]], bits]],
    {"neg", a_} :> negBits[blT[a, ctx]],
    {"add", a_, b_} :> addBits[blT[a, ctx], blT[b, ctx], False],
    {"sub", a_, b_} :> addBits[blT[a, ctx], Not /@ blT[b, ctx], True],
    {"mul", a_, b_} :> mulBits[blT[a, ctx], blT[b, ctx]],
    {"band", a_, b_} :> MapThread[gate[#1 && #2] &, {blT[a, ctx], blT[b, ctx]}],
    {"bor", a_, b_} :> MapThread[gate[#1 || #2] &, {blT[a, ctx], blT[b, ctx]}],
    {"bxor", a_, b_} :> MapThread[gate[Xor[#1, #2]] &, {blT[a, ctx], blT[b, ctx]}],
    {"bnot", a_} :> Not /@ blT[a, ctx],
    {"shl", a_, b_} :> shiftBits[blT[a, ctx], blT[b, ctx], "l"],
    {"shr", a_, b_} :> shiftBits[blT[a, ctx], blT[b, ctx], "r"],
    {"host", a_} :> If[ctx["host"], blT[a, ctx], Take[blT[a, Join[ctx, <|"host" -> True, "w" -> 2 ctx["w0"]|>]], w]],
    {"ite", c_, a_, b_} :> iteBits[blF[c, ctx], blT[a, ctx], blT[b, ctx]],
    {"min" | "max", _} :> blT[toIte[t], ctx],
    {"abs", _} :> blT[toIte[t], ctx],
    other_ :> Throw[other, "unsupported"]
}]]

blF[t_, ctx_] := Replace[t, {
    {"true"} :> True,
    {"false"} :> False,
    {"lt", a_, b_} :> ltBits[blT[a, ctx], blT[b, ctx]],
    {"gt", a_, b_} :> ltBits[blT[b, ctx], blT[a, ctx]],
    {"le", a_, b_} :> ! ltBits[blT[b, ctx], blT[a, ctx]],
    {"ge", a_, b_} :> ! ltBits[blT[a, ctx], blT[b, ctx]],
    {"eq", a_, b_} :> eqBits[blT[a, ctx], blT[b, ctx]],
    {"ne", a_, b_} :> ! eqBits[blT[a, ctx], blT[b, ctx]],
    {"and", l_} :> And @@ (blF[#, ctx] & /@ l),
    {"or", l_} :> Or @@ (blF[#, ctx] & /@ l),
    {"not", a_} :> ! blF[a, ctx],
    {"iff", a_, b_} :> Equivalent[blF[a, ctx], blF[b, ctx]],
    other_ :> Throw[other, "unsupported"]
}]

checkBits[p_, limit_] := Catch[Block[{
    w = If[thvmQ[p], 32, 64],
    names = varsOf[{p["Hyps"], p["Defs"], p["RDefs"], p["Concl"]}],
    vars, ctx, cnf, f, bvars, res, t0 = AbsoluteTime[]
},
    vars = AssociationMap[Function[n, Table[Symbol["IndexRulesCheck`B`" <> n <> "$" <> ToString[i]], {i, w}]], names];
    ctx = <|"var" -> vars, "w" -> w, "w0" -> w, "host" -> False|>;
    {f, cnf} = Reap[
        blF[assumption[p], Join[ctx, <|"host" -> True, "w" -> 2 w|>]] && ! blF[goal[p], ctx],
        "cnf"
    ];
    f = f && And @@ Flatten[cnf];
    bvars = Union[Cases[f, _Symbol ? (StringMatchQ[Context[#], "IndexRulesCheck`*"] &), {0, Infinity}]];
    res = Which[
        f === False, {},
        f === True, {{}},
        True, TimeConstrained[MemoryConstrained[SatisfiabilityInstances[f, bvars, 1], 2^30, $Aborted], limit, $Aborted]
    ];
    <|"Status" -> Which[res === {}, "Proved", MatchQ[res, {_List}], "Refuted", res === $Aborted, "Timeout", True, "Unknown"],
        "Seconds" -> Round[AbsoluteTime[] - t0, 0.01],
        "Model" -> If[ MatchQ[res, {_List}],
            With[{val = AssociationThread[bvars, First[res]]}, intOfBits[Lookup[val, #, False]] & /@ vars],
            None
        ]
    |>
], "unsupported", <|"Status" -> "Unsupported", "Seconds" -> 0, "Model" -> ToString[#1, InputForm]|> &]

(* ---------------------------------------------------------------- the float model: an exact search

   pyceil and pyfloor round a quotient to a double, so they agree with the
   exact quotient below 2^53; the search tries quotients just above it, every
   point checked in exact integer arithmetic. *)
checkFloat[p_, limit_] := Catch[Block[{t0 = AbsoluteTime[], names = varsOf[{p["Hyps"], p["Concl"]}], cands},
    cands = Cases[Table[
        With[{c1 = sc (c0 (2^53 + j) + i)}, Table[<|"c0" -> sg c0, "c1" -> c1, "x" -> sx (Quotient[c1, c0] + dx)|>, {dx, -2, 2}, {sx, {1, -1}}]],
        {c0, 2, 9}, {sg, {1, -1}}, {sc, {1, -1}}, {j, 0, 3}, {i, 0, c0 - 1}
    ], _Association, Infinity];
    Do[
        If[ Catch[AllTrue[Join[p["Hyps"], p["Defs"]], TrueQ[evalT[#, env]] &] && ! TrueQ[evalT[goal[p], env]], "undef", False &],
            Throw[<|"Status" -> "Refuted", "Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Model" -> KeyTake[env, names]|>, "found"]
        ],
        {env, cands}
    ];
    <|"Status" -> "Unknown", "Seconds" -> Round[AbsoluteTime[] - t0, 0.01], "Model" -> None|>
], "found"]

IndexRuleCheck[p_, mode_String, limit_ : 20] := Switch[mode,
    "Bits", checkBits[p, limit],
    "Float", checkFloat[p, limit],
    _, checkZC[p, mode, limit]
]

End[]

EndPackage[]
