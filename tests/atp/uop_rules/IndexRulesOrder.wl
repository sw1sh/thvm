(* IndexRulesOrder.wl - termination of the index rules of IndexRules.wl.

     IndexRuleTerms[rule, system]
         {lhs, rhs} as UOp-shaped trees {op, args...}: {"C"} is a constant (a
         CONST, a number, a host fold iconst[...], or any subterm free of
         variables, which the simplifier folds), {"v", name} a variable.
         system "tinygrad" writes x - y as x + y*-1, as tinygrad's UOps do;
         "thvm" keeps ISUB.
     IndexRuleTermination[rules, system]
         a termination certificate by rule removal: a list of rounds, each a
         linear interpretation [f](x1, ..., xn) = w_f + a_f (x1 + ... + xn)
         (weights w_f >= 0, a_f in {1, 2, 3}) under which every remaining rule
         weakly decreases and the rules it lists strictly decrease, and the
         rules no round removed.  The rounds also remove the host folds
         f(C, ..., C) -> C of every operator.  Rules between constants
         ("Folds") are instances of those.  Rules with the same symbols on
         both sides ("Permutative": they move a constant or change its value)
         take part in every round, where they decrease weakly.  Rules whose
         left side embeds in their right side, or that copy a variable
         ("ValueDependent"), increase in every simplification order: they
         terminate, if at all, because the constant they rewrite leaves the
         range their guard requires, and they are set aside.

   An interpretation is strictly monotone (a_f >= 1) and takes values in a
   well-founded set, so the rules a round removes cannot occur infinitely
   often in a reduction of the rest; when every rule is removed the system
   terminates (Lankford's polynomial interpretations, applied as rule
   removal).  A rule l -> r decreases weakly when every variable has at least
   its coefficient in [l] as in [r] and [l] - [r] >= 0 with every variable at
   the least value of a ground term, w_C; strictly when that is >= 1.  The
   hypotheses are host checks, not rewrites, so the unconditional rules
   terminating implies the conditional ones do. *)

BeginPackage["IndexRulesOrder`"]

IndexRuleTerms::usage = "IndexRuleTerms[rule, system] gives the rule's sides as UOp-shaped trees."
IndexRuleTermination::usage = "IndexRuleTermination[rules, system] searches a rule-removal termination certificate."

Begin["`Private`"]

held[rule_, key_] := Extract[rule, Key[key], Hold]

