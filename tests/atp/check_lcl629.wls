(* Independent two-world check of LCL629^1, TPTP v10.0.0.
   The predicates are subsets of the worlds. No THVM code is loaded. *)
Module[{worlds = {0, 1}, predicates, a, b, r, box, neg, impl, axioms, lhs, rhs, failures},
    predicates = Subsets[worlds];
    a = {{0, 1}};
    b = {{1, 0}};
    r = Tuples[worlds, 2];

    box[rel_, p_] := Select[worlds, Function[w,
        AllTrue[worlds, Function[v, ! MemberQ[rel, {w, v}] || MemberQ[p, v]]]]];
    neg[p_] := Complement[worlds, p];
    impl[p_, q_] := Union[neg[p], q];

    axioms = Table[
        With[{k = box[r, x]},
            {impl[k, x], impl[k, box[r, k]], impl[neg[k], box[r, neg[k]]]}
        ],
        {x, predicates}];
    If[! AllTrue[Flatten[axioms, 1], SameQ[worlds, #] &],
        Print["An axiom failed."];
        Exit[1]
    ];

    lhs[x_, y_] := Intersection[box[a, neg[box[b, neg[box[b, neg[y]]]]]], box[a, x]];
    rhs[x_, y_] := box[a, neg[box[b, impl[x, y]]]];
    failures = Select[Tuples[{predicates, predicates, worlds}],
        Function[t, With[{x = t[[1]], y = t[[2]], w = t[[3]]},
            MemberQ[lhs[x, y], w] && ! MemberQ[rhs[x, y], w]]]];
    Print["Axioms true on all 24 evaluations. Failed (X,Y,world) instances = ", failures];
    If[Length[failures] =!= 6 || ! MemberQ[failures, {{1}, {}, 0}], Exit[1]]
]