SetAttributes[ut, HoldAllComplete]
ut[_Integer | True | False, _] := {"n"}
ut[s_Symbol, _] := {"s", SymbolName[Unevaluated[s]]}
ut[Plus[a_], sys_] := ut[a, sys]
ut[Plus[a__, Times[-1, b_]], "thvm"] := {"sub", ut[Plus[a], "thvm"], ut[b, "thvm"]}
ut[Plus[a__, b_], sys_] := {"add", ut[Plus[a], sys], ut[b, sys]}
ut[Times[a_], sys_] := ut[a, sys]
ut[Times[a__, b_], sys_] := {"mul", ut[Times[a], sys], ut[b, sys]}
ut[(Quotient | IndexRules`cdiv)[a_, b_], sys_] := {"div", ut[a, sys], ut[b, sys]}
ut[(Mod | IndexRules`cmod)[a_, b_], sys_] := {"mod", ut[a, sys], ut[b, sys]}
ut[(IndexRules`iconst | IndexRules`ceilq | IndexRules`pyceil | IndexRules`pyfloor)[___], _] := {"n"}
ut[(IndexRules`where | If)[c_, t_, f_], sys_] := {"where", ut[c, sys], ut[t, sys], ut[f, sys]}
ut[(f : IndexRules`F | IndexRules`G)[a_], sys_] := {SymbolName[Unevaluated[f]], ut[a, sys]}
ut[(h : BitAnd | BitOr | BitXor | BitShiftRight | BitShiftLeft | Max | Min | And | Or)[a_, b_], sys_] :=
    {opName[h], ut[a, sys], ut[b, sys]}
ut[(h : BitAnd | BitOr | BitXor | Max | Min | And | Or)[a_, b_, c__], sys_] := ut[h[h[a, b], c], sys]
ut[(h : Less | Unequal | Equal | Greater | LessEqual | GreaterEqual)[a_, b_], sys_] := {opName[h], ut[a, sys], ut[b, sys]}
ut[(h : Not | BitNot | Abs)[a_], sys_] := {opName[h], ut[a, sys]}
ut[e_, _] := Throw[Failure["Unparsed", <|"MessageTemplate" -> "no UOp form for `1`", "MessageParameters" -> {HoldForm[e]}|>], "order"]

opName[h_] := ToLowerCase[SymbolName[h]]

(* the rule's constants: its "Constants", and every symbol a hypothesis v == e
   fixes in terms of constants *)
constantsOf[rule_] := Module[{cs = Lookup[rule, "Constants", {}], eqs, new},
    eqs = Cases[If[KeyExistsQ[rule, "Hypotheses"], rule["Hypotheses"], {}],
        Equal[s_Symbol, e_] :> {SymbolName[s], symbolNames[e]}, {0, Infinity}];
    While[(new = Complement[Cases[eqs, {s_, es_} /; SubsetQ[cs, es] :> s], cs]) =!= {}, cs = Join[cs, new]];
    cs
]

symbolNames[e_] := Union[Cases[e, s_Symbol /; Context[s] =!= "System`" :> SymbolName[s], {0, Infinity}, Heads -> False]]

(* a subtree free of variables is a folded constant *)
collapse[t_, cs_] := Which[
    FreeQ[t, {"s", n_ /; ! MemberQ[cs, n]}], {"C"},
    MatchQ[t, {"s", _}], {"v", t[[2]]},
    True, Prepend[collapse[#, cs] & /@ Rest[t], First[t]]
]

(* a symbol of the right side only is computed by the rewrite (a bound, a
   quotient of constants), and so is every argument of a host fold: both are
   constants too *)
hostSymbols[rule_] := Union[Flatten[Cases[held[rule, #],
    (IndexRules`iconst | IndexRules`ceilq | IndexRules`pyceil | IndexRules`pyfloor)[args___] :> symbolNames[Hold[args]],
    {0, Infinity}] & /@ {"LHS", "RHS"}]]

IndexRuleTerms[rule_, sys_] := Catch[Module[{raw, names, cs},
    raw = ut @@ Append[held[rule, #], sys] & /@ {"LHS", "RHS"};
    names = Union[Cases[#, {"s", n_} :> n, {0, Infinity}]] & /@ raw;
    cs = Union[constantsOf[rule], Complement[names[[2]], names[[1]]], hostSymbols[rule]];
    collapse[#, cs] & /@ raw
], "order"]

(* s is homeomorphically embedded in t, the operands of add and mul in either
   order: then no simplification order compatible with their commutativity,
   as the interpretations are, puts s above t, and t -> s ... is oriented only
   by the constants' values *)
embedsQ[s_, t_] := s === t || (Length[t] > 1 && First[t] =!= "v" && (
    AnyTrue[Rest[t], embedsQ[s, #] &] ||
    (Length[s] === Length[t] && First[s] === First[t] && (And @@ MapThread[embedsQ, {Rest[s], Rest[t]}] ||
        MemberQ[{"add", "mul"}, First[t]] && Length[t] === 3 && And @@ MapThread[embedsQ, {Rest[s], Reverse[Rest[t]]}]))))

duplicatingQ[{l_, r_}] := With[{cl = Counts[Cases[l, {"v", x_} :> x, {0, Infinity}]],
    cr = Counts[Cases[r, {"v", x_} :> x, {0, Infinity}]]},
    AnyTrue[Keys[cr], Lookup[cl, #, 0] < cr[#] &]]

symbolsOf[t_] := Union[Cases[t, {f_String, ___} /; f =!= "v" :> f, {0, Infinity}]]

(* [t] = {constant part (linear in w), <|variable -> coefficient|>} *)
interp[{"C"}, w_, a_] := {w["C"], <||>}
interp[{"v", x_}, w_, a_] := {0, <|x -> 1|>}
interp[{f_, args__}, w_, a_] := With[{is = interp[#, w, a] & /@ {args}},
    {w[f] + a[f] Total[is[[All, 1]]], a[f] Merge[is[[All, 2]], Total]}]

(* [l] - [r] at the least ground value, or Missing if a variable's coefficient grows *)
gap[{l_, r_}, w_, a_] := Module[{il = interp[l, w, a], ir = interp[r, w, a], ks},
    ks = Merge[{il[[2]], -ir[[2]]}, Total];
    If[ AnyTrue[Values[ks], # < 0 &], Missing["Duplicating"],
        il[[1]] - ir[[1]] + Total[Values[ks]] w["C"]]
]

(* the rules a linear program removes with coefficients a, and its weights *)
round[terms_Association, a_] := Module[{syms, w, ws, gaps, t, ts, cons, sol, none = <|"Removed" -> {}|>},
    syms = Union[{"C"}, Flatten[symbolsOf /@ Values[terms]]];
    ws = w /@ syms;
    gaps = gap[#, w, a] & /@ terms;
    If[ MemberQ[gaps, _Missing], Return[none]];
    ts = t /@ Range[Length[gaps]];
    cons = DeleteCases[Join[Thread[ws >= 0], Thread[ws <= 16], Thread[ts <= 1],
        Thread[ts <= Values[gaps]], Thread[Values[gaps] >= 0]], True];
    If[ MemberQ[cons, False], Return[none]];
    sol = Quiet[LinearOptimization[-Total[ts], cons, Join[ws, ts], Method -> "Simplex"]];
    If[ ! MatchQ[sol, {__Rule}], Return[none]];
    <|"Removed" -> Keys[Select[gaps /. sol, # >= 1 &]],
      "Weights" -> AssociationThread[syms, ws /. sol],
      "Coefficients" -> Select[AssociationThread[syms, a /@ syms], # != 1 &]|>
]

(* all coefficients 1, then each symbol's coefficient 2 or 3 alone *)
coefficientChoices[syms_List] := Join[{Function[g, 1]},
    Flatten[Table[Function[{f, k}, Function[g, If[g === f, k, 1]]][f, k], {k, {2, 3}}, {f, syms}]]]

(* the node and leaf labels of a term, with multiplicity *)
labelsOf[t_] := Sort[Join[Cases[t, {f_String, ___} /; f =!= "v" :> f, {0, Infinity}], Cases[t, {"v", x_} :> x, {0, Infinity}]]]

(* every operator f of arity n folds f(C, ..., C) -> C on the host *)
foldRules[terms_] := Association[Cases[Union[Flatten[Cases[#, {f_String, args__} /; f =!= "v" :> {f, Length[{args}]}, {0, Infinity}] & /@
    Flatten[Values[terms], 1], 1]], {f_, n_} :> ("fold." <> f <> "." <> ToString[n]) -> {Prepend[ConstantArray[{"C"}, n], f], {"C"}}]]

(* the round removing the most rules: coefficients all 1 or one symbol's 2 or 3, then two symbols' 2 *)
bestRound[terms_] := Module[{syms = Union[{"C"}, Flatten[symbolsOf /@ Values[terms]]], best},
    best = First[MaximalBy[round[terms, #] & /@ coefficientChoices[syms], Length[#["Removed"]] &, 1]];
    If[ best["Removed"] =!= {}, Return[best]];
    First[MaximalBy[round[terms, #] & /@ (Function[pair, Function[g, If[MemberQ[pair, g], 2, 1]]] /@ Subsets[syms, {2}]),
        Length[#["Removed"]] &, 1]]
]

IndexRuleTermination[rules_List, sys_] := Module[{terms, rounds = {}, best, bad, folds, valued, perm, dup},
    terms = Association[#["ID"] -> IndexRuleTerms[#, sys] & /@ rules];
    bad = Keys[Select[terms, FailureQ]];
    terms = KeyDrop[terms, bad];
    folds = Keys[Select[terms, #[[1]] === {"C"} &]];
    terms = KeyDrop[terms, folds];
    perm = Keys[Select[terms, labelsOf[#[[1]]] === labelsOf[#[[2]]] &]];
    valued = Complement[Keys[Select[terms, embedsQ[#[[1]], #[[2]]] || duplicatingQ[#] &]], perm];
    terms = Join[KeyDrop[terms, valued], foldRules[terms]];
    Do[
        If[ Length[terms] == 0, Break[]];
        best = bestRound[terms];
        If[ best["Removed"] === {}, Break[]];
        AppendTo[rounds, best];
        terms = KeyDrop[terms, best["Removed"]],
        {Length[terms]}
    ];
    <|"Rounds" -> rounds, "Remaining" -> Keys[terms], "Folds" -> folds, "ValueDependent" -> valued,
      "Permutative" -> perm, "Unparsed" -> bad, "Terms" -> terms|>
]

End[]
EndPackage[]
