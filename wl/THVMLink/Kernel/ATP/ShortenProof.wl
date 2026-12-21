(* ::Package:: *)

BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

SetUsage[TShortenProof,
    "TShortenProof[proof$] shortens a verified equational ProofObject using the FindProof portfolio. Method selects Automatic, \"Portfolio\" or \"AllPresets\". TimeConstraint bounds the reproof search in seconds (default 5, zero for pruning alone).
TShortenProof[File[src$], File[dst$]] proves a unit equality problem or reads a completion derivation and writes a checked TSTP proof beside the source. It returns inference counts and the output file.
The file form accepts \"Hints\" using only premises from the source. MaxIterations bounds passes. \"SearchDepth\", \"TermLimit\" and \"StateLimit\" bound the search from each endpoint. TimeConstraint bounds additional FindProof runs after the first pass."
];

Begin["`Private`"];

shortFail[tag_, details_:<||>] := Throw[Failure[tag, details], shortFail]

shortValid[p_] := TrueQ[
    atpProofWellFoundedQ[p[[4, "Proof"]]] &&
    MatchQ[atpProofCheck[p], _Success] && MatchQ[atpProofVerify[p], _Success]
]

shortPrune[p : HoldPattern[ProofObject["EquationalLogic", _, _, data_Association]]] := Catch[
    Module[{rows = Lookup[data, "Proof", {}], result, live, best = p},
        If[ ! MatchQ[rows, _Association | {__Rule}] ||
            ! AllTrue[Keys[rows], MatchQ[{"Axiom" | "Hypothesis" | "SubstitutionLemma" |
                "CriticalPairLemma" | "Conclusion", _Integer}]],
            shortFail["UnsupportedProofRows"]
        ];
        If[ ! shortValid[p], shortFail["InvalidProofObject"]];
        live = shortReachable[Association[rows]];
        If[ Length[live] < Length[rows],
            result = ReplacePart[p, {4, "Proof"} -> If[AssociationQ[rows], live, Normal[live]]];
            If[shortValid[result], best = result]
        ];
        result = shortReduced[p, shortAxiomsFirst[Association[rows]]];
        If[ shortScore[result] =!= shortScore[best] &&
            OrderedQ[{shortScore[result], shortScore[best]}] && shortValid[result], result, best]
    ],
    shortFail
]

(* Only promote original premises. The dataset builder also represents
   reused lemmas as temporary axioms until their citations are resolved. *)
shortAxiomsFirst[rows_] := Join[KeySelect[rows, First[#] === "Axiom"&], rows]

shortReduced[p_, rows_] := Module[{
    seen = <||>, alias = <||>, row, proof, input, origin = <||>, id, kept, vars, forms, stmt
},
    vars = Join[Lookup[p[[4]], "Variables", {}], Lookup[p[[4]], "Constants", {}]];
    (* Keep separate namespaces for each hypothesis and the unconditional lemmas. *)
    Do[
        row = rows[key];
        proof = Lookup[row, "Proof", <||>];
        input = Lookup[proof, "Input", None];
        origin[key] = If[First[key] === "Hypothesis", key, Lookup[origin, Key[input], None]];
        stmt = Replace[row["Statement"], HoldForm[e_] :> Hold[e]];
        forms = If[Head[stmt] === Hold, atpAlphaForms[stmt, vars], {stmt}];
        id = {origin[key], First[forms]};
        If[ MemberQ[{"Axiom", "SubstitutionLemma", "CriticalPairLemma"}, First[key]] &&
            KeyExistsQ[seen, id],
            alias[key] = seen[id],
            seen[id] = {key, 1};
            If[First[forms] =!= Last[forms], seen[{origin[key], Last[forms]}] = {key, -1}]
        ],
        {key, Keys[rows]}
    ];
    kept = shortReachable[rows, alias];
    ReplacePart[p, {4, "Proof"} -> If[AssociationQ[p[[4, "Proof"]]], kept, Normal[kept]]]
]

shortScore[p_] := With[{keys = Keys[p[[4, "Proof"]]]},
    {2 Count[keys, {"CriticalPairLemma", _}] +
        Count[keys, {"SubstitutionLemma" | "Conclusion", _}], Length[keys]}
]

shortReachable[rows_, alias_:<||>, retain_:{}] := Module[{
    live = AssociationMap[True&, retain], proof, input, result = rows, sign, orientation
},
    Do[
        If[ MemberQ[{"Hypothesis", "Conclusion"}, First[key]], live[key] = True];
        If[ ! KeyExistsQ[live, key], Continue[]];
        proof = rows[key]["Proof"];
        If[ ! AssociationQ[proof], Continue[]];
        Do[
            If[ KeyExistsQ[proof, field],
                input = proof[field];
                If[ KeyExistsQ[alias, input],
                    {input, sign} = alias[input];
                    proof[field] = input;
                    If[ sign === -1,
                        orientation = Switch[field,
                            "Input", "InputOrientation",
                            "Construct", "Orientation",
                            "MatchingConstruct", "MatchingOrientation"
                        ];
                        proof[orientation] = -Lookup[proof, orientation, 1]
                    ]
                ];
                live[input] = True
            ],
            {field, {"Input", "Construct", "MatchingConstruct"}}
        ];
        If[alias =!= <||>, result[key] = Append[rows[key], "Proof" -> proof]],
        {key, Reverse[Keys[rows]]}
    ];
    KeySelect[result, KeyExistsQ[live, #]&]
]

(* Keep hypothesis indices fixed and rename only
   row identifiers and citations, never expressions in the user's theorem. *)
shortCombine[p_, q_] := shortMixRows[p, Association[q[[4, "Proof"]]], All]

shortRouteChoice[p_, q_] := Module[{best, other, floor},
    If[p === q, Return[p]];
    {best, other} = SortBy[{p, q}, shortScore];
    floor = Count[Keys[best[[4, "Proof"]]], {"Conclusion", _}];
    If[floor > 1 && First[shortScore[best]] > floor, shortCombine[best, other], best]
]

(* Replacing just one user of a shared lemma cannot retire that lemma. *)
shortGoalUses[rows_, goals_] := Module[{users, mask, proof, used = <||>},
    (* Bit zero marks dependencies already paid for by a fixed conclusion. *)
    users = AssociationThread[goals, 2^Range[Length[goals]]];
    Do[
        mask = Lookup[users, Key[key], Boole[First[key] === "Conclusion"]];
        If[mask === 0, Continue[]];
        If[EvenQ[mask] && MemberQ[{"Axiom", "CriticalPairLemma", "SubstitutionLemma"},
                First[key]],
            used[key] = Pick[goals, Reverse[IntegerDigits[Quotient[mask, 2], 2, Length[goals]]], 1]
        ];
        proof = Lookup[rows[key], "Proof", <||>];
        If[ ! AssociationQ[proof], Continue[]];
        Do[
            users[parent] = BitOr[mask, Lookup[users, Key[parent], 0]],
            {parent, Values[KeyTake[proof, {"Input", "Construct", "MatchingConstruct"}]]}
        ],
        {key, Reverse[Keys[rows]]}
    ];
    KeyTake[used, Keys[rows]]
]

shortGoalCut[left_, right_, goals_, prices_:Automatic] := Module[{
    source, sink, l, r, unit, hard, cost, links, weights, graph, flow, residual
},
    If[left === <||>, Return[{}]];
    If[right === <||>, Return[goals]];
    unit = Length[left] + Length[right] + 1;
    cost[key_] := If[prices === Automatic,
        1 + unit Switch[First[key], "CriticalPairLemma", 2, "SubstitutionLemma", 1, _, 0],
        prices[key]
    ];
    weights = Join[cost /@ Keys[left], cost /@ Keys[right]];
    weights = weights (LCM @@ Denominator[weights]);
    hard = 1 + Total[weights];
    (* Put a goal on the source side to select its right derivation.
       The high-capacity edges force every cited row onto that same side. *)
    links = Join[
        DirectedEdge[source, l[#]]& /@ Keys[left],
        DirectedEdge[r[#], sink]& /@ Keys[right],
        Catenate[Table[DirectedEdge[l[key], #]& /@ left[key], {key, Keys[left]}]],
        Catenate[Table[DirectedEdge[#, r[key]]& /@ right[key], {key, Keys[right]}]]
    ];
    weights = Join[weights, ConstantArray[hard, Length[links] - unit + 1]];
    graph = Graph[links, EdgeCapacity -> weights, EdgeWeight -> weights];
    flow = FindMaximumFlow[graph, source, sink, "FlowMatrix"];
    If[ ! MatrixQ[flow], Return[If[prices === Automatic, {}, None]]];
    residual = AdjacencyGraph[VertexList[graph],
        Unitize[WeightedAdjacencyMatrix[graph] - flow + Transpose[flow]], DirectedEdges -> True];
    Intersection[goals, VertexOutComponent[residual, source]]
]

shortMixRows[p_, other_, projection_, retain_:{}, mined_:<||>] := Module[{
    best = p, score = shortScore[p], rows = shortAxiomsFirst[Association[p[[4, "Proof"]]]],
    goals, offset, rename, extra = <||>,
    row, proof, trial, cost, combined, selected = {}, choices, swap, exhaustive, left, right
},
    rows = Join[rows, mined];
    goals = Cases[Keys[rows], {"Conclusion", _}];
    If[ (retain === {} && Length[goals] < 2) || rows === other, Return[p]];
    If[ projection === All,
        If[Sort[goals] =!= Sort[Cases[Keys[other], {"Conclusion", _}]], Return[p]],
        goals = {"Conclusion", #}& /@ projection;
        If[ ! AllTrue[goals, KeyExistsQ[rows, #]&], Return[p]]
    ];
    offset = Max[Last /@ Keys[rows]] + 1 - Min[Last /@ Keys[other]];
    rename[{tag : ("Hypothesis" | "Conclusion"), n_}] :=
        {tag, If[projection === All, n, projection[[n]]]};
    rename[{tag_, n_}] := {tag, n + offset};
    Do[
        If[First[key] === "Hypothesis", Continue[]];
        row = other[key];
        proof = Lookup[row, "Proof", <||>];
        Do[
            If[KeyExistsQ[proof, field], proof[field] = rename[proof[field]]],
            {field, {"Input", "Construct", "MatchingConstruct"}}
        ];
        extra[rename[key]] = Append[row, "Proof" -> proof],
        {key, Keys[other]}
    ];
    exhaustive = Length[goals] <= 5;
    choices = If[ exhaustive,
        Subsets[goals, {1, Length[goals] - Boole[projection === All]}],
        left = shortGoalUses[rows, goals];
        right = shortGoalUses[extra, goals];
        Join[List /@ goals, Take[DeleteDuplicates[Select[
            Join[Values[left], Values[right]], Length[#] > 1&]], UpTo[Length[goals]]], {All}]
    ];
    Do[
        swap = Which[exhaustive, choice, choice === All, shortGoalCut[left, right, goals],
            True, Union[selected, choice]];
        If[swap === {}, Continue[]];
        If[swap === selected, Continue[]];
        combined = Join[KeyDrop[rows, swap],
            KeyDrop[extra, Complement[goals, swap]]];
        (* A reused lemma needs its original derivation until aliases are resolved. *)
        combined = shortReachable[combined, <||>, retain];
        trial = shortReduced[p, combined];
        cost = shortScore[trial];
        If[ cost =!= score && OrderedQ[{cost, score}] && Quiet[shortValid[trial]],
            selected = swap;
            best = trial;
            score = cost
        ],
        {choice, choices}
    ];
    best
]

shortMeetingTerms[edits_] := Keys[Select[edits, Length[#] > 1&]]

shortGroundGraph[axioms_, targets_, rules_, samples_:{}, extend_:False, frontier_:<||>, budget_:128] := Module[{
    terms, known, neighbors, positions = <||>, next, sub, pairs, patterns, vars, matches,
    edits = <||>, roots, endpoint, graph, advance
},
    pairs = Select[axioms, FreeQ[#, _Pattern]&];
    roots = AssociationMap[True&, DeleteDuplicates[Catenate[Join[pairs, targets, samples]]]];
    terms = DeleteDuplicates[Catenate[Level[#, {0, Infinity}]& /@ Keys[roots]]];
    known = AssociationMap[True&, terms];
    neighbors = GroupBy[Join[pairs, Reverse /@ pairs], First -> Last];
    patterns = Table[
        vars = proofCheckPatternNames /@ rule["OrientedStmt"];
        If[ First[vars] =!= {} && ContainsAll @@ vars, rule["Rule"], Nothing],
        {rule, rules}
    ];
    If[ patterns =!= {},
        Do[
            matches = ReplaceList[t, patterns];
            If[matches =!= {}, neighbors[t] = Union[Lookup[neighbors, Key[t], {}], matches]],
            {t, terms}
        ]
    ];
    Do[
        endpoint = KeyExistsQ[roots, t];
        Do[
            sub = If[pos === {}, t, Extract[t, pos]];
            Do[
                next = If[pos === {}, u, ReplacePart[t, pos -> u]];
                If[t === next, Continue[]];
                If[ KeyExistsQ[known, next],
                    positions[Sort[{t, next}]] = pos,
                    If[ endpoint,
                        If[ ! KeyExistsQ[edits, next], edits[next] = <||>];
                        edits[next, t] = pos
                    ]
                ],
                {u, Lookup[neighbors, Key[sub], {}]}
            ],
            {pos, Position[t, _, {0, Infinity}, Heads -> False]}
        ],
        {t, terms}
    ];
    (* Retain a new vertex only when it connects distinct known terms. *)
    Do[
        KeyValueMap[(positions[Sort[{#, mid}]] = #2)&, edits[mid]],
        {mid, shortMeetingTerms[edits]}
    ];
    graph = SimpleGraph[Graph[terms, UndirectedEdge @@@ Keys[positions]]];
    advance[active_] := Module[{goals, ends, extra, layer, adjacent, pending, sources, expand,
        inside, path, options, room},
        goals = Select[Take[targets, UpTo[5]],
            GraphDistance[graph, First[#], Last[#]] > If[active === <||>, 3, 5]&];
        ends = DeleteDuplicates[Catenate[goals]];
        If[ends =!= {} && budget >= Length[ends],
            sources[t_] := Lookup[active, Key[t], {t}];
            inside = If[active === <||>, {}, shortSpread[DeleteDuplicates[Catenate[Table[
                path = FindShortestPath[graph, Sequence @@ goal];
                If[Length[path] >= 7, path[[3 ;; -3]], {}],
                {goal, goals}
            ]]], 64]];
            pending = AssociationMap[<||>&, Union[Catenate[sources /@ ends], inside]];
            KeyValueMap[Function[{mid, from},
                If[Length[from] === 1 && KeyExistsQ[pending, First[Keys[from]]],
                    pending[First[Keys[from]], mid] = True
                ]
            ], edits];
            adjacent[t_] := Join[AdjacencyList[graph, t], Keys[pending[t]]];
            expand[t_] := Module[{room = Floor[budget / Length[ends]], neighbors, fresh},
                neighbors = Union[Catenate[adjacent /@ sources[t]]];
                fresh = Select[neighbors, ! KeyExistsQ[roots, #] && LeafCount[#] <= 128&, room];
                If[active =!= <||> || Length[fresh] === room, Return[fresh]];
                Join[fresh, Select[neighbors, KeyExistsQ[roots, #] && LeafCount[#] <= 128&,
                    room - Length[fresh]]]
            ];
            layer = AssociationMap[expand, ends];
            extra = DeleteDuplicates[Catenate[Values[layer]]];
            If[inside =!= {} && Length[extra] < budget,
                room = budget - Length[extra];
                options = Table[Select[Union[adjacent[t]],
                    ! KeyExistsQ[roots, #] && ! MemberQ[extra, #] && LeafCount[#] <= 128&, room],
                    {t, inside}];
                extra = Join[extra, Take[DeleteDuplicates[Flatten[options, {{2, 1}}]], UpTo[room]]]
            ];
            If[extra =!= {},
                extra = Select[extra, ! KeyExistsQ[roots, #]&];
                If[extra === {}, Return[advance[layer]]];
                Return[shortGroundGraph[axioms, targets, rules,
                    Join[samples, List /@ extra], active === <||> && Length[extra] < budget,
                    layer, budget - Length[extra]]]
            ]
        ];
        {graph, positions}
    ];
    If[extend && (patterns =!= {} || edits =!= <||>), advance[frontier], {graph, positions}]
]

shortGroundSteps[graph_, a_, b_, positions_:<||>, directed_:False] := Module[{
    root = $Failed, path, steps = {}, term = a, sub, next,
    start = If[directed, shortLeft[a], a], end = If[directed, shortRight[b], b]
},
    If[a === b, Return[{}]];
    If[ VertexQ[graph, start] && VertexQ[graph, end],
        path = FindShortestPath[graph, start, end];
        If[directed, path = DeleteDuplicates[First /@ path]];
        If[ Length[path] > 1,
            root = {Last[#], Lookup[positions, Key[Sort[#]], {}]}& /@ Partition[path, 2, 1]
        ]
    ];
    If[ AtomQ[a] || AtomQ[b] || Head[a] =!= Head[b] || Length[a] =!= Length[b] ||
        Length[root] === 1, Return[root]];
    Do[
        sub = shortGroundSteps[graph, a[[i]], b[[i]], positions, directed];
        If[sub === $Failed, steps = root; Break[]];
        Do[
            next = ReplacePart[term, i -> First[step]];
            AppendTo[steps, {next, Prepend[Last[step], i]}];
            term = next,
            {step, sub}
        ];
        If[ListQ[root] && Length[steps] >= Length[root], steps = root; Break[]],
        {i, Length[a]}
    ];
    steps
]

(* A reverse use of an erasing rule may have no matching replacement.
   Approach the first such edge from the other side of the goal. *)
shortGroundChain[path_, target_, rules_, ids_:Automatic, retry_:True] := Module[{
    terms, pivot, steps, indices, chain, limit, alternate, choices, site, pair, backward = False,
    current, order, stop, start, charge
},
    (* buildRuleList places the two orientations of each equation together. *)
    indices[i_] := If[ids === Automatic, Automatic, {2 ids[[i]] - 1, 2 ids[[i]]}];
    terms = Prepend[First /@ path, First[target]];
    pivot = LengthWhile[Range[Length[path]],
        ! MissingQ[identifyRule[terms[[#]], path[[#, 2]], terms[[# + 1]], rules, indices[#]]]&];
    steps = Join[
        Table[<|"Before" -> terms[[i]], "After" -> terms[[i + 1]],
            "Side" -> 0, "PosPath" -> path[[i, 2]], "RuleIndices" -> indices[i]|>, {i, pivot}],
        Table[<|"Before" -> terms[[i + 1]], "After" -> terms[[i]],
            "Side" -> 1, "PosPath" -> path[[i, 2]], "RuleIndices" -> indices[i]|>,
            {i, Length[path], pivot + 1, -1}]
    ];
    chain = buildCEngineChain[steps, target, rules];
    If[chain === $Failed && pivot + 1 < Length[path],
        chain = shortCommuteChain[terms, Last /@ path, target, rules, indices, pivot]
    ];
    If[ ! retry, Return[chain]];
    If[chain =!= $Failed,
        If[Length[path] < 3, Return[chain]];
        limit = Min[8, Quotient[8192, 2 Length[path] Max[1, If[ids === Automatic, Length[rules], 2]]]];
        charge[] := limit--;
        current = path;
        order = ids;
        stop = Length[path];
        (* Right-to-left splices leave all remaining prefix indices intact. *)
        Do[
            If[limit === 0, Break[]];
            If[end > stop, Continue[]];
            Do[
                start = end - width;
                If[start < 1 || Length[path[[start, 2]]] === Length[path[[end, 2]]], Continue[]];
                alternate = shortMovedChain[current, terms, target, rules, order, start, end, limit, charge];
                If[alternate =!= $Failed,
                    {chain, current, order} = alternate;
                    stop = start - 1;
                    Break[]
                ];
                If[limit === 0, Break[]],
                {width, {3, 2}}
            ],
            {end, Length[path], Max[3, Length[path] - 63], -1}
        ];
        Return[chain]
    ];
    limit = Quotient[8192, 2 Max[1, Length[path] - pivot] Max[1, If[ids === Automatic, Length[rules], 2]]];
    If[limit < 2, Return[$Failed]];
    Do[
        chain = shortMovedChain[path, terms, target, rules, ids, pivot + 1, end, Min[limit, 8]];
        If[chain =!= $Failed, Break[]],
        {end, Min[pivot + 4, Length[path]], pivot + 2, -1}
    ];
    If[chain =!= $Failed, Return[First[chain]]];
    alternate = path;
    Do[
        pair = terms[[{i, i + 1}]];
        choices = shortTermSites[pair, path[[i, 2]], limit];
        Do[
            site = SelectFirst[choices,
                ! MissingQ[identifyRule[First[p], #, Last[p], rules, indices[i]]]&];
            If[ListQ[site],
                alternate[[i, 2]] = site;
                If[p =!= pair, backward = True];
                Break[]
            ],
            {p, If[backward, {Reverse[pair], pair}, {pair, Reverse[pair]}]}
        ],
        {i, pivot + 1, Length[path]}
    ];
    If[alternate === path, $Failed, shortGroundChain[alternate, target, rules, ids, False]]
]

(* Try the other corner of two nested contractions. Replay the entire
   changed path with the two citations exchanged. *)
shortMovedChain[path_, terms_, target_, rules_, ids_, i_, end_, limit_, charge_:None] := Module[{
    inner, outer, first, before, after, sub, moved, order, alternate, mid, result = $Failed, splice
},
    {inner, outer} = path[[{i, end}, 2]];
    first = Length[inner] > Length[outer];
    If[ ! first, {inner, outer} = {outer, inner}];
    If[inner === outer || Take[inner, Length[outer]] =!= outer, Return[$Failed]];
    {before, after} = terms[[If[first, {i, end + 1}, {end + 1, i}]]];
    sub = Extract[terms[[If[first, i + 1, end]]], inner];
    moved = With[{part = sub}, Position[If[outer === {}, after, Extract[after, outer]], Verbatim[part],
        {0, Infinity}, limit, Heads -> False]];
    If[moved === {}, Return[$Failed]];
    splice[items_, replacement_] := Join[Take[items, i - 1], replacement, Drop[items, end]];
    order = If[ids === Automatic, Automatic, splice[ids, ids[[{end, i}]]]];
    Do[
        mid = If[pos === {}, Extract[before, inner], ReplacePart[after, pos -> Extract[before, inner]]];
        If[mid === before || mid === after, Continue[]];
        alternate = splice[path, {{mid, If[first, outer, pos]}, {terms[[end + 1]], If[first, pos, outer]}}];
        If[charge =!= None, charge[]];
        result = shortGroundChain[alternate, target, rules, order, False];
        If[result =!= $Failed, Break[]],
        {pos, Join[outer, #]& /@ moved}
    ];
    If[result === $Failed, $Failed, {result, alternate, order}]
]

(* A forward step can pass deferred reverse steps only on disjoint branches. *)
shortCommuteChain[terms_, positions_, target_, rules_, indices_, pivot_] := Module[{
    forward = Range[pivot], deferred = {}, blocked = <||>, ancestors = <||>, pos, prefixes,
    current = target, step, steps
},
    Do[
        pos = positions[[i]];
        prefixes = FoldList[Append, {}, pos];
        If[KeyExistsQ[ancestors, pos] || AnyTrue[prefixes, KeyExistsQ[blocked, #]&] ||
            MissingQ[identifyRule[terms[[i]], pos, terms[[i + 1]], rules, indices[i]]],
            AppendTo[deferred, i];
            blocked[pos] = True;
            Do[ancestors[p] = True, {p, prefixes}],
            AppendTo[forward, i]
        ],
        {i, pivot + 1, Length[positions]}
    ];
    If[Length[forward] === pivot, Return[$Failed]];
    step[i_, side_] := Module[{p = positions[[i]], before = current[[side]], after = terms[[i + 2 - side]]},
        If[p =!= {}, after = ReplacePart[before, p -> Extract[after, p]]];
        current[[side]] = after;
        <|"Before" -> before, "After" -> after, "Side" -> side - 1,
            "PosPath" -> p, "RuleIndices" -> indices[i]|>
    ];
    steps = Join[step[#, 1]& /@ forward, step[#, 2]& /@ Reverse[deferred]];
    If[First[current] === Last[current], buildCEngineChain[steps, target, rules], $Failed]
]

(* Cross from a left path to a reversed right path at their common term.
   Every route pays for one crossing, so shortest paths minimize rewrites. *)
shortDirectedGraph[graph_, positions_, rules_] := Module[{edges, limit, sites},
    limit = Max[1, Quotient[8192, 2 Max[1, Length[positions] Length[rules]]]];
    sites[pair_] := sites[pair] = shortTermSites[pair, positions[pair], limit];
    edges = Flatten[Table[
        With[{a = First[step], b = Last[step]},
            If[ ! AnyTrue[sites[pair], ! MissingQ[identifyRule[a, #, b, rules]]&], {},
                {DirectedEdge[shortLeft[a], shortLeft[b]],
                    DirectedEdge[shortRight[b], shortRight[a]]}
            ]
        ],
        {pair, Keys[positions]}, {step, {pair, Reverse[pair]}}
    ]];
    Graph[Join[edges, DirectedEdge[shortLeft[#], shortRight[#]]& /@ VertexList[graph]]]
]

shortLemmaForms[rows_, variables_, includeAxioms_:False] := Module[{
    free = <||>, input, statements = <||>, forms
},
    Do[
        input = Lookup[Lookup[rows[key], "Proof", <||>], "Input", None];
        If[ MemberQ[{"Axiom", "CriticalPairLemma"}, First[key]] ||
            (First[key] === "SubstitutionLemma" && KeyExistsQ[free, input]),
            free[key] = True;
            If[includeAxioms || First[key] =!= "Axiom",
                forms = atpAlphaForms[Replace[rows[key]["Statement"],
                    HoldForm[e_] :> Hold[e]], variables];
                If[Length[forms] === 2, statements[key] = forms]
            ]
        ],
        {key, Keys[rows]}
    ];
    statements
]

shortGroundLemmas[rows_, variables_, includeAxioms_:False] :=
    ((List @@ First[#]) /. atpAlphaVar[i_] :> variables[[i]])& /@
        shortLemmaForms[rows, variables, includeAxioms]

shortPatterns[pairs_, variables_] :=
    pairs /. Thread[variables -> (Pattern[#, _]& /@ variables)]

shortVariants[eq_, variables_, names_] := Module[{orders, vars, letters, observed, rotations},
    letters = (variables /@ #)& /@ eq;
    orders = DeleteDuplicates[Cases[Values[letters],
        {x_, y_} /; x =!= y && Sort[x] === Sort[y] && Length[x] <= 3 :> Length[x]]];
    observed = Cases[Values[letters], {x_, y_} /; Length[x] > 3 && x =!= y && Sort[x] === Sort[y] :>
        (AssociationThread[x, Range[Length[x]]] /@ y)];
    rotations = GroupBy[Join[observed, Ordering /@ observed], Length,
        Keys[TakeLargest[Counts[#], UpTo[5]]]&];
    Catenate[Table[
        vars = letters[key];
        With[{v = DeleteDuplicates[Catenate[SortBy[vars, Length]]]},
            Table[{key, eq[key] /. Thread[v -> variant]},
                {variant, Which[
                    Length[v] > Max[Length /@ vars], {},
                    MemberQ[orders, Length[v]], Permutations[names[Length[v]]],
                    KeyExistsQ[rotations, Length[v]],
                        With[{base = names[Length[v]]},
                            Prepend[base[[#]]& /@ rotations[Length[v]], base]],
                    First[vars] === Last[vars] || Length[First[vars]] =!= Length[Last[vars]],
                        {names[Length[v]]},
                    True, {}
                ]}
            ]
        ],
        {key, Keys[eq]}
    ]]
]

shortRepeated[targets_, instances_] := Select[Counts[Join[instances,
    Catenate[Level[#, {0, Infinity}]& /@ Catenate[targets]]]], # > 1&]

shortSharedPaths[equations_, repeated_Association, context_:{}, vars_:({}&)] := Module[{
    graph, path, groups, eligible, vertices, letters, links, crossings, edges,
    destinations, tree
},
    If[Length[repeated] < 2 || equations === {}, Return[{}]];
    edges = DeleteDuplicates[Join[equations, context]];
    graph = SimpleGraph[Graph[UndirectedEdge @@@ edges]];
    groups = Select[Intersection[#, Keys[repeated]]& /@ ConnectedComponents[graph],
        Length[#] > 1&];
    eligible = Keys[TakeLargest[KeyTake[repeated, Catenate[groups]], UpTo[32]]];
    If[Length[eligible] < 2, Return[{}]];
    vertices = VertexList[graph];
    letters = AssociationMap[vars, vertices];
    (* Follow rewrites backwards to an equation, cross that equation
       once, then follow rewrites forwards toward the other endpoint. *)
    links = Flatten[Table[
        With[{a = First[edge], b = Last[edge]},
            If[ ContainsAll[letters[a], letters[b]],
                {DirectedEdge[shortLeft[b], shortLeft[a]], DirectedEdge[shortRight[a], shortRight[b]]},
                {}
            ]
        ],
        {edge, Join[edges, Reverse /@ edges]}
    ]];
    crossings = DirectedEdge[shortLeft[First[#]], shortRight[Last[#]]]& /@
        Join[equations, Reverse /@ equations];
    graph = Graph[Join[shortLeft /@ vertices, shortRight /@ vertices],
        DeleteDuplicates[Join[links, crossings]]];
    destinations = GroupBy[Catenate[Subsets[Intersection[#, eligible], {2}]& /@ groups],
        First -> Last];
    SortBy[Catenate[KeyValueMap[Function[{start, ends},
        tree = FindShortestPath[graph, shortLeft[start], All];
        Table[
            path = First /@ tree[shortRight[end]];
            If[Length[path] >= 3 && DuplicateFreeQ[path], path, Nothing],
            {end, ends}
        ]
    ], destinations]], Length]
]

(* Start at a proved equation and extend the path outward on both sides. *)
shortPathMoves[path_, proved_, variables_, preferred_:<||>] := Module[{
    pivot, letters = variables /@ path, low = 1, high = Length[path] - 1, left, right, starts
},
    (* An outward rewrite cannot introduce a variable missing from its input. *)
    Do[
        If[ ! ContainsAll[letters[[i]], letters[[i + 1]]], low = i];
        If[ ! ContainsAll[letters[[i + 1]], letters[[i]]], high = Min[high, i]],
        {i, Length[path] - 1}
    ];
    (* Shorter paths may already have supplied an interior equation. *)
    Do[
        starts = Range[Max[1, low - span + 1], Min[high, Length[path] - span]];
        If[span > 1 && preferred =!= <||>,
            starts = SortBy[starts, -Total[Lookup[preferred, path[[{#, # + span}]], 0]]&]
        ];
        pivot = SelectFirst[starts, proved[path[[{#, # + span}]]]&];
        If[ ! MissingQ[pivot], left = pivot; right = pivot + span; Break[]],
        {span, If[Length[path] <= 12, Length[path] - 2, 1], 1, -1}
    ];
    If[ ! IntegerQ[left], Return[{}]];
    Join[
        {path[[left]], #}& /@ Partition[Drop[path, right - 1], 2, 1],
        {Last[path], #}& /@ Partition[Reverse[Take[path, left]], 2, 1]
    ]
]

shortNestedPairs[rows_] := Module[{keys, uses, step, pos, side, input, before, extract},
    extract[stmt_, i_] := Extract[stmt,
        Join[If[Head[stmt] === HoldForm, {1, i}, {i}], pos]];
    keys = Cases[Keys[rows], {"SubstitutionLemma" | "Conclusion", _}];
    uses = Counts[rows[#]["Proof"]["Construct"]& /@ keys];
    Table[
        step = rows[key]["Proof"];
        pos = Lookup[step, "Position", {}];
        If[pos === {} || uses[step["Construct"]] < 2, Nothing,
            side = step["Side"];
            input = rows[step["Input"]]["Statement"];
            before = If[Lookup[step, "InputOrientation", 1] === -1, 3 - side, side];
            {extract[input, before], extract[rows[key]["Statement"], side]}
        ],
        {key, keys}
    ]
]

shortJointPattern[t_, variables_, id_] := Module[{names},
    names = Table[Unique[], Length[variables]];
    With[{p = t /. Thread[variables -> (Pattern[#, _]& /@ names)], v = names},
        HoldPattern[p] :> {v, id}
    ]
]

shortJointEndpoints[targets_, equations_, vars_] := Module[{
    pairs, split, edges, routes, shared, known, axioms, groups, candidates, patterns, rules,
    matches, aligned
},
    edges = DeleteDuplicates[Select[Last /@ equations, Sort[vars[First[#]]] === Sort[vars[Last[#]]]&]];
    If[Length[edges] < 3, Return[<||>]];
    known = AssociationMap[True&, Catenate[edges]];
    patterns = Select[Keys[known], vars[#] =!= {}&];
    rules = MapIndexed[shortJointPattern[#, Sort[vars[#]], First[#2]]&, patterns];
    matches[t_] := matches[t] = ReplaceList[t, rules, 8];
    aligned[a_, b_] := If[rules === {}, {},
        Sort[patterns[[Last /@ #]]]& /@ Select[Tuples[{matches[a], matches[b]}],
            First[First[#]] === First[Last[#]] && Last[First[#]] =!= Last[Last[#]]&]
    ];
    split[{a_, b_}] := Which[
        a === b, {},
        KeyExistsQ[known, a] && KeyExistsQ[known, b], {Sort[{a, b}]},
        AtomQ[a] || AtomQ[b] || Head[a] =!= Head[b] || Length[a] =!= Length[b], aligned[a, b],
        True, Join[aligned[a, b], Catenate[split /@ Transpose[{List @@ a, List @@ b}]]]
    ];
    pairs = DeleteDuplicates[Catenate[split /@ Take[targets, UpTo[5]]]];
    If[Length[pairs] < 2, Return[<||>]];
    axioms = AssociationThread[Range[Length[edges]], edges];
    groups = shortPathGroups[Take[pairs, UpTo[5]], axioms];
    candidates = Catenate[Subsets[#, {2}]& /@ groups];
    shared = Catenate[Table[
        routes = shortPairRoutes[MapIndexed[{#2, #1}&, pair], axioms, {}, True];
        If[ListQ[routes], Keys[Select[Counts[Sort /@ Last /@ routes], # > 1&]], {}],
        {pair, candidates}
    ]];
    AssociationMap[2&, Catenate[shared]]
]

shortMineGround[rows_, targets_, variables_, offset_:0] := Module[{
    equations, rules, labels, n, mined = <||>, a, c, side, pair, step, entry, input, rule,
    patterns, instances, prefix, positions, edge, pos, ix, vars, repeated, preferred
},
    vars[t_] := DeleteDuplicates[Cases[t, s_Symbol /; MemberQ[variables, s], {-1}, Heads -> True]];
    equations = shortVariants[shortGroundLemmas[rows, variables, True], vars, Take[variables, #]&];
    If[equations === {}, Return[<||>]];
    patterns = shortPatterns[Last /@ equations, variables];
    instances = Catenate[Table[
        ConstantArray[stripPatterns[pat], Count[targets, pat, Infinity]],
        {pat, Select[DeleteDuplicates[Catenate[patterns]], ! FreeQ[#, _Pattern]&]}
    ]];
    repeated = Merge[{shortRepeated[targets, instances],
        shortJointEndpoints[targets, equations, vars]}, Max];
    If[Length[repeated] < 2, Return[<||>]];
    preferred = shortRepeated[Take[targets, UpTo[Max[1, Count[Keys[rows], {"Hypothesis", _}]]]], {}];
    rules = buildRuleList[patterns, First /@ equations];
    labels = GroupBy[rules, stripPatterns[#["OrientedStmt"]]&, First];
    prefix = {#["AxiomKey"], If[#["Direction"] === 1, 2, 1]}& /@ labels;
    positions = Last[shortGroundGraph[patterns, targets, rules]];
    n = Max[offset, Last /@ Keys[rows]];
    Do[
        Do[
            {a, edge} = move;
            c = Last[edge];
            If[KeyExistsQ[prefix, {a, c}], Continue[]];
            {input, side} = prefix[{a, First[edge]}];
            pos = {};
            If[ KeyExistsQ[labels, edge],
                rule = labels[edge],
                pos = positions[Sort[edge]];
                ix = identifyRule[First[edge], pos, c, rules];
                If[MissingQ[ix], Break[]];
                rule = rules[[ix]]
            ];
            pair = If[side === 2, {a, c}, {c, a}];
            step = <|"Position" -> Prepend[pos, side], "NewExpr" -> Inactive[Equal] @@ pair,
                "Rule" -> rule["Rule"]|>;
            entry = chainEntry[step, False, ++n, input, rule, 1];
            input = First[entry];
            mined[input] = Last[entry];
            prefix[{a, c}] = {input, side};
            prefix[{c, a}] = {input, 3 - side},
            {move, shortPathMoves[path, KeyExistsQ[prefix, #]&, vars, preferred]}
        ],
        {path, shortSharedPaths[Last /@ equations, repeated, Keys[positions], vars]}
    ];
    mined
]

shortReproveObject[p_, rows_, targets_, variables_] := Module[{axioms, mined, trial},
    axioms = KeySelect[rows, First[#] === "Axiom"&];
    mined = shortMineGround[axioms, targets, variables, Max[Last /@ Keys[rows]]];
    If[mined === <||>, Return[p]];
    (* Give premise-only derivations priority when resolving equivalent citations. *)
    trial = shortReduced[p, Join[axioms, mined, KeyDrop[rows, Keys[axioms]]]];
    If[shortScore[trial] =!= shortScore[p] && OrderedQ[{shortScore[trial], shortScore[p]}] &&
        Quiet[shortValid[trial]], trial, p]
]

shortUnusedRows[rows_, pairs_, variables_] := Module[{known, extra = <||>, n, stmt, forms},
    known = AssociationMap[True&, Catenate[Table[
        atpAlphaForms[Replace[rows[key]["Statement"], HoldForm[e_] :> Hold[e]], variables],
        {key, Cases[Keys[rows], {"Axiom", _}]}
    ]]];
    n = Max[Last /@ Keys[rows]];
    Do[
        If[ ! ContainsAll[variables, With[{p = pair}, proofCheckPatternNames[p]]], Continue[]];
        stmt = toHoldEq[Inactive[Equal] @@ pair];
        forms = atpAlphaForms[Replace[stmt, HoldForm[e_] :> Hold[e]], variables];
        If[KeyExistsQ[known, First[forms]], Continue[]];
        Do[known[form] = True, {form, forms}];
        extra[{"Axiom", ++n}] = <|"Statement" -> stmt, "Proof" -> <||>|>,
        {pair, pairs}
    ];
    extra
]

shortObjectSupport[rows_, lemmas_, variables_, pairs_, base_] := Module[{
    used = <||>, n = 0, proof, parents, labels, support
},
    Do[
        If[First[key] === "Axiom", used[key] = {0}; Continue[]];
        If[ ! KeyExistsQ[lemmas, key], Continue[]];
        proof = Lookup[rows[key], "Proof", <||>];
        parents = Values[KeyTake[proof, {"Input", "Construct", "MatchingConstruct"}]];
        (* The two rewrites of a critical pair are shared by all its uses. *)
        used[key] = Switch[First[key],
            "CriticalPairLemma", Union[{++n, ++n}, Flatten[used /@ parents]],
            _, Union[{++n}, Flatten[used /@ parents]]
        ],
        {key, Keys[rows]}
    ];
    labels = Association[Reverse[KeyValueMap[
        shortPatterns[#2, variables] -> used[#1]&, lemmas]]];
    support = AssociationMap[{0}&, Range[base]];
    Do[support[i] = labels[pairs[[i]]], {i, base + 1, Length[pairs]}];
    support
]

shortJointSupport[support_, rules_, chains_] := Module[{used, paid},
    used = Table[
        Flatten[Table[support[Last[rules[[step["RuleIdx"], "AxiomKey"]]]], {step, chain}]],
        {chain, chains}
    ];
    Table[
        paid = DeleteCases[Union[Catenate[Delete[used, i]]], 0];
        If[paid === {}, support, Complement[#, paid]& /@ support],
        {i, Length[chains]}
    ]
]

(* Recursive argument rewrites can introduce whole terms absent from the graph. *)
shortChainPositions[positions_, targets_, chains_] := Module[{
    result = positions, before, after, side, pair
},
    Do[
        before = targets[[i]];
        Do[
            after = List @@ step["NewExpr"];
            side = First[step["Position"]];
            pair = Sort[{before[[side]], after[[side]]}];
            If[ ! KeyExistsQ[result, pair], result[pair] = Rest[step["Position"]]];
            before = after,
            {step, chains[[i]]}
        ],
        {i, Length[chains]}
    ];
    result
]

shortObjectPositions[graph_, positions_, targets_] := Module[{parts, index, active},
    parts = ConnectedComponents[graph];
    index = Association[Catenate[MapIndexed[
        Function[{part, i}, (# -> First[i])& /@ part], parts]]];
    active = Select[targets, First[#] =!= Last[#] &&
        IntegerQ[index[First[#]]] && index[First[#]] === index[Last[#]]&];
    parts = Union[index /@ (First /@ active)];
    shortPathBlocks[KeySelect[positions, MemberQ[parts, index[First[#]]]&], active]
]

shortPathBlocks[selected_, active_] := Module[{links, marker, core},
    If[selected === <||>, Return[selected]];
    (* Close each possible path into a cycle for the block decomposition
       only. The proof search sees exclusively original rewrite edges. *)
    links = Catenate[MapIndexed[Function[{pair, i},
        UndirectedEdge[marker[i], #]& /@ pair], active]];
    core = KVertexConnectedComponents[Graph[Join[UndirectedEdge @@@ Keys[selected], links]], 2];
    core = AssociationMap[True&, Catenate[Select[core, MemberQ[#, _marker]&]]];
    KeySelect[selected, AllTrue[#, KeyExistsQ[core, #]&]&]
]

shortObjectEdges[positions_, rules_, base_:Infinity] := Module[{cache = <||>, sub, matches, limit, labels},
    limit = If[base === Infinity, 1, Max[1, Quotient[8192, 2 Max[1, Length[positions] Length[rules]]]]];
    matches[{a_, b_}] := Module[{i, id, rest},
        i = identifyRule[a, {}, b, rules];
        If[MissingQ[i], Return[{}]];
        id = Last[rules[[i, "AxiomKey"]]];
        If[id <= base, Return[{id}]];
        rest = Select[Range[i + 1, Length[rules]],
            Quiet[ReplaceAt[a, rules[[#, "Rule"]], {}]] === b&];
        Prepend[Last[rules[[#, "AxiomKey"]]]& /@ rest, id]
    ];
    Flatten[Table[
        labels = Table[
            sub = If[pos === {}, pair, Sort[Extract[#, pos]& /@ pair]];
            If[ ! KeyExistsQ[cache, sub],
                cache[sub] = Union[matches[sub], matches[Reverse[sub]]]
            ];
            cache[sub],
            {pos, shortTermSites[pair, positions[pair], limit]}
        ];
        {pair, #}& /@ Union[Catenate[labels]],
        {pair, Keys[positions]}
    ], 1]
]

shortCitationChoices[choices_, ids_] := Module[{rows, coverage, dominated},
    rows = Union[ids[[#]]]& /@ choices;
    coverage = GroupBy[Catenate[MapIndexed[Function[{row, i}, {#, First[i]}& /@ row], rows]],
        First -> Last];
    (* An axiom covering a superset of steps costs the same single row. *)
    dominated = Select[Keys[coverage], Function[id,
        AnyTrue[rows[[First[coverage[id]]]], Function[other,
            (Length[coverage[other]] > Length[coverage[id]] || other < id) &&
                ContainsAll[coverage[other], coverage[id]]]]
    ]];
    dominated = AssociationMap[True&, dominated];
    Select[#, Function[i, ! KeyExistsQ[dominated, ids[[i]]]]]& /@ choices
]

(* The citation matcher expects a leading side index, even for root rewrites. *)
shortTermSites[{a_, b_}, pos_, limit_] := If[limit === 1, {pos},
    Rest /@ shortCitationPositions[{a}, {b}, Prepend[pos, 1], limit]]

shortCitationPositions[before_, after_, pos_, limit_] := Module[{
    path = pos, positions = {pos}, a, b, changed
},
    While[Length[positions] < limit,
        a = Extract[before, path];
        b = Extract[after, path];
        If[AtomQ[a] || AtomQ[b] || Head[a] =!= Head[b] || Length[a] =!= Length[b], Break[]];
        changed = Select[Range[Length[a]], a[[#]] =!= b[[#]]&, 2];
        If[Length[changed] =!= 1, Break[]];
        path = Append[path, First[changed]];
        AppendTo[positions, path]
    ];
    Join[positions, Table[Take[pos, i],
        {i, Length[pos] - 1, Max[1, Length[pos] - limit + Length[positions]], -1}]]
]

shortGroundCitations[targets_, chains_, rules_] := Module[{
    ids, used, choices, before, after, positions, matches, support, plan, models, selected,
    index = 0, limit, options
},
    ids = Last /@ Lookup[rules, "AxiomKey"];
    used = Lookup[Catenate[chains], "RuleIdx"];
    If[Length[used] Length[rules] > 8192 || Length[Union[ids[[used]]]] < 2,
        Return[chains]];
    limit = Quotient[8192, Length[used] Length[rules]];
    matches[a_, b_] := matches[a, b] = Select[Range[Length[rules]],
        Quiet[ReplaceAt[a, rules[[#, "Rule"]], {}]] === b&];
    positions = Catenate[Table[
        before = targets[[i]];
        Table[
            after = List @@ step["NewExpr"];
            options = <|step["RuleIdx"] -> step["Position"]|>;
            Do[
                Do[If[ ! KeyExistsQ[options, id], options[id] = pos],
                    {id, matches[Extract[before, pos], Extract[after, pos]]}],
                {pos, shortCitationPositions[before, after, step["Position"], limit]}
            ];
            before = after;
            options,
            {step, chains[[i]]}
        ],
        {i, Length[chains]}
    ]];
    choices = Keys /@ positions;
    If[AllTrue[choices, Length[#] === 1&], Return[chains]];
    choices = shortCitationChoices[choices, ids];
    support = AssociationThread[Range[Length[rules]], List /@ ids];
    plan = shortPathGroupsByCost[shortPathChoices[choices, support], support];
    models = shortPathModels[plan, support, Length, 64];
    If[ ! ListQ[models],
        plan = shortChoiceComponents[plan, support];
        models = If[First[plan] > 256, shortMixedChoices[plan, support, Length, 256],
            shortChoiceMinimum[plan, support, Length]];
        If[models === None, Return[chains]]
    ];
    selected = First[models];
    If[Length[Union[ids[[selected]]]] >= Length[Union[ids[[used]]]], Return[chains]];
    Map[Function[step, With[{i = selected[[++index]]},
        Join[step, <|"RuleIdx" -> i, "Rule" -> rules[[i, "Rule"]],
            "Position" -> positions[[index]][i]|>]]], chains, {2}]
]

shortGround[p_, goals_, axioms_, reuse_:False, publish_:None] := Module[{
    targets = If[ListQ[goals], goals, {goals}], pairs, graph, positions, rules, chain,
    chains = {}, data, samples, variables, solved = {}, target, rows, hypotheses,
    directed = None, path, lemmas = <||>, mined = <||>, source = p, missing,
    best, trial, edges, support, weighted, prices, previous, passes, inputs, repeated
},
    If[ axioms === {} || ! MatchQ[axioms, {((Equal | Inactive[Equal])[_, _] |
            ForAll[_, (Equal | Inactive[Equal])[_, _]])..}], Return[$Failed]];
    pairs = Partition[kbcAxiomSides[axioms], 2];
    If[Length[pairs] =!= Length[axioms], Return[$Failed]];
    (* The checked hypotheses already name the arbitrary constants of universal goals. *)
    rows = Association[p[[4, "Proof"]]];
    hypotheses = Table[rows[{"Hypothesis", g}]["Statement"], {g, Length[targets]}];
    targets = Cases[hypotheses, HoldPattern[HoldForm[(Equal | Inactive[Equal])[l_, r_]]] :>
        {l, r}];
    If[ Length[targets] =!= Length[hypotheses] || ! FreeQ[targets, _Pattern | _Blank],
        Return[$Failed]
    ];
    variables = Join[Lookup[p[[4]], "Variables", {}], Lookup[p[[4]], "Constants", {}]];
    (* Do not turn a fixed letter in an existing proof into a variable. *)
    missing = Complement[With[{ps = pairs}, proofCheckPatternNames[ps]], variables];
    missing = Select[missing, FreeQ[rows, Verbatim[#]]&];
    If[ missing =!= {},
        source = ReplacePart[p, 4 -> Append[p[[4]], "Variables" ->
            Join[Lookup[p[[4]], "Variables", {}], missing]]];
        variables = Join[variables, missing]
    ];
    If[ reuse,
        mined = shortUnusedRows[rows, pairs, variables];
        inputs = Join[rows, mined];
        repeated = Join[targets, shortNestedPairs[rows]];
        mined = Join[mined, shortMineGround[inputs, repeated, variables]];
        lemmas = shortGroundLemmas[Join[rows, mined], variables];
        If[lemmas === <||>, Return[$Failed]];
        pairs = Join[pairs, Complement[shortPatterns[Values[lemmas], variables],
            pairs, Reverse /@ pairs]]
    ];
    rules = buildRuleList[pairs, Table[{"Axiom", i}, {i, Length[pairs]}]];
    samples = Cases[Lookup[Values[rows], "Statement"],
        HoldPattern[HoldForm[Equal[l_, r_]]] /;
            FreeQ[HoldComplete[l, r], _Pattern | Alternatives @@ variables] :> {l, r}];
    samples = Join[samples, shortObjectInstances[Join[targets, samples], pairs]];
    {graph, positions} = shortGroundGraph[pairs, targets, rules, samples, True];
    If[Length[Select[VertexList[graph], ! AtomQ[#]&, 2]] === 2,
        {graph, positions} = shortObjectLift[targets, graph, positions]
    ];
    Do[
        target = targets[[g]];
        chain = shortGroundSteps[graph, First[target], Last[target], positions];
        If[chain === $Failed, Continue[]];
        chain = shortGroundChain[chain, target, rules];
        If[ chain === $Failed,
            If[directed === None, directed = shortDirectedGraph[graph, positions, rules]];
            path = shortGroundSteps[directed, First[target], Last[target], positions, True];
            If[path === $Failed, Continue[]];
            chain = shortGroundChain[path, target, rules]
        ];
        If[chain === $Failed, Continue[]];
        AppendTo[solved, g];
        AppendTo[chains, chain],
        {g, Length[targets]}
    ];
    If[solved === {},
        If[reuse && IntersectingQ[Keys[lemmas], Keys[rows]],
            trial = shortReproveObject[source, inputs, repeated, variables];
            If[trial =!= source, Return[trial]]
        ];
        Return[$Failed]
    ];
    If[ ! reuse && (! FreeQ[pairs, _Pattern] || AnyTrue[Catenate[pairs], ! AtomQ[#]&]),
        chains = shortGroundCitations[targets[[solved]], chains, rules]
    ];
    data = assembleGoalsDataset[pairs, targets[[solved]], chains, rules];
    If[ ! reuse && Length[solved] === Length[targets],
        Return[ReplacePart[source, {4, "Proof"} -> data]]
    ];
    best = shortMixRows[source, Association[data], solved, Keys[lemmas], mined];
    If[Length[lemmas] < 2, Return[best]];
    If[publish =!= None && best =!= source, publish[best]];
    If[IntersectingQ[Keys[lemmas], Keys[rows]],
        trial = shortReproveObject[source, inputs, repeated, variables];
        If[trial =!= source,
            previous = best;
            best = shortRouteChoice[best, trial];
            If[publish =!= None && best =!= previous, publish[best]]
        ]
    ];
    positions = shortChainPositions[positions, targets[[solved]], chains];
    If[Length[positions] > EdgeCount[graph], graph = Graph[UndirectedEdge @@@ Keys[positions]]];
    positions = shortObjectPositions[graph, positions, targets[[solved]]];
    If[positions === <||> || Length[positions] > 512, Return[best]];
    support = shortObjectSupport[Join[rows, mined], lemmas, variables, pairs, Length[axioms]];
    edges = shortObjectEdges[positions, rules, Length[axioms]];
    prices = ConstantArray[support, Length[chains]];
    weighted = chains;
    passes = If[2 <= Length[chains] <= 5, 2, 1];
    Do[
        previous = weighted;
        If[pass === 2, prices = shortJointSupport[support, rules, previous]];
        Do[
            If[pass === 2 && prices[[i]] === support, Continue[]];
            target = targets[[solved[[i]]]];
            path = shortKnownPath[target, edges, prices[[i]]];
            If[path === {}, Continue[]];
            chain = shortGroundChain[{Last[#], positions[Sort[#]]}& /@
                Partition[Prepend[First /@ path, First[target]], 2, 1],
                target, rules, Last /@ path];
            If[chain =!= $Failed, weighted[[i]] = chain],
            {i, Length[solved]}
        ];
        If[weighted === previous || weighted === chains, Continue[]];
        data = assembleGoalsDataset[pairs, targets[[solved]], weighted, rules];
        trial = shortMixRows[source, Association[data], solved, Keys[lemmas], mined];
        best = shortRouteChoice[best, trial];
        If[pass < passes && publish =!= None && best =!= source, publish[best]],
        {pass, passes}
    ];
    best
]

shortReuseKey[p_] := Module[{variables, rows, lemmas, samples},
    variables = Join[Lookup[p[[4]], "Variables", {}], Lookup[p[[4]], "Constants", {}]];
    rows = Association[p[[4, "Proof"]]];
    lemmas = Union[First[Sort[#]]& /@ Values[shortLemmaForms[rows, variables]]];
    samples = Sort[Function[{l, r}, First[Sort[atpAlphaForms[Hold[Equal[l, r]], variables]]]] @@@
        shortNestedPairs[rows]];
    {lemmas, samples}
]

shortProjectedBound[targets_, axioms_] := Module[{
    encode, eq, rules, order, parts, literal = 0, rigid
},
    If[ ! MatchQ[Join[targets, axioms], {((Equal | Inactive[Equal])[_, _] |
        HoldPattern[ForAll[_Symbol | {__Symbol}, (Equal | Inactive[Equal])[_, _]]])..}],
        Return[None]];
    encode[Verbatim[Pattern][v_Symbol, Verbatim[Blank][]]] := "X" <> Context[v] <> SymbolName[v];
    encode[s_Symbol] := shortNode[s];
    encode[t : (_Integer | _Rational | _Real | _String)] :=
        encode[t] = shortNode[shortLiteral[++literal]];
    encode[f_Symbol[args__]] :=
        shortNode[shortSlot[f, Length[{args}]], Sequence @@ (encode /@ {args})];
    eq = encode /@ kbcAxiomSides[axioms];
    parts = encode /@ kbcAxiomSides[targets];
    If[Length[eq] =!= 2 Length[axioms] || Length[parts] =!= 2 Length[targets] ||
        ! FreeQ[{eq, parts}, _encode], Return[None]];
    rigid[s_] := rigid[s] = shortNode[shortRigid[++literal]];
    parts = Partition[parts /. s_String :> rigid[s], 2];
    If[AnyTrue[parts, First[#] === Last[#]&], Return[None]];
    rules = AssociationThread[Range[Length[axioms]], Partition[eq, 2]];
    rules = shortRelevantRules[Catenate[parts], rules];
    If[rules === <||>, Return[None]];
    If[shortVars[Values[rules]] === {},
        parts = shortGroundParts[#, rules]& /@ parts,
        order = shortArgumentOrders[rules];
        If[order === None, Return[None]];
        rules = shortFilePattern /@ shortReorder[rules, order];
        parts = shortHeadParts[#, rules]& /@ shortReorder[parts, order]
    ];
    If[AnyTrue[parts, ! ListQ[#] || # === {}&], Return[None]];
    If[ ! ContainsAll[Catenate[Values[rules]], Catenate[Last /@ Catenate[parts]]], Return[None]];
    shortRouteBound[Last /@ Catenate[parts], rules, Length[targets]]
]

shortObjectBound[goals_, axioms_] := Module[{
    targets = If[ListQ[goals], goals, {goals}], eq, roots, heads, split, parts
},
    If[ ! FreeQ[{targets, axioms}, _Pattern | _Blank], Return[None]];
    If[ ! MatchQ[Join[targets, axioms], {((Equal | Inactive[Equal])[_, _])..}],
        Return[shortProjectedBound[targets, axioms]]];
    eq = Select[List @@@ axioms, First[#] =!= Last[#]&];
    If[eq === {} || AnyTrue[targets, First[#] === Last[#]&], Return[None]];
    roots = Union[Catenate[eq]];
    heads = AssociationMap[True&, Head /@ roots];
    split[{a_, b_}] := Which[
        a === b, {},
        AtomQ[a] || AtomQ[b] || Head[a] =!= Head[b] || Length[a] =!= Length[b] ||
            KeyExistsQ[heads, Head[a]], {Sort[{a, b}]},
        True, Catenate[split /@ Transpose[{List @@ a, List @@ b}]]
    ];
    parts = Catenate[split /@ (List @@@ targets)];
    If[ ! ContainsAll[roots, Catenate[parts]] ||
        IntersectingQ[roots, Level[roots, {2, Infinity}]],
        Return[shortProjectedBound[targets, axioms]]];
    shortRouteBound[parts, AssociationThread[Range[Length[eq]], eq], Length[targets]]
]

shortRouteBound[parts_, rules_, goals_] := Module[{
    pairs = DeleteDuplicates[Sort /@ parts], graph, distance, cost, routes, groups, leaves, tree
},
    graph = Graph[UndirectedEdge @@@ DeleteDuplicates[Sort /@ Values[rules]]];
    groups = If[Length[pairs] === 1, {pairs}, shortPathGroups[pairs, rules]];
    routes = shortRootRoutes[MapIndexed[{#2, #1}&, parts], rules, {}, groups];
    If[routes === None,
        tree = shortTreePaths[parts, rules];
        If[tree === None, Return[None]];
        leaves = Length[tree[[2]]];
        cost = leaves + Last[tree];
        Return[{cost, cost + leaves + goals}]
    ];
    pairs = DeleteDuplicates[Sort /@ Last /@ routes];
    distance = Total[GraphDistance[graph, First[#], Last[#]]& /@ pairs];
    If[ ! IntegerQ[distance], Return[None]];
    cost = distance + Length[routes] - Length[pairs];
    leaves = cost - Length[parts] + Length[groups];
    {cost, cost + leaves + goals}
]

TShortenProof[p : HoldPattern[ProofObject["EquationalLogic", _, _, _Association]],
    OptionsPattern[]] := Module[
    {best = shortPrune[p], seconds = OptionValue[TimeConstraint], method = OptionValue[Method],
        score, floor, accept, consider, axioms, goals, used, refine, start, deadline, seen = <||>,
        bound = None, done},
    If[ FailureQ[best], Return[best]];
    If[ ! (NumberQ[seconds] && TrueQ[seconds >= 0]) ||
        ! MemberQ[{Automatic, "Portfolio", "AllPresets"}, method],
        Return[Failure["InvalidProofOptions", <||>]]
    ];
    score = shortScore[best];
    floor = Count[Keys[p[[4, "Proof"]]], {"Hypothesis", _}];
    If[seconds == 0 || (First[score] <= floor && Last[score] <= 2 floor + 1), Return[best]];
    goals = With[{g = p[[2]]}, atpNormalizeConj[g]];
    (* A late axiom can simplify away during intake. Give unused axioms the first chance. *)
    used = atpUsedAxioms[best];
    axioms = Flatten[{p[[3]]}];
    If[ ListQ[used],
        axioms = axioms[[Ordering[Boole[MemberQ[used, Verbatim[#]]]& /@ axioms]]]
    ];
    axioms = With[{ax = axioms}, atpNormalizeAxioms[ax]];
    done[] := First[score] <= floor || score === bound;
    (* Only the dataset crosses from the new search. Replay it against the original problem. *)
    consider[proof_] := Module[{trial, cost, combined},
        trial = Quiet[shortPrune[ReplacePart[p, 4 -> proof[[4]]]]];
        If[ MatchQ[trial, _ProofObject],
            cost = shortScore[trial];
            If[ floor > 1 && Min[First[cost], First[score]] > floor,
                combined = shortCombine[best, trial];
                If[ OrderedQ[{shortScore[combined], cost}],
                    trial = combined;
                    cost = shortScore[combined]
                ]
            ];
            If[ cost =!= score && OrderedQ[{cost, score}], best = trial; score = cost]
        ];
        trial
    ];
    (* Save the verified unweighted candidate before the optional weighted
       search can run out of time. *)
    refine[proof_, reuse_] := Module[{saved = None, keep, result},
        keep[q_] := (saved = q; consider[q]);
        result = shortGround[proof, goals, axioms, reuse, keep];
        If[MatchQ[result, _ProofObject] && result =!= proof && result =!= saved, consider[result]]
    ];
    accept[proof_] := Module[{trial = consider[proof], key, remaining},
        remaining = deadline - AbsoluteTime[];
        If[MatchQ[trial, _ProofObject] && ! done[] && remaining > 0,
            TimeConstrained[
                key = shortReuseKey[trial];
                If[ key =!= {{}, {}} && ! KeyExistsQ[seen, key],
                    seen[key] = True;
                    refine[trial, True]
                ],
                atpScheduleSlice[remaining, {1, 3}, 1], Null
            ]
        ];
        done[]
    ];
    start = AbsoluteTime[];
    deadline = start + seconds;
    Quiet[TimeConstrained[
        If[First[score] <= floor, refine[p, False], bound = shortObjectBound[goals, axioms]];
        Do[
            If[done[], Break[]];
            refine[p, reuse];
            If[reuse && ! done[], seen[shortReuseKey[p]] = True],
            {reuse, {False, True}}
        ],
        atpScheduleSlice[seconds, {1, 3}, 1], Null
    ]];
    If[done[], Return[best]];
    seconds -= AbsoluteTime[] - start;
    If[seconds <= 0, Return[best]];
    Quiet[atpProveBundle[goals, axioms, Method -> method, TimeConstraint -> seconds,
        "AcceptProof" -> accept]];
    best
]

TShortenProof[_ProofObject, OptionsPattern[]] := Failure["UnsupportedProofObject", <||>]

Options[TShortenProof] = {
    TimeConstraint -> 5, Method -> Automatic,
    "Hints" -> {}, MaxIterations -> 3, "SearchDepth" -> 5, "TermLimit" -> 7, "StateLimit" -> 25000
};

(* Variables are strings. Function symbols never become kernel symbols. *)
shortTerm[s_] := Module[{tokens, i = 1, read, term},
    tokens = StringCases[s, RegularExpression["[A-Za-z][A-Za-z0-9_]*|[(),]"]];
    If[ StringJoin[tokens] =!= StringDelete[s, Whitespace], shortFail["UnsupportedTerm"]];
    read[] := Module[{name, args},
        If[ i > Length[tokens] || ! LetterQ[StringTake[tokens[[i]], 1]], shortFail["InvalidTerm"]];
        name = tokens[[i++]];
        If[ UpperCaseQ[StringTake[name, 1]], Return[name]];
        If[ i > Length[tokens] || tokens[[i]] =!= "(", Return[shortNode[name]]];
        i++;
        args = {read[]};
        While[i <= Length[tokens] && tokens[[i]] === ",", i++; AppendTo[args, read[]]];
        If[ i > Length[tokens] || tokens[[i++]] =!= ")", shortFail["InvalidTerm"]];
        shortNode[name, Sequence @@ args]
    ];
    term = read[];
    Clear[read];
    If[ i <= Length[tokens], shortFail["InvalidTerm"]];
    term
]
shortText[s_String] := s
shortText[shortNode[f_]] := f
shortText[shortNode[f_, args__]] := f <> "(" <> StringRiffle[shortText /@ {args}, ","] <> ")"
shortSize[t_] := Count[t, shortNode[_, __], {0, Infinity}]
shortVars[t_] := DeleteDuplicates[Cases[t,
    s_String /; UpperCaseQ[StringTake[s, 1]], {0, Infinity}]]
shortKey[p_] := First[Sort[Map[Function[q, With[{v = shortVars[q]},
    q /. Thread[v -> Range[Length[v]]]]], {p, Reverse[p]}]]]

shortTrace[text_] := Module[{lines, index, start, goal, mid, stop, pair, rows, chain, prev,
    row, parsed, eq, target, ids = <||>, axioms = <||>, leaves = {}, leaf},
    lines = DeleteCases[StringTrim /@ StringSplit[text, "\n"], ""];
    index[name_] := With[{hits = Flatten[Position[lines, s_String /; StringStartsQ[s, "cnf(" <> name <> ","]]]},
        If[Length[hits] === 1, First[hits], shortFail["UnsupportedCompletionTrace", <|"Record" -> name|>]]
    ];
    leaf = RegularExpression["^cnf\\((t[0-9]+), axiom, "];
    start = FirstPosition[lines, s_String /; StringContainsQ[s, leaf]];
    If[MissingQ[start], shortFail["UnsupportedCompletionTrace"]];
    start = First[start];
    goal = index["goal_0"];
    mid = If[AnyTrue[lines, StringStartsQ["cnf(f1,"]], index["f1"], goal];
    stop = index["contradiction_0"];
    If[ ! (start < mid <= goal < stop) ||
        ! AllTrue[Drop[lines, stop], StringStartsQ["%"]], shortFail["UnsupportedCompletionTrace"]];
    pair[i_, sign_] := Module[{fields, parts},
        fields = atpTstpSplit[StringTake[lines[[i]], {5, -3}]];
        If[Length[fields] =!= 4, shortFail["UnsupportedEquation"]];
        parts = StringCases[fields[[3]], RegularExpression["^(.+?)\\s*(!?=)\\s*(.+)$"] ->
            {"$1", "$2", "$3"}];
        If[ ! MatchQ[parts, {{_, sign, _}}], shortFail["UnsupportedEquation"]];
        shortTerm /@ parts[[1, {1, 3}]]
    ];
    target = pair[goal, "!="];
    If[shortVars[target] =!= {}, shortFail["NonGroundGoal"]];
    prev = "goal_0";
    row[i_, negative_] := Module[{name, kind, refs},
        parsed = StringCases[lines[[i]], leaf -> "$1"];
        If[ ! negative && parsed =!= {},
            If[ ! StringContainsQ[lines[[i]], ", file("], shortFail["UnsupportedAxiomSource"]];
            name = First[parsed];
            If[KeyExistsQ[ids, name], shortFail["DuplicateInference"]];
            ids[name] = pair[i, "="];
            axioms[name] = ids[name];
            AppendTo[leaves, lines[[i]]];
            Return[Nothing]
        ];
        parsed = StringCases[lines[[i]], RegularExpression[
            "^cnf\\((\\w+), plain, .+, inference\\((cp|rw|orient|instantiate), \\[status\\(thm\\)\\], \\[([\\w, ]+)\\]\\)\\)\\.$"] ->
            {"$1", "$2", "$3"}];
        If[ Length[parsed] =!= 1, shortFail["UnsupportedInference"]];
        {name, kind, refs} = First[parsed];
        refs = StringTrim /@ StringSplit[refs, ","];
        eq = pair[i, If[negative, "!=", "="]];
        If[ KeyExistsQ[ids, name], shortFail["DuplicateInference"]];
        If[ negative,
            If[ kind =!= "rw" || Length[refs] =!= 2 || First[refs] =!= prev ||
                ! ListQ[ids[Last[refs]]], shortFail["InvalidGoalChain"]];
            prev = name;
            ids[name] = False;
            {eq, Last[refs]},
            If[ ! AllTrue[refs, ListQ[ids[#]]&], shortFail["InvalidParents"]];
            ids[name] = eq;
            {name, eq, kind, refs}
        ]
    ];
    rows = Table[row[i, False], {i, start, mid - 1}];
    chain = Table[row[i, True], {i, goal + 1, stop - 1}];
    If[ lines[[stop]] =!= shortEnd[prev], Module[{refs, rule, last},
        refs = StringCases[lines[[stop]], RegularExpression["\\[(\\w+), (\\w+)\\]\\)\\)\\.$"] -> {"$1", "$2"}];
        If[ ! MatchQ[refs, {{prev, _String}}] ||
            lines[[stop]] =!= shortInference["contradiction_0", "$false", "resolution", First[refs]],
            shortFail["InvalidContradiction"]
        ];
        rule = refs[[1, 2]];
        last = If[chain === {}, target, chain[[-1, 1]]];
        If[ ! ListQ[ids[rule]] || ! shortInstanceQ[ids[rule], last],
            shortFail["InvalidContradiction"]
        ];
        (* Count the last use of the equation once, as in a root rewrite. *)
        AppendTo[chain, {{Last[last], Last[last]}, rule}]
    ]];
    <|"Prefix" -> Join[Take[lines, start - 1], leaves], "Middle" -> lines[[mid ;; goal]],
        "Tail" -> Drop[lines, stop], "Axioms" -> axioms, "Goal" -> target, "Rows" -> rows, "Chain" -> chain,
        "Score" -> {Length[chain] + Count[rows, {_, _, Except["orient"], _}],
            Count[rows, {_, _, "cp", _}], Length[lines]}|>
]
shortEnd[prev_] := "cnf(contradiction_0, plain, $false, inference(trivial_inequality_removal, [status(thm)], [" <> prev <> "]))."

shortRule[{l_, r_}, n_] := Module[{v = shortVars[l], vars, lhs, rhs},
    If[ ! ContainsAll[v, shortVars[r]], Return[Nothing]];
    vars = Table[Unique[], Length[v]];
    lhs = l /. Thread[v -> (Pattern[#, _]& /@ vars)];
    rhs = r /. Thread[v -> vars];
    With[{a = lhs, b = rhs}, HoldPattern[a] :> {b, n}]
]

(* Recover erased arguments together from a single occurrence. The remaining
   variables still match the current term at each application of the rule. *)
shortExpansions[{l_, r_}, n_, samples_, limit_, hints_:{}] := Module[{
    missing, extract, bindings, smallest, extra, copies, size, room
},
    missing = Complement[shortVars[r], shortVars[l]];
    If[ missing === {} || shortSize[l] > 12 || shortSize[r] > Min[limit, 12], Return[{}]];
    extract = shortRule[{r, missing}, n];
    room = limit - shortSize[r];
    copies = Count[r, #, {0, Infinity}]& /@ missing;
    size[tuple_] := copies . (shortSize /@ tuple);
    smallest[sets_, count_] := Select[TakeSmallestBy[sets, size, UpTo[count]], size[#] <= room&];
    bindings = smallest[DeleteDuplicates[First /@ Cases[samples, extract]], 4];
    If[Length[bindings] < 4 && hints =!= {},
        extra = Complement[First /@ Cases[hints, extract], bindings];
        extra = Select[extra, shortVars[#] === {}&];
        bindings = Join[bindings, smallest[extra, 4 - Length[bindings]]]
    ];
    shortRule[{l, r /. Thread[missing -> #]}, n]& /@ bindings
]

shortEdits[t_, rules_, limit_] := Flatten[Table[
    Map[Function[edit, With[{u = If[pos === {}, First[edit], ReplacePart[t, pos -> First[edit]]]},
        If[u =!= t && shortSize[u] <= limit, {u, Last[edit]}, Nothing]
    ]], ReplaceList[If[pos === {}, t, Extract[t, pos]], rules]],
    {pos, Position[t, _shortNode, {0, Infinity}, Heads -> False]}
], 1]

shortRadius[start_, rules_, depth_, limit_, states_, support_, charge_:Length,
    save_:None, cross_:None] := Module[{
    seen = <|start -> {{{}, {}}}|>, level = {start}, next, u, paths, used, active, rank, second
},
    rank[p_] := Length[First[p]] + charge[Last[p]];
    Do[
        next = <||>;
        Do[
            active = Select[seen[t], Length[First[#]] === d - 1&];
            If[active === {}, Continue[]];
            Do[
                u = First[e];
                If[ ! KeyExistsQ[seen, u],
                    If[Length[seen] >= states,
                        If[cross =!= None, cross[t, u, Last[e]]];
                        Continue[]
                    ];
                    seen[u] = {}
                ];
                paths = seen[u];
                (* A shorter route can still cost more if it needs extra lemmas. *)
                Do[
                    used = Union[Last[p], support[Last[e]]];
                    If[AnyTrue[paths, ContainsAll[used, Last[#]]&], Continue[]];
                    paths = DeleteCases[paths, q_ /; Length[First[q]] === d &&
                        ContainsAll[Last[q], used]];
                    AppendTo[paths, {Append[First[p], e], used}];
                    If[ Length[paths] > 2,
                        paths = SortBy[paths, {Length[First[#]]&, rank}];
                        second = First[MinimalBy[Rest[paths], rank]];
                        If[save =!= None,
                            save[start, First[If[paths[[2]] === second, paths[[3]], paths[[2]]]]]
                        ];
                        paths = {First[paths], second}
                    ],
                    {p, active}
                ];
                If[paths =!= seen[u], seen[u] = paths; next[u] = True],
                {e, shortEdits[t, rules, limit]}
            ],
            {t, level}
        ];
        If[next === <||>, Break[]];
        level = Keys[next];
        If[Length[seen] >= states && AllTrue[Values[support], Length[#] === 1&],
            If[cross === None, Break[]];
            level = Take[level, UpTo[256]]
        ],
        {d, depth}
    ];
    seen
]

shortRadii[goal_, rules_, depth_, limit_, states_, support_, charge_] := Module[{
    left, right, save, extra = <||>, edges, displaced = <||>, meetings, passes,
    cross, links = <||>, frontier, missed = <||>, pairs = <||>, u, slots = 128, retain,
    skipped = <||>, recover, retries = 32, remember, checks = 4096
},
    save[start_, path_] := If[Length[extra] + Length[path] <= 512,
        edges = MapThread[List, {Sort /@ Partition[Prepend[First /@ path, start], 2, 1],
            Last /@ path}];
        Do[extra[e] = True, {e, edges}];
        displaced[First[Last[path]]] = True
    ];
    retain[t_, v_, id_] := Module[{prior = Lookup[missed, Key[v], {}], kept},
        If[AnyTrue[prior, MemberQ[First[#], t] && ContainsAll[support[id], support[Last[#]]]&],
            Return[Null]];
        kept = Select[prior, ! MemberQ[First[#], t] || ! ContainsAll[support[Last[#]], support[id]]&];
        If[Length[kept] < 2 && (slots > 0 || Length[kept] < Length[prior]),
            slots += Length[prior] - Length[kept] - 1;
            missed[v] = Append[kept, {Sort[{t, v}], id}]
        ]
    ];
    remember[t_, key_] := With[{prior = Lookup[skipped, key, {}]},
        If[Length[prior] < 2 && ! MemberQ[prior, t] && (prior =!= {} || Length[skipped] < 512),
            skipped[key] = Append[prior, t]]
    ];
    (* Confirm both ends before spending a pair slot. *)
    recover[v_] := Block[{slots = 2},
        Do[
            retries--;
            Do[If[First[e] === v, retain[source, v, Last[e]]], {e, shortEdits[source, rules, limit]}],
            {source, Take[Lookup[skipped, Hash[v], {}], UpTo[retries]]}
        ];
        Lookup[missed, Key[v], {}]
    ];
    cross[t_, v_, id_] := If[Length[links] < 256,
        Which[
            KeyExistsQ[left, v], links[{Sort[{t, v}], id}] = True,
            Length[left] >= states && (slots > 0 || KeyExistsQ[missed, v]), retain[t, v, id],
            Length[left] >= states && checks > 0, checks--; remember[t, Hash[v]]
        ]
    ];
    left = shortRadius[First[goal], rules, depth, limit, states, support, charge, save];
    right = shortRadius[Last[goal], rules, depth, limit, states, support, charge, save, cross];
    If[Length[left] >= states && Length[links] < 256,
        (* The reverse edit may require an erased variable that the second radius cannot bind. *)
        frontier = Select[Reverse[Keys[left]], Length[left[#][[1, 1]]] < depth&, 256];
        Do[
            If[Length[links] >= 256, Break[]];
            Do[
                If[Length[links] >= 256, Break[]];
                u = First[e];
                If[KeyExistsQ[left, u], Continue[]];
                Which[
                    KeyExistsQ[right, u], links[{Sort[{t, u}], Last[e]}] = True,
                    Length[pairs] < 128 && (KeyExistsQ[missed, u] || (retries > 0 && skipped =!= <||>)),
                        Do[
                            If[Length[pairs] < 128 && ! MemberQ[First[other], t],
                                pairs[{{Sort[{t, u}], Last[e]}, other}] = True
                            ],
                            {other, Lookup[missed, Key[u], recover[u]]}
                        ]
                ],
                {e, shortEdits[t, rules, limit]}
            ],
            {t, frontier}
        ]
    ];
    (* Give direct crossings priority and only admit complete two-edge joins. *)
    Do[
        If[Length[links] > 254, Break[]];
        Do[links[e] = True, {e, pair}],
        {pair, Keys[pairs]}
    ];
    If[links =!= <||>, extra = Join[extra, links]];
    If[extra === <||>, Return[{left, right, {}}]];
    If[displaced === <||>, Return[{left, right, shortConnect[goal, Keys[extra], left, right]}]];
    passes[path_] := AnyTrue[Most[First[path]], KeyExistsQ[displaced, First[#]]&];
    meetings = Select[Intersection[Keys[left], Keys[right]],
        AnyTrue[Join[left[#], right[#]], First[#] =!= {} && passes[#]&]&, 64];
    {left, right, shortConnect[goal, Keys[extra], left, right, {}, meetings]}
]

shortJoin[left_, right_, bound_, charge_:Length] := Module[{best = bound, join = None, score},
    Do[
        score = Length[First[l]] + Length[First[r]] + charge[Union[Last[l], Last[r]]];
        If[score < best, best = score; join = {First[l], First[r]}],
        {t, Intersection[Keys[left], Keys[right]]}, {l, left[t]}, {r, right[t]}
    ];
    join
]

(* Only a single changed side of a checked disequality gives a rewrite edge. *)
shortEdges[source_, names_] := Module[{prev = source["Goal"], pair, edge},
    Table[
        pair = First[step];
        edge = Which[
            prev[[1]] === pair[[1]], {prev[[2]], pair[[2]]},
            prev[[2]] === pair[[2]], {prev[[1]], pair[[1]]},
            prev[[1]] === pair[[2]], {prev[[2]], pair[[1]]},
            prev[[2]] === pair[[1]], {prev[[1]], pair[[2]]},
            True, {}
        ];
        prev = pair;
        If[Length[DeleteDuplicates[edge]] === 2, {Sort[edge], names[Last[step]]}, Nothing],
        {step, source["Chain"]}
    ]
]

shortConnect[goal_, edges_, left_, right_, skip_:{}, more_:{}] := Module[{terms, sideEdges},
    terms = DeleteDuplicates[Join[Flatten[First /@ edges, 1], more]];
    If[skip =!= {}, terms = Complement[terms, skip]];
    sideEdges[start_, reached_] := Flatten[Table[
        With[{path = First[p]},
            MapThread[List, {
                Sort /@ Partition[Prepend[First /@ path, start], 2, 1],
                Last /@ path
            }]
        ],
        {t, Select[terms, KeyExistsQ[reached, #]&]}, {p, reached[t]}
    ], 2];
    Join[edges, sideEdges[First[goal], left], sideEdges[Last[goal], right]]
]

(* Also allow a step from the interior to a reached term without expanding it. *)
shortInterior[vertices_, rules_, limit_, goal_:{}, left_:<||>, right_:<||>, budget_:0] := Module[{
    terms = DeleteDuplicates[vertices], known, edits = <||>, edges, u, save, key,
    skipped = <||>, repeated = <||>, retry = <||>, checks = 4096
},
    known = AssociationMap[True&, terms];
    save[t_, v_, id_] := (
        If[ ! KeyExistsQ[edits, v], edits[v] = <||>];
        edits[v, t] = Union[Lookup[edits[v], Key[t], {}], {id}]
    );
    edges = Flatten[Table[
        u = First[e];
        If[KeyExistsQ[known, u] || (! MemberQ[goal, t] &&
            (KeyExistsQ[left, u] || KeyExistsQ[right, u])),
            {Sort[{t, u}], Last[e]},
            If[Length[edits] < budget || KeyExistsQ[edits, u],
                save[t, u, Last[e]],
                If[budget > 0 && Length[retry] < 64 && checks > 0,
                    checks--;
                    key = Hash[u];
                    If[KeyExistsQ[skipped, key],
                        If[skipped[key] =!= t,
                            repeated[key] = True;
                            retry[skipped[key]] = True;
                            retry[t] = True
                        ],
                        If[Length[skipped] < 512, skipped[key] = t]
                    ]
                ]
            ];
            Nothing
        ],
        {t, terms}, {e, shortEdits[t, rules, limit]}
    ], 1];
    (* Fingerprints select sources to revisit. Only exact terms can meet. *)
    If[retry =!= <||>,
        edits = KeyTake[edits, shortMeetingTerms[edits]];
        If[Length[edits] < budget,
            Do[
                u = First[e];
                If[KeyExistsQ[repeated, Hash[u]] && ! KeyExistsQ[known, u] &&
                    (Length[edits] < budget || KeyExistsQ[edits, u]),
                    save[t, u, Last[e]]
                ],
                {t, Take[Keys[retry], UpTo[64]]}, {e, shortEdits[t, rules, limit]}
            ]
        ]
    ];
    Join[edges, Flatten[Table[{Sort[{t, mid}], id},
        {mid, shortMeetingTerms[edits]}, {t, Keys[edits[mid]]}, {id, edits[mid, t]}], 2]]
]

shortLayerSets[sets_, layers_] := Module[{index, keep, eligible},
    If[layers === {} || sets === {}, Return[sets]];
    Catenate[Table[
        (* One bit per candidate union. Intersect rows within a citation,
           then combine the alternatives for each crossing. *)
        index = Merge[MapIndexed[Function[{set, i},
            AssociationThread[set, ConstantArray[2^(First[i] - 1), Length[set]]]], batch],
            BitOr @@ #&];
        keep = 2^Length[batch] - 1;
        Do[
            eligible = BitOr @@ (BitAnd @@ Lookup[index, #, 0]& /@ layer);
            keep = BitAnd[keep, eligible];
            If[keep === 0, Break[]],
            {layer, layers}
        ];
        Pick[batch, Reverse[IntegerDigits[keep, 2, Length[batch]]], 1],
        {batch, Partition[sets, UpTo[1024]]}
    ]]
]

shortAdjacentSets[edges_, paid_, required_, ends_] := Module[{
    incident, groups, fixed, optional, parts, pairs, connected
},
    {fixed, optional} = Lookup[GroupBy[edges, ContainsAll[required, paid[Last[#]]]&],
        {True, False}, {}];
    incident = GroupBy[Catenate[Table[
        {#, paid[Last[edge]]}& /@ First[edge],
        {edge, optional}
    ]], First -> Last, DeleteDuplicates];
    incident = KeyDrop[incident, ends];
    groups = Values[incident];
    If[fixed =!= {},
        parts = ConnectedComponents[Graph[UndirectedEdge @@@ DeleteDuplicates[First /@ fixed]]];
        groups = Join[groups, Union[Catenate[Values[KeyTake[incident, #]]]]& /@ parts]
    ];
    groups = DeleteDuplicates[Select[groups, 2 <= Length[#] <= 8&]];
    pairs = DeleteDuplicates[Catenate[Subsets[#, {2}]& /@ groups]];
    If[pairs === {}, Return[{}]];
    connected = ConnectedComponents[Graph[UndirectedEdge @@@ pairs]];
    DeleteDuplicates[Union[required, Catenate[#]]& /@
        Join[pairs, Select[connected, 3 <= Length[#] <= 8&]]]
]

shortPathBranches[pairs_, ends_] := Module[{internal, parts, index},
    internal = Complement[#, ends]& /@ pairs;
    (* A simple path cannot switch components through either endpoint. *)
    parts = ConnectedComponents[Graph[Union[Catenate[internal]],
        UndirectedEdge @@@ Select[internal, Length[#] === 2&]]];
    index = Association[Catenate[MapIndexed[
        Function[{part, i}, (# -> First[i])& /@ part], parts]]];
    AssociationMap[Max[Lookup[index, #, 0]]&, pairs]
]

shortPathUses[edges_, support_, ends_, detailed_:False] := Module[{
    rows, groups, counts, boundary, branch, totals
},
    rows = GroupBy[edges, First -> Last, Union @@ (support /@ #)&];
    boundary[pair_] := Which[MemberQ[pair, First[ends]], 1, MemberQ[pair, Last[ends]], 2,
        True, 0];
    counts[pairs_] := Module[{
        bySide = GroupBy[pairs, boundary], middle, uses, incident, excess, cycles, rank, occurrences
    },
        middle = Lookup[bySide, 0, {}];
        uses = Counts[Join[Catenate[rows /@ middle],
            DeleteDuplicates[Catenate[rows /@ Lookup[bySide, 1, {}]]],
            DeleteDuplicates[Catenate[rows /@ Lookup[bySide, 2, {}]]]]];
        If[Length[middle] < 3, Return[uses]];
        incident = Merge[GroupBy[middle, #]& /@ {First, Last}, Catenate];
        (* At most two incident edges can survive at an interior vertex.
           Each excluded edge can account for excess at both its ends. *)
        excess = Merge[Function[links,
            Select[Counts[Catenate[rows /@ links]], # > 2&] - 2
        ] /@ Select[Values[incident], Length[#] > 2&], Max[Max[#], Ceiling[Total[#]/2]]&];
        (* All rows with the same edge set have the same maximum forest size. *)
        cycles = <||>;
        If[Length[middle] >= Length[incident],
            occurrences = Merge[MapIndexed[AssociationThread[rows[#1],
                ConstantArray[First[#2], Length[rows[#1]]]]&, middle], Identity];
            rank[ids_] := Module[{graph = Graph[UndirectedEdge @@@ middle[[ids]]]},
                VertexCount[graph] - Length[ConnectedComponents[graph]]
            ];
            Do[
                With[{ids = occurrences[First[group]]},
                    With[{drop = Length[ids] - rank[ids]},
                        Do[cycles[row] = drop, {row, group}]
                    ]
                ],
                {group, TakeLargestBy[GatherBy[Keys[Select[occurrences, Length[#] >= 3&]],
                    occurrences], Length, UpTo[64]]}
            ]
        ];
        KeyValueMap[(uses[#1] -= #2)&, Merge[{excess, cycles}, Max]];
        uses
    ];
    branch = shortPathBranches[Keys[rows], ends];
    groups = GroupBy[Keys[rows], branch, counts];
    totals = Merge[Values[groups], Max];
    If[detailed, {totals, branch, groups}, totals]
]

shortChoiceGroups[keys_, choices_, signature_] := Module[{ordered},
    ordered = SortBy[DeleteDuplicatesBy[#, signature], signature]& /@ choices;
    {ordered, GatherBy[keys, signature /@ ordered[#]&]}
]

shortChoiceAssignments[group_, choices_] :=
    Table[AssociationThread[group, Lookup[choices, group][[All, j]]],
        {j, Length[choices[First[group]]]}]

shortPathRequired[choices_, support_] :=
    Union[Catenate[Intersection @@ (support /@ #)& /@ choices]]

shortPathChoices[choices_, support_] := Module[{required, simplify, extra},
    required = shortPathRequired[choices, support];
    extra[id_] := extra[id] = Complement[support[id], required];
    simplify[ids_] := Module[{keep = {}, unique},
        If[Length[ids] === 1, Return[ids]];
        unique = DeleteDuplicatesBy[ids, extra];
        If[Length[unique] > 64, Return[unique]];
        Do[
            If[ ! AnyTrue[keep, ContainsAll[extra[id], extra[#]]&], AppendTo[keep, id]],
            {id, SortBy[unique, Length[extra[#]]&]}
        ];
        keep
    ];
    simplify /@ choices
]

shortPathGroupsByCost[choices_, support_] := Module[{keys, required, ordered, groups, signature},
    keys = Range[Length[choices]];
    required = shortPathRequired[choices, support];
    signature[id_] := Complement[support[id], required];
    {ordered, groups} = shortChoiceGroups[keys, AssociationThread[keys, choices], signature];
    {Times @@ (Length /@ Lookup[ordered, First /@ groups]), ordered, groups, required}
]

shortChoiceComponents[{_, ordered_, groups_, required_}, support_] := Module[{
    rows, links, parts, choices, options
},
    rows[group_] := Complement[Union @@ (support /@ ordered[First[group]]), required];
    links = Catenate[MapIndexed[Function[{group, i},
        UndirectedEdge[First[i], shortPaid[#]]& /@ rows[group]], groups]];
    parts = Cases[#, _Integer]& /@ ConnectedComponents[Graph[Range[Length[groups]], links]];
    choices = groups[[#]]& /@ parts;
    options[part_] := Times @@ (Length /@ Lookup[ordered, First /@ part]);
    {Total[options /@ choices], ordered, choices, required}
]

(* Rows within one alternative must share a side, opposite the other alternative. *)
shortPathCut[{_, ordered_, _, required_}, support_, charge_, budget_:1] := Module[{
    pairs, extra, graph, root, side, oriented, users, prices, swap, ids, links, branch, conflict
},
    pairs = Select[ordered, Length[#] > 1&];
    If[pairs === <||>, Return[{First /@ Values[ordered]}]];
    branch[i_] := Module[{options = pairs[i], results, choices, cost},
        If[Length[options] > budget, Return[None]];
        results = Table[
            choices = shortPathChoices[Values[ReplacePart[ordered, Key[i] -> {id}]], support];
            shortPathCut[shortPathGroupsByCost[choices, support], support, charge,
                Quotient[budget, Length[options]]],
            {id, options}];
        If[MemberQ[results, None], Return[None]];
        cost[selection_] := charge[Union @@ (support /@ selection)];
        MinimalBy[Catenate[results], cost, 1]
    ];
    conflict = SelectFirst[Keys[pairs], Length[pairs[#]] > 2&, None];
    If[conflict =!= None, Return[branch[conflict]]];
    extra[id_] := Complement[support[id], required];
    ids = Map[extra, pairs, {2}];
    If[ ! MatchQ[Values[ids], {{{__}, {__}}..}], Return[None]];
    links[{a_, b_}] := Join[{#, First[b]}& /@ a, {First[a], #}& /@ Rest[b]];
    graph = Graph[DeleteDuplicates[UndirectedEdge @@@ (Sort /@ Catenate[links /@ Values[ids]])]];
    graph = Graph[Join[EdgeList[graph],
        UndirectedEdge[root, First[#]]& /@ ConnectedComponents[graph]]];
    side = AssociationThread[VertexList[graph], EvenQ /@ GraphDistance[graph, root]];
    (* An edge joining equal distance parities witnesses an odd cycle. *)
    conflict = SelectFirst[Keys[pairs], Function[i,
        AnyTrue[links[ids[i]], side[First[#]] === side[Last[#]]&]], None];
    If[conflict =!= None, Return[branch[conflict]]];
    oriented = AssociationMap[If[side[ids[#][[1, 1]]], pairs[#], Reverse[pairs[#]]]&, Keys[pairs]];
    users[pos_] := GroupBy[Catenate[Table[{#, i}& /@ extra[oriented[i][[pos]]],
        {i, Keys[oriented]}]], First -> Last];
    prices = AssociationMap[charge[{#}]&, DeleteCases[VertexList[graph], root]];
    swap = shortGoalCut[users[1], users[2], Keys[pairs], prices];
    If[swap === None, Return[None]];
    {Table[If[KeyExistsQ[oriented, i], oriented[i][[1 + Boole[MemberQ[swap, i]]]],
        First[ordered[i]]], {i, Keys[ordered]}]}
]

shortPathModels[{_, ordered_, _, required_}, support_, charge_, budget_] := Module[{
    optional, vars, symbol, available, formula, best, score, bound, instance, enabled,
    selected, used, cost, block, complete = False
},
    optional = Complement[Union @@ (support /@ DeleteDuplicates[Catenate[Values[ordered]]]), required];
    If[Length[optional] > 24, Return[None]];
    vars = Table[Unique["shortRow$", {Temporary}], {Length[optional]}];
    symbol = AssociationThread[optional, vars];
    available[id_] := And @@ Lookup[symbol, support[id], True];
    formula = And @@ (Or @@ (available /@ #)& /@ Values[ordered]);
    best = First /@ Values[ordered];
    score = charge[Union @@ (support /@ best)];
    Do[
        bound = shortDependencyBound[vars, Length[required], score];
        If[bound === False, complete = True; Break[]];
        instance = Quiet[SatisfiabilityInstances[formula && bound, vars, 1]];
        If[instance === {}, complete = True; Break[]];
        If[ ! MatchQ[instance, {{(True | False)..}}], Break[]];
        enabled = Union[required, Pick[optional, First[instance]]];
        selected = SelectFirst[#, Function[id, ContainsAll[enabled, support[id]]]]& /@ Values[ordered];
        used = Union @@ (support /@ selected);
        cost = charge[used];
        If[cost < score, best = selected; score = cost];
        block = Complement[used, required];
        If[block === {}, complete = True; Break[]];
        formula = And[formula, Not[And @@ Lookup[symbol, block]]],
        {budget}
    ];
    If[complete, {best}, None]
]

shortChoiceExpand[ordered_, parts_] :=
    Join @@@ Tuples[shortChoiceAssignments[#, ordered]& /@ parts]

shortPathAssignments[{_, ordered_, groups_, _}] :=
    Lookup[#, Keys[ordered]]& /@ shortChoiceExpand[ordered, groups]

shortChoiceMinimum[{_, ordered_, parts_, required_}, support_, charge_] := Module[{cost, best},
    cost[assignment_] := charge[Union[required, Catenate[support /@ Values[assignment]]]];
    best = First[MinimalBy[shortChoiceExpand[ordered, #], cost]]& /@ parts;
    {Lookup[Join @@ best, Keys[ordered]]}
]

shortMixedChoices[plan_, support_, charge_, budget_] := Module[{
    ordered = plan[[2]], parts = plan[[3]], required = Last[plan], cut, sizes,
    small, keys, direct, rest, exact, room, large, local, solve, selected, pending, share
},
    cut = shortPathCut[plan, support, charge, If[Length[parts] === 1, Min[budget, 8], 1]];
    If[cut =!= None || Length[parts] < 2, Return[cut]];
    sizes = (Times @@ (Length /@ Lookup[ordered, First /@ #]))& /@ parts;
    small = Pick[parts, Thread[sizes <= budget]];
    room = budget - Total[Select[sizes, # <= budget&]];
    If[room < 0, Return[None]];
    keys = Flatten[small];
    direct = KeyTake[ordered, keys];
    rest = KeyDrop[ordered, keys];
    cut = If[small === {}, None, shortPathCut[{0, rest, {}, required}, support, charge]];
    If[cut === None,
        large = Pick[parts, Thread[sizes > budget]];
        If[large === {} || room < Length[large], Return[None]];
        (* Branching recomputes mandatory rows locally. Remove global costs first. *)
        local = Complement[#, required]& /@ support;
        solve[part_, leaves_] := Module[{group = KeyTake[rest, Flatten[part]], result},
            result = shortPathCut[{0, group, {}, {}}, local, charge, leaves];
            If[result === None, None, AssociationThread[Keys[group], First[result]]]
        ];
        selected = solve[#, 1]& /@ large;
        pending = Count[selected, None];
        If[pending > 0,
            share = Min[8, Quotient[room - Length[large] + pending, pending]];
            If[share < 2, Return[None]];
            selected = MapThread[If[#1 === None, solve[#2, share], #1]&, {selected, large}]
        ];
        If[MemberQ[selected, None], Return[None]];
        cut = {Lookup[Join @@ selected, Keys[rest]]}
    ];
    If[small === {}, Return[cut]];
    exact = shortChoiceMinimum[{0, direct, small, required}, support, charge];
    {Lookup[Join[AssociationThread[Keys[direct], First[exact]],
        AssociationThread[Keys[rest], First[cut]]], Keys[ordered]]}
]

shortBranchBound[pairs_, ends_] := Module[{groups, bound},
    groups = GatherBy[pairs, shortPathBranches[pairs, ends]];
    bound[group_] := With[{vertices = Union[Catenate[group]]},
        If[ContainsAll[vertices, ends], 2^(1 + Length[group] - Length[vertices]), 0]];
    groups = Select[groups, bound[#] > 0&];
    {Total[bound /@ groups], Catenate[groups]}
]

(* Price local paths as parallel citations. Each step beyond the shortest
   local path costs one unit that cannot be shared with another block. *)
shortBlockRoutes[{a_, b_}, graph_, labels_, support_, charge_, forced_:{}] := Catch[Module[{
    spine, parts, owner = <||>, blocks, runs, room = 64, options = 256,
    routes = <||>, costs = <||>, groups, plan, selected, price, unit,
    bridges, required, residual, paid, alternatives
},
    If[support === None, Return[None]];
    spine = FindShortestPath[graph, a, b];
    If[spine === {}, Return[{}]];
    parts = Select[KVertexConnectedComponents[graph, 2], Length[#] > 2&];
    If[Length[parts] < 2, Return[None]];
    blocks = Subgraph[graph, #]& /@ parts;
    Do[
        Do[owner[Sort[List @@ e]] = k, {e, EdgeList[blocks[[k]]]}],
        {k, Length[blocks]}
    ];
    runs = SplitBy[Partition[spine, 2, 1], Lookup[owner, Key[Sort[#]], #]&];
    bridges = Select[Sort /@ Partition[spine, 2, 1], ! KeyExistsQ[owner, #]&];
    required = Union[forced, shortPathRequired[labels /@ bridges, support]];
    residual = If[required === {}, support, AssociationMap[Complement[support[#], required]&,
        DeleteDuplicates[Catenate[Values[labels]]]]];
    paid = If[required === {}, <||>, DeleteCases[
        Map[SelectFirst[#, Function[i, residual[i] === {}], None]&, labels], None]];
    alternatives[run_] := Module[{
        id, sub, free, path, paths, bound, choices, assignments, extra, local
    },
        id = Lookup[owner, Key[Sort[First[run]]], 0];
        If[id === 0,
            paths = run,
            sub = blocks[[id]];
            If[paid =!= <||>,
                free = Select[EdgeList[sub], KeyExistsQ[paid, Sort[List @@ #]]&];
                path = FindShortestPath[Graph[VertexList[sub], free], First[First[run]], Last[Last[run]]];
                If[Length[path] === Length[run] + 1,
                    id = Length[routes] + 1;
                    routes[id] = Transpose[{Rest[path], paid /@ (Sort /@ Partition[path, 2, 1])}];
                    costs[id] = {};
                    Return[{id}]
                ]
            ];
            bound = 2^(1 + EdgeCount[sub] - VertexCount[sub]);
            If[bound > 2,
                bound = First[shortBranchBound[List @@@ EdgeList[sub], {First[First[run]], Last[Last[run]]}]]
            ];
            If[bound > room, Throw[None, shortBlockRoutes]];
            room -= bound;
            paths = FindPath[sub, First[First[run]], Last[Last[run]], Infinity, All]
        ];
        If[paths === {}, Throw[None, shortBlockRoutes]];
        Catenate[Table[
            choices = labels /@ (Sort /@ Partition[path, 2, 1]);
            If[options === 0, Throw[None, shortBlockRoutes]];
            assignments = If[AllTrue[choices, Length[#] === 1&],
                {First /@ choices},
                local = shortPathGroupsByCost[shortPathChoices[choices, residual], residual];
                If[First[local] > options, Throw[None, shortBlockRoutes]];
                shortPathAssignments[local]
            ];
            options -= Length[assignments];
            extra = Table[unit[First[First[run]], j], {j, Length[path] - 1 - Length[run]}];
            Table[
                id = Length[routes] + 1;
                routes[id] = Transpose[{Rest[path], ids}];
                costs[id] = Union[extra, Catenate[residual /@ ids]];
                id,
                {ids, assignments}
            ],
            {path, paths}
        ]]
    ];
    groups = alternatives /@ runs;
    plan = shortChoiceComponents[shortPathGroupsByCost[shortPathChoices[groups, costs], costs], costs];
    price[rows_] := Count[rows, _unit] + charge[DeleteCases[rows, _unit]];
    selected = If[First[plan] <= 256, shortChoiceMinimum[plan, costs, price],
        Replace[shortPathModels[plan, costs, price, 64],
            None :> shortMixedChoices[plan, costs, price, 256]]];
    If[selected === None, None, {Catenate[routes /@ First[selected]]}]
], shortBlockRoutes]

shortSparseRoutes[{a_, b_}, edges_, support_:None, charge_:Length, forced_:{}] := Module[{
    labels, graph, paths, choices, groups, bound, count, assignments, plans
},
    labels = GroupBy[edges, First -> Last, DeleteDuplicates];
    If[Length[labels] > 256, Return[None]];
    graph = Graph[UndirectedEdge @@@ Keys[labels]];
    (* Relative to one fixed path, every other simple path differs by
       an element of the cycle space. Six dimensions give at most 64. *)
    If[ ! VertexQ[graph, a] || ! VertexQ[graph, b], Return[{}]];
    If[EdgeCount[graph] - VertexCount[graph] + Length[ConnectedComponents[graph]] > 6,
        {bound, groups} = shortBranchBound[Keys[labels], {a, b}];
        If[groups === {}, Return[{}]];
        If[bound > 64, Return[shortBlockRoutes[{a, b}, graph, labels, support, charge, forced]]];
        graph = Graph[UndirectedEdge @@@ groups]
    ];
    paths = FindPath[graph, a, b, Infinity, All];
    choices = (labels /@ (Sort /@ Partition[#, 2, 1]))& /@ paths;
    count[] := Total[(Times @@ (Length /@ #))& /@ choices];
    If[count[] > 256 && support =!= None, choices = shortPathChoices[#, support]& /@ choices];
    If[count[] > 256,
        If[support === None, Return[None]];
        plans = shortPathGroupsByCost[#, support]& /@ choices;
        If[Total[First /@ plans] <= 256,
            assignments = shortPathAssignments /@ plans,
            plans = shortChoiceComponents[#, support]& /@ plans;
            If[Total[First /@ plans] <= 256,
                assignments = shortChoiceMinimum[#, support, charge]& /@ plans,
                assignments = Function[plan, Replace[
                    shortPathModels[plan, support, charge, Quotient[64, Length[plans]]],
                    None :> shortMixedChoices[plan, support, charge, Quotient[256, Length[plans]]]]] /@ plans;
                If[MemberQ[assignments, None],
                    Return[shortBlockRoutes[{a, b}, graph, labels, support, charge, forced]]
                ]
            ]
        ],
        assignments = Tuples /@ choices
    ];
    Catenate[MapThread[Function[{path, ids},
        Transpose[{Rest[path], #}]& /@ ids
    ], {paths, assignments}]]
]

shortKnownPath[{a_, b_}, edges_, support_, charge_:Length] := Module[{
    labels = <||>, path, pair, id, vertices, links, weights, routes, cost, best, optional,
    subset, route, lower, score, sets, more, graph, left, right, viable = edges, bound,
    uses, shared, paid = support, private = <||>, ids, consider, singles, priority,
    required = {0}, cuts, blocks, layers, from, to, through, spread, unit, branch, groups, price
},
    If[a === b || edges === {}, Return[{}]];
    Do[
        {pair, id} = edge;
        If[ ! KeyExistsQ[labels, pair] || charge[support[id]] < charge[support[labels[pair]]],
            labels[pair] = id
        ],
        {edge, edges}
    ];
    vertices = DeleteDuplicates[Join[{a, b}, Flatten[Keys[labels], 1]]];
    links = UndirectedEdge @@@ Keys[labels];
    weights = charge[support[#]]& /@ Values[labels];
    routes = Table[
        path = FindShortestPath[Graph[vertices, links, EdgeWeight -> w], a, b];
        If[ ListQ[path] && path =!= {},
            {Last[#], labels[Sort[#]]}& /@ Partition[path, 2, 1],
            Nothing
        ],
        {w, If[SameQ @@ weights, {Automatic}, {Automatic, weights}]}
    ];
    If[routes === {}, Return[{}]];
    (* Edge weights charge repeated uses separately. Compare the actual unions. *)
    cost[route_] := Length[route] + charge[Union @@ (support[Last[#]]& /@ route)];
    best = First[MinimalBy[routes, cost]];
    score = cost[best];
    lower = Length[First[routes]];
    If[score <= lower + 1, Return[best]];
    optional = Select[DeleteDuplicates[Last /@ edges],
        Length[support[#]] > 1 && lower + charge[support[#]] < score&];
    If[Length[optional] > 6,
        graph = Graph[vertices, links];
        {left, right} = AssociationThread[vertices, GraphDistance[graph, #]]& /@ {a, b};
        bound[{u_, v_}] := 1 + Min[left[u] + right[v], left[v] + right[u]];
        viable = Select[DeleteDuplicates[edges], bound[First[#]] + charge[support[Last[#]]] < score&];
        blocks = shortPathBlocks[Association[Rule @@@ viable], {{a, b}}];
        viable = Select[viable, KeyExistsQ[blocks, First[#]]&];
        If[viable === {}, Return[best]];
        (* A private citation pays its full cost even if every other edge is free. *)
        {uses, branch, groups} = shortPathUses[viable, support, {a, b}, True];
        shared = DeleteCases[Keys[Select[uses, # > 1&]], 0];
        viable = Select[viable, labels[First[#]] === Last[#] ||
            IntersectingQ[shared, support[Last[#]]]&];
        (* A shortest path uses an edge at most once. Its private rows
           can therefore be charged exactly by the ordinary edge weight. *)
        ids = DeleteDuplicates[Last /@ viable];
        shared = Prepend[shared, 0];
        paid = AssociationMap[Intersection[support[#], shared]&, ids];
        private = AssociationMap[1 + charge[support[#]] - charge[paid[#]]&, ids];
        viable = SortBy[viable, -private[Last[#]]&];
        optional = Select[ids, Length[paid[#]] > 1&]
    ];
    consider[rows_, prices_:Automatic] := Module[{w, actual},
        If[rows === <||>, Return[Infinity]];
        w = Which[prices =!= Automatic, KeyValueMap[prices, rows],
            private === <||>, Automatic, True, private /@ Values[rows]];
        graph = Graph[vertices, UndirectedEdge @@@ Keys[rows], EdgeWeight -> w];
        path = FindShortestPath[graph, a, b];
        If[ ! ListQ[path] || path === {}, Return[Infinity]];
        route = {Last[#], rows[Sort[#]]}& /@ Partition[path, 2, 1];
        actual = cost[route];
        If[actual < score, best = route; score = actual];
        If[private === <||>, Length[route], Total[private /@ (Last /@ route)]]
    ];
    If[private =!= <||>,
        lower = consider[Association[Rule @@@ viable]];
        If[lower + 1 >= score || optional === {}, Return[best]];
        If[Length[optional] > 6 && AnyTrue[Values[private], # > 1&],
            (* The unrestricted private-cost graph supplies a lower bound
               through each citation, even when parallel edges are cheaper. *)
            {from, to} = AssociationThread[vertices, GraphDistance[graph, #]]& /@ {a, b};
            through[{{u_, v_}, k_}] := Min[from[u] + to[v], from[v] + to[u]] +
                private[k] + charge[paid[k]];
            viable = Select[viable, through[#] < score&];
            If[viable === {}, Return[best]];
            optional = Select[DeleteDuplicates[Last /@ viable], Length[paid[#]] > 1&]
        ];
        (* Every path crosses each distance layer separating its endpoints. *)
        cuts[dist_, end_] := Values[GroupBy[Table[
            With[{d = dist /@ First[e]},
                If[First[d] =!= Last[d] && Min[d] < dist[end],
                    {Min[d], paid[Last[e]]}, Nothing]
            ],
            {e, viable}
        ], First -> Last, DeleteDuplicates]];
        layers = DeleteDuplicates[Join[cuts[left, b], cuts[right, a]]];
        required = Union[required, Flatten[Intersection @@@ layers]];
        If[lower + charge[required] >= score, Return[best]]
    ];
    singles = DeleteDuplicates[Union[required, paid[#]]& /@ optional];
    singles = Select[singles, # =!= required && lower + charge[#] < score&];
    sets = Prepend[singles, required];
    If[Length[sets] <= 64,
        Do[
            more = Union[#, single]& /@ sets;
            sets = Union[sets, Select[more, lower + charge[#] < score&]];
            If[Length[sets] > 64, Break[]],
            {single, singles}
        ]
    ];
    If[Length[sets] > 64,
        routes = shortSparseRoutes[{a, b}, viable, support, charge, required];
        If[ListQ[routes], Return[First[MinimalBy[Prepend[routes, best], cost]]]];
        (* Amortize each optional row over the maximum uses on a simple path.
           The actual dependency union still decides whether the route wins. *)
        unit[row_] := unit[row] = charge[{row}];
        price[g_, k_] := price[g, k] = private[k] +
            Total[(unit[#]/groups[g][#])& /@ Complement[paid[k], required]];
        spread[e_, k_] := price[branch[e], k];
        consider[Association[Rule @@@ SortBy[viable, -(spread @@ #)&]], spread];
        If[lower + charge[required] >= score, Return[best]];
        (* A restricted graph must still cross every distance layer. *)
        layers = SortBy[Select[layers, ! AnyTrue[#, ContainsAll[required, #]&]&], Length];
        sets = shortLayerSets[sets, layers];
        If[Length[sets] < 64,
            more = shortAdjacentSets[viable, paid, required, {a, b}];
            sets = Union[sets, shortLayerSets[Select[more, lower + charge[#] < score&], layers]]
        ];
        priority[set_] := {charge[set], -Total[uses /@ set]};
        sets = Take[SortBy[sets, priority], UpTo[64]]
    ];
    (* With the shared rows of an optimal path allowed, the restricted
       graph minimizes the remaining cost and may use fewer shared rows. *)
    Do[
        If[lower + charge[allowed] >= score, Continue[]];
        subset = Association[Rule @@@ Select[viable, ContainsAll[allowed, paid[Last[#]]]&]];
        consider[subset],
        {allowed, SortBy[sets, charge]}
    ];
    best
]

shortWithoutComments[text_] := StringReplace[text, RegularExpression["(?s)/\\*.*?\\*/|%[^\\r\\n]*"] -> " "]

shortUnitText[text_] := StringReplace[StringTrim[shortWithoutComments[text]], {
    RegularExpression["\\bcnf\\s+\\("] -> "cnf(",
    RegularExpression["\\)\\s*\\.\\s*(?=cnf\\s*\\()"] -> ").\n",
    RegularExpression["\\)\\s+\\."] -> ")."
}]

shortAnnotatedQ[text_] := AnyTrue[atpTstpRecords[shortUnitText[text]],
    Length[atpTstpSplit[Last[#]]] >= 4&]

(* The first proof need not cite a useful ground instance in the input. *)
shortPremises[problem_, file_, trace_] := Module[{
    found = <||>, fields, sides, pair, key, label, seen, n = 0, formula, records
},
    If[ ! StringMatchQ[file, RegularExpression["[A-Za-z0-9._-]+"]], Return[found]];
    seen = AssociationMap[True&, shortKey /@ Values[trace["Axioms"]]];
    records = atpTstpRecords[shortUnitText[problem]];
    Do[
        If[First[record] =!= "cnf", Continue[]];
        fields = atpTstpSplit[Last[record]];
        If[ ! MatchQ[fields, {_, "axiom", _}], Continue[]];
        formula = fields[[3]];
        If[StringCount[formula, "="] =!= 1, Continue[]];
        While[ StringStartsQ[formula, "("] && StringEndsQ[formula, ")"],
            formula = StringTrim[StringTake[formula, {2, -2}]]
        ];
        sides = StringSplit[formula, "="];
        If[Length[sides] =!= 2, Continue[]];
        pair = Catch[shortTerm /@ sides, shortFail];
        If[FailureQ[pair], Continue[]];
        key = shortKey[pair];
        If[KeyExistsQ[seen, key], Continue[]];
        seen[key] = True;
        label = "t" <> ToString[n++];
        While[KeyExistsQ[trace["Axioms"], label], label = "t" <> ToString[n++]];
        found[label] = {pair, "cnf(" <> label <> ", axiom, " <>
            StringRiffle[shortText /@ pair, " = "] <> ", file('./" <> file <> "'))."},
        {record, records}
    ];
    found
]

(* Matching the pair at once binds variables on either side of the equation. *)
shortPairRules[axioms_] := Flatten[KeyValueMap[Function[{i, p},
    {shortRule[{p, {}}, i], shortRule[{Reverse[p], {}}, i]}
], axioms]]

shortDirect[goal_, axioms_] := shortPairMatch[goal, shortPairRules[axioms]]

shortChangedChildren[pair_, count_:Infinity] :=
    If[Length[First[pair]] > 0 && Length[First[pair]] === Length[Last[pair]] &&
        pair[[1, 1]] === pair[[2, 1]],
        Select[Range[2, Length[First[pair]]], pair[[1, #]] =!= pair[[2, #]]&, count],
        {}
    ]

shortPairMatch[goal_, rules_, matched_:False] := Module[{pair = goal, hit, child},
    While[True,
        hit = ReplaceList[pair, rules, 1];
        If[hit =!= {}, Break[]];
        child = shortChangedChildren[pair, 2];
        If[Length[child] =!= 1, Break[]];
        pair = pair[[All, First[child]]]
    ];
    If[hit === {}, None, If[matched, pair, Last[First[hit]]]]
]

shortBridgeRules[axioms_] := Module[{small, missing, vars},
    small = Select[axioms, Max[shortSize /@ #] <= 12&];
    Flatten[Table[
        missing = Complement[shortVars[Last[p]], shortVars[First[p]]];
        vars = Table[proofCheckVariable["left", k], {k, Length[missing]}];
        shortRule[{First[p], Last[p] /. Thread[missing -> vars]}, i],
        {i, Keys[small]}, {p, {small[i], Reverse[small[i]]}}
    ]]
]

shortBridgeEdits[t_, rules_, limit_, states_, seen_:<||>] := Module[{edits},
    (* All citations here are axioms and have identical dependency cost. *)
    edits = DeleteDuplicatesBy[shortEdits[t, rules, limit], First];
    edits = If[seen === <||>, Take[edits, UpTo[states - 1]],
        Select[edits, ! KeyExistsQ[seen, First[#]]&, states - 1]];
    Replace[edits, shortNode[f_, args___] :> proofCheckNode[f, {args}], {0, Infinity}]
]

(* A fresh variable on each side stays independent until proof replay's
   unifier constrains it. Any remaining variable can use a goal constant. *)
shortBridge[goal_, axioms_, limit_, states_, bound_:2] := Module[{rules, edits, join, middle},
    If[states <= 1, Return[None]];
    rules = shortBridgeRules[axioms];
    edits = shortBridgeEdits[#, rules, limit, states]& /@ goal;
    join = shortMeet[goal, First[edits], Last[edits], limit];
    If[ListQ[join] || bound < 3 || MemberQ[edits, {}], Return[join]];
    middle[] := middle[] = shortMiddleRules[axioms];
    shortExtendBridge[goal, edits, rules, limit, states, bound, middle]
]

shortMiddleRules[axioms_] := Catenate[KeyValueMap[Function[{id, sides},
    With[{p = shortProofTree[sides, "middle"]}, {{p, id}, {Reverse[p], id}}]
], Select[axioms, Max[shortSize /@ #] <= 12&]]]

(* A nested rewrite preserves the head. Root transitions include both directions. *)
shortMiddleEdits[moves_, rules_, steps_] := Module[{
    transitions, expand, keep, terms, heads, root, changes, at = {}
},
    If[Max[Length /@ moves] <= 16, Return[moves]];
    transitions = DeleteDuplicates[Map[shortHead, First /@ rules, {2}]];
    expand[heads_] := Union[heads, Last /@ Select[transitions,
        shortCompatibleHeads[heads, {First[#]}]&]];
    If[steps === 1 && FreeQ[moves, _proofCheckVariable],
        terms = First /@ Catenate[moves];
        Do[
            heads = DeleteDuplicates[shortHead /@ terms];
            If[Length[heads] =!= 1, Break[]];
            root = First[heads];
            If[Last[root] === 0 || AnyTrue[transitions, ContainsOnly[#, {root, All}]&], Break[]];
            changes = Select[Range[Last[root]], ! SameQ @@ terms[[All, 2, #]]&, 2];
            If[Length[changes] =!= 1, Break[]];
            AppendTo[at, First[changes]];
            terms = terms[[All, 2, First[changes]]],
            {6}
        ]
    ];
    keep[side_, other_] := Module[{heads},
        If[Length[side] <= 16, Return[side]];
        heads = Nest[expand, Union[shortArgumentHead[First[#], at]& /@ other], steps];
        Select[side, shortCompatibleHeads[heads, {shortArgumentHead[First[#], at]}]&, 16]
    ];
    MapThread[keep, {moves, Reverse[moves]}]
]

(* Stop at the first incompatible head on each branch. *)
shortSplitSites[pair_, sites_] := Module[{found = {}, heads},
    Do[
        If[AnyTrue[found, Function[p, Take[pos, Length[p]] === p]], Continue[]];
        heads = shortArgumentHead[#, pos]& /@ pair;
        If[FreeQ[heads, All] && First[heads] =!= Last[heads],
            AppendTo[found, pos];
            If[Length[found] > 2, Break[]]
        ],
        {pos, sites}
    ];
    found
]

shortConcreteSites[pair_] := Module[{terms = shortFromTree[pair], child, sites = {{}}},
    While[Length[child = shortChangedChildren[terms, 2]] === 1,
        AppendTo[sites, Append[Last[sites], First[child] - 1]];
        terms = terms[[All, First[child]]]
    ];
    sites
]

(* Bind the endpoint edits and intervening axioms in a single substitution. *)
shortMiddleBridge[goal_, edits_, rules_, limit_, reserve_, double_:False] := Catch[Module[{
    left, right, constant, solve, pair, candidates, positions, sub, heads, from, to, next, sites,
    split, a, b, fixed, shared, mixed
},
    {left, right} = shortMiddleEdits[edits, rules, If[double, 2, 1]];
    If[left === {} || right === {}, Return[None]];
    right = right /. proofCheckVariable["left", k_] :> proofCheckVariable["right", k];
    constant = FirstCase[goal, shortNode[_], None, Infinity];
    candidates[heads_] := candidates[heads] = Select[rules, Function[e,
        And @@ MapThread[shortCompatibleHeads[{#1}, {shortHead[#2]}]&, {heads, First[e]}]
    ]];
    fixed[t_] := fixed[t] = shortFixedPositions[t];
    positions[t_] := positions[t] = Join[{{}}, fixed[t],
        DeleteDuplicates[Flatten[shortRepeatedPairs[t], 1]]];
    solve[a_, b_, path_, ids_] := Module[{binding, terms, last},
        If[ ! reserve[], Throw[None, shortMiddleBridge]];
        binding = proofCheckUnifier[proofCheckNode[0, a], proofCheckNode[0, b],
            MatchQ[#, _proofCheckVariable]&];
        If[ ! AssociationQ[binding], Return[None]];
        terms = shortFromTree[proofCheckApply[path, binding] /. _proofCheckVariable -> constant];
        If[Max[shortSize /@ terms] <= limit && DuplicateFreeQ[Join[goal, terms]],
            last = Last[terms];
            Throw[MapThread[List, {Append[{#, Last[goal]}& /@ terms, {last, last}], ids}],
                shortMiddleBridge]
        ]
    ];
    next[h_] := next[h] = candidates[h] /.
        proofCheckVariable["middle", k_] :> proofCheckVariable["next", k];
    mixed[x_, y_, root_, reverse_] := Module[{outer, inner},
        outer = proofCheckSubterm[First[x], root];
        inner = proofCheckSubterm[First[y], root];
        Do[
            With[{mid = proofCheckReplaced[First[x], root, e[[1, 2]]],
                pos = Join[root, below], ids = Last /@ {x, e, f, y}},
                solve[{outer, proofCheckSubterm[First[y], pos], mid},
                    {e[[1, 1]], f[[1, 1]], proofCheckReplaced[First[y], pos, f[[1, 2]]]},
                    {First[pair], mid, Last[pair]}, If[reverse, Reverse[ids], ids]]
            ],
            {e, candidates[shortHead /@ {outer, inner}]},
            {below, Rest[positions[inner]]},
            {f, next[{shortArgumentHead[inner, below], shortArgumentHead[e[[1, 2]], below]}]}
        ]
    ];
    Do[
        pair = {First[l], First[r]};
        sites = Which[
            ! shortCompatibleHeads[{shortHead[First[l]]}, {shortHead[First[r]]}], {{}},
            ! double && FreeQ[pair, _proofCheckVariable], shortConcreteSites[pair],
            True, positions[First[l]]
        ];
        If[double,
            split = shortSplitSites[pair, Prepend[fixed[First[l]], {}]];
            If[Length[split] === 2,
                {a, b} = split;
                Do[
                    shared = proofCheckReplaced[First[l], a, e[[1, 2]]];
                    solve[{proofCheckSubterm[First[l], a], proofCheckSubterm[First[r], b], shared},
                        {e[[1, 1]], f[[1, 1]], proofCheckReplaced[First[r], b, f[[1, 2]]]},
                        {First[l], shared, First[r]}, Last /@ {l, e, f, r}],
                    {e, candidates[shortArgumentHead[#, a]& /@ pair]},
                    {f, next[shortArgumentHead[#, b]& /@ Reverse[pair]]}
                ]
            ]
        ];
        Do[
            sub = proofCheckSubterm[First[l], pos];
            heads = {shortHead[sub], shortArgumentHead[First[r], pos]};
            Do[
                {from, to} = First[e];
                With[{mid = proofCheckReplaced[First[l], pos, to]},
                    If[double,
                        Do[
                            solve[{sub, to, proofCheckReplaced[First[l], pos, f[[1, 2]]]},
                                {from, f[[1, 1]], First[r]}, {First[l], mid, First[r]},
                                Last /@ {l, e, f, r}],
                            {f, next[{shortHead[to], Last[heads]}]}
                        ],
                        solve[{sub, mid}, {from, First[r]}, pair, Last /@ {l, e, r}]
                    ]
                ],
                {e, candidates[If[double, {First[heads], All}, heads]]}
            ],
            {pos, sites}
        ];
        If[double && Length[split] === 1,
            mixed[l, r, First[split], False];
            mixed[r, l, First[split], True]
        ],
        {l, left}, {r, right}
    ];
    None
], shortMiddleBridge]

shortExtendBridge[goal_, edits_, rules_, limit_, states_, bound_, middle_] := Module[{
    join, remaining, choices, pair, trial, step, reached = {{}, {}}, tried = {0, 0}, seen, visited,
    attempts = 0, reserve, viaMiddle, afterOne, afterBoth, balanced, vars
},
    reserve[] := ++attempts <= 1024;
    (* A new free variable from a concrete side belongs to the expansion budget. *)
    vars[t_] := Union[Cases[t, _proofCheckVariable, {0, Infinity}]];
    balanced[] := balanced[] = Select[middle[], vars[#[[1, 1]]] === vars[#[[1, 2]]]&];
    remaining = states - 1 - (Length /@ edits);
    viaMiddle[p_, moves_, double_:False] := Module[{open, concrete, result = None},
        If[attempts >= 1024 || MemberQ[moves, {}] ||
            (double && FreeQ[moves, _proofCheckVariable]), Return[None]];
        open = Select[#, ! FreeQ[#, _proofCheckVariable]&]& /@ moves;
        If[ ! MemberQ[open, {}],
            result = shortMiddleBridge[p, open, middle[], limit, reserve, double]
        ];
        Do[
            If[ListQ[result] || attempts >= 1024, Break[]];
            If[open[[3 - side]] === {} || Length[open[[side]]] === Length[moves[[side]]], Continue[]];
            concrete = Select[moves[[side]], FreeQ[#, _proofCheckVariable]&];
            result = shortMiddleBridge[p, ReplacePart[open, side -> concrete],
                balanced[], limit, reserve, double],
            {side, 2}
        ];
        If[ ! double && attempts < 1024 && ! ListQ[result],
            concrete = Select[#, FreeQ[#, _proofCheckVariable]&]& /@ moves;
            If[ ! MemberQ[concrete, {}],
                result = shortMiddleBridge[p, concrete, middle[], limit, reserve]
            ]
        ];
        result
    ];
    join = viaMiddle[goal, edits];
    If[ListQ[join], Return[join]];
    If[Max[remaining] <= 0, Return[If[bound >= 4, viaMiddle[goal, edits, True], None]]];
    visited[edges_] := AssociationMap[True&, shortFromTree[First /@ edges]];
    seen = MapThread[Append[visited[#1], #2 -> True]&, {edits, goal}];
    choices = Select[#, FreeQ[#, _proofCheckVariable]&, 32]& /@ edits;
    Catch[
        Do[
            If[remaining[[side]] <= 0 || tried[[side]] >= 8 ||
                i > Length[choices[[side]]], Continue[]];
            step = choices[[side, i]];
            pair = goal;
            pair[[side]] = shortFromTree[First[step]];
            trial = edits;
            trial[[side]] = shortBridgeEdits[pair[[side]], rules, limit,
                remaining[[side]] + 1, seen[[side]]];
            If[trial[[side]] === {}, Continue[]];
            tried[[side]]++;
            remaining[[side]] -= Length[trial[[side]]];
            seen[[side]] = Join[seen[[side]], visited[trial[[side]]]];
            join = shortMeet[pair, First[trial], Last[trial], limit];
            If[ListQ[join], Throw[Prepend[join, {pair, Last[step]}], shortBridge]];
            If[bound >= 4,
                AppendTo[reached[[side]], {pair[[side]], Last[step], trial[[side]],
                    Union[shortHead /@ (First /@ trial[[side]])]}]
            ],
            {i, Max[Length /@ choices]}, {side, 2}
        ];
        Do[
            pair = {First[l], First[r]};
            If[ ! shortCompatibleHeads[Last[l], Last[r]], Continue[]];
            join = shortMeet[pair, l[[3]], r[[3]], limit];
            If[ListQ[join],
                Throw[Join[{{{First[l], Last[goal]}, l[[2]]}, {pair, r[[2]]}}, join], shortBridge]
            ],
            {l, First[reached]}, {r, Last[reached]}
        ];
        reached = SortBy[#, Boole[FreeQ[#[[3]], _proofCheckVariable]]&]& /@ reached;
        afterOne[double_] := Do[
            Do[
                pair = ReplacePart[goal, side -> First[row]];
                trial = ReplacePart[edits, side -> row[[3]]];
                join = viaMiddle[pair, trial, double];
                If[ListQ[join], Throw[Prepend[join, {pair, row[[2]]}], shortBridge]],
                {row, reached[[side]]}
            ],
            {side, 2}
        ];
        afterBoth[double_] := Do[
            pair = {First[l], First[r]};
            join = viaMiddle[pair, {l[[3]], r[[3]]}, double];
            If[ListQ[join],
                Throw[Join[{{{First[l], Last[goal]}, l[[2]]}, {pair, r[[2]]}}, join], shortBridge]
            ],
            {l, First[reached]}, {r, Last[reached]}
        ];
        If[bound >= 4,
            afterOne[False];
            join = viaMiddle[goal, edits, True];
            If[ListQ[join], Throw[join, shortBridge]]
        ];
        If[bound >= 5,
            afterBoth[False];
            afterOne[True]
        ];
        If[bound >= 6, afterBoth[True]];
        None,
        shortBridge
    ]
]

shortFromTree[t_] := Replace[t, proofCheckNode[f_, args_List] :> shortNode[f, Sequence @@ args],
    {0, Infinity}]

shortHead[proofCheckNode[f_, args_List]] := {f, Length[args]}
shortHead[_proofCheckVariable] := All
shortCompatibleHeads[a_, b_] := a =!= {} && b =!= {} &&
    (MemberQ[a, All] || MemberQ[b, All] || IntersectingQ[a, b])
shortArgumentHead[t_, path_List] := Replace[proofCheckSubterm[t, path],
    {u_proofCheckNode :> shortHead[u], _ -> All}]

(* Each tree edge passes through the argument list in part 2. *)
shortTreePositions[t_, pattern_] := Module[{sites},
    sites = Position[t, pattern, {2, 12}, 64, Heads -> False];
    If[Length[sites] < 64 && Depth[t] > 14,
        sites = Join[sites, Position[t, pattern, {14, 24}, 64 - Length[sites], Heads -> False]]
    ];
    sites
]

shortFixedPositions[t_] :=
    SortBy[#[[2 ;; -1 ;; 2]]& /@ shortTreePositions[t, _proofCheckNode], Length]

shortRepeatedPairs[t_] := Module[{positions, groups, pairs},
    positions = shortTreePositions[t, _proofCheckVariable];
    groups = GatherBy[positions, Extract[t, #]&];
    pairs = Flatten[Partition[#, 2, 1]& /@ groups, 1];
    Map[#[[2 ;; -1 ;; 2]]&, pairs, {2}]
]

(* Only an equality required by every opposite edit can reject an edit outright. *)
shortSharedPositions[edits_] := Select[shortRepeatedPairs[edits[[1, 1]]],
    Function[p,
        AllTrue[Rest[edits], Function[e,
            With[{a = proofCheckSubterm[First[e], First[p]]},
                MatchQ[a, _proofCheckVariable] && a === proofCheckSubterm[First[e], Last[p]]
            ]
        ]]
    ]
]

shortSharedFilter[edits_, other_] := Module[{pairs = shortSharedPositions[other], patterns, compatible},
    patterns = {pairs};
    If[Length[other] <= 128 && Length[edits] Length[other] > 1024,
        patterns = DeleteDuplicates[shortRepeatedPairs[First[#]]& /@ other];
        If[Length[patterns] > 8 || Length[patterns] Length[edits] > 4096, patterns = {pairs}]
    ];
    If[MemberQ[patterns, {}], Return[edits]];
    compatible[e_, required_] := Module[{constraints, sides},
        constraints = Map[proofCheckSubterm[First[e], #]&, required, {2}];
        constraints = Select[constraints, FreeQ[#, proofCheckNoTerm] && UnsameQ @@ #&];
        If[constraints === {}, Return[True]];
        If[FreeQ[constraints, _proofCheckVariable], Return[False]];
        sides = proofCheckNode[0, #]& /@ Transpose[constraints];
        AssociationQ[proofCheckUnifier[First[sides], Last[sides], MatchQ[#, _proofCheckVariable]&]]
    ];
    Select[edits, Function[e, AnyTrue[patterns, compatible[e, #]&]]]
]

shortGroupedFilter[edits_, other_] := Module[{root, groups, filter},
    root[e_] := shortHead[First[e]];
    groups = GroupBy[other, root];
    If[KeyExistsQ[groups, All], Return[edits]];
    filter[key_, rows_] := Which[
        key === All, rows,
        ! KeyExistsQ[groups, key], {},
        True, shortSharedFilter[rows, groups[key]]
    ];
    Catenate[KeyValueMap[filter, GroupBy[edits, root]]]
]

shortMeet[goal_, left_, other_, limit_] := Catch[Module[{
    right, binding, mid, constant, common, lindex, rindex, root, symbolic, all, partial,
    candidates, attempts = 0, children, queries, groupSize, checks = 4096
},
    If[left === {} || other === {}, Return[None]];
    right = other /. proofCheckVariable["left", k_] :> proofCheckVariable["right", k];
    lindex = Association[Rule @@@ left];
    rindex = Association[Rule @@@ right];
    common = Intersection[Keys[lindex], Keys[rindex]];
    If[ common =!= {},
        mid = shortFromTree[First[common]];
        Return[{{{mid, Last[goal]}, lindex[First[common]]}, {{mid, mid}, rindex[First[common]]}}]
    ];
    If[FreeQ[{left, right}, _proofCheckVariable], Return[None]];
    queries = left;
    If[Length[left] Length[right] > 1024,
        queries = shortGroupedFilter[left, right];
        If[queries === {}, Return[None]];
        right = shortGroupedFilter[right, queries];
        If[right === {}, Return[None]]
    ];
    constant = FirstCase[goal, shortNode[_], None, Infinity];
    (* Exact ground pairs were already compared. A variable root can
       still unify with any head, including a different arity. *)
    root[e_] := shortHead[First[e]];
    symbolic = Select[right, ! FreeQ[#, _proofCheckVariable]&];
    all = GroupBy[right, root];
    partial = GroupBy[symbolic, root];
    groupSize[e_] := Module[{key = root[e], index},
        If[key === All, Return[Length[right]]];
        index = If[FreeQ[e, _proofCheckVariable], partial, all];
        Length[Lookup[index, Key[key], {}]] + Length[Lookup[index, Key[All], {}]]
    ];
    If[Length[queries] Length[right] > 1024,
        queries = queries[[Ordering[groupSize /@ queries]]]
    ];
    children[key_, ground_, i_] := children[key, ground, i] =
        GroupBy[If[ground, partial, all][key], shortArgumentHead[First[#], i]&];
    candidates[e_] := Module[{
        key = root[e], ground = FreeQ[e, _proofCheckVariable], index, bucket, sub, child, matches
    },
        If[key === All, Return[right]];
        index = If[ground, partial, all];
        bucket = Lookup[index, Key[key], {}];
        If[Length[left] Length[bucket] > 1024,
            Do[
                child = shortArgumentHead[First[e], i];
                If[child === All, Continue[]];
                sub = children[key, ground, i];
                matches = Join[Lookup[sub, Key[child], {}], Lookup[sub, Key[All], {}]];
                If[Length[matches] < Length[index[key]],
                    bucket = If[Length[bucket] === Length[index[key]], matches,
                        Intersection[bucket, matches]]
                ];
                If[Length[left] Length[bucket] <= 1024, Break[]],
                {i, shortFixedPositions[First[e]]}
            ]
        ];
        If[Length[left] Length[bucket] > 1024 && Length[bucket] <= checks,
            checks -= Length[bucket];
            bucket = shortSharedFilter[bucket, {e}];
            If[bucket =!= {} && shortSharedFilter[{e}, bucket] === {}, bucket = {}]
        ];
        Join[bucket, Lookup[index, Key[All], {}]]
    ];
    Do[
        If[++attempts > 1024, Throw[None, shortMeet]];
        binding = proofCheckUnifier[First[l], First[r], MatchQ[#, _proofCheckVariable]&];
        If[ ! AssociationQ[binding], Continue[]];
        mid = proofCheckApply[First[l], binding] /. _proofCheckVariable -> constant;
        mid = shortFromTree[mid];
        If[ shortSize[mid] <= limit && ! MemberQ[goal, mid],
            Throw[{{{mid, Last[goal]}, Last[l]}, {{mid, mid}, Last[r]}}, shortMeet]
        ],
        {l, queries}, {r, candidates[l]}
    ];
    None
], shortMeet]

shortSpread[items_, limit_] := If[Length[items] <= limit, items,
    items[[Round[Subdivide[1, Length[items], limit - 1]]]]]

shortSymbolicSites[terms_, rules_] := Module[{patterns, sites, hits, sample},
    sample[ps_, n_] := If[ps === {}, {}, With[{pat = Alternatives @@ ps},
        First /@ Position[terms, t_shortNode /; MatchQ[t, pat], {1, Infinity}, n, Heads -> False]
    ]];
    patterns = First /@ Select[rules, ! FreeQ[#, _proofCheckVariable]&, 64];
    hits = sample[patterns, 128];
    sites = DeleteDuplicates[hits];
    If[Length[sites] < 2 && Length[patterns] < 64 && Length[hits] < 128,
        patterns = First /@ Select[rules, FreeQ[#, _proofCheckVariable] &&
            ! FreeQ[First[#], _Pattern] && ! FreeQ[First[#], _shortNode]&, 64 - Length[patterns]];
        sites = Union[sites, sample[patterns, 128 - Length[hits]]]
    ];
    shortSpread[sites, 16]
]

shortSegments[n_, min_, sites_:{}] := Module[{scan, selected, wide, local, extra},
    scan[start_, stop_, step_, budget_] := Module[{found = {}, count, remaining = budget, starts},
        Do[
            count = n + 1 - width;
            starts = Which[
                count <= remaining, Range[count],
                remaining === 1, {Ceiling[count/2]},
                True, Round[Subdivide[1, count, remaining - 1]]
            ];
            found = Join[found, {#, # + width}& /@ starts];
            remaining -= Length[starts];
            If[remaining === 0, Break[]],
            {width, start, stop, step}
        ];
        found
    ];
    If[Binomial[n - min + 2, 2] - 1 <= 256, Return[scan[n - 1, min, -1, 256]]];
    wide = scan[n - 1, min, -1, 128];
    local = scan[min, n - 1, 1, 128];
    If[Length[sites] < 2, Return[Join[wide, local]]];
    selected = Select[Subsets[sites, {2}], min <= Last[#] - First[#] < n&];
    extra = shortSpread[Complement[selected, wide, local], 32];
    Join[extra, shortSpread[wide, 128 - Length[extra]], local]
]

shortInteriorBridges[start_, path_, axioms_, limit_, states_, depth_:1] := Module[{
    terms, i, end, pair, bridge, mid, edges = {}, attempts = 0, rules, cache = <||>, edits,
    direct, hit, heads, results, symbolic, children, positions, known, branch, priority, windows, middle, sites
},
    If[Length[path] < 3, Return[{}]];
    terms = Prepend[First /@ path, start];
    rules := rules = shortBridgeRules[axioms];
    sites := sites = If[Binomial[Length[path], 2] - 1 > 256, shortSymbolicSites[terms, rules], {}];
    direct = shortPairRules[If[ AnyTrue[terms, shortSize[#] > limit&],
        axioms,
        Select[axioms, Function[p,
            With[{v = shortVars /@ p}, ! ContainsAll @@ v && ! ContainsAll @@ Reverse[v]]
        ]]
    ]];
    If[direct =!= {},
        Do[
            pair = terms[[segment]];
            hit = shortPairMatch[pair, direct];
            If[IntegerQ[hit], AppendTo[edges, {Sort[pair], hit}]],
            {segment, shortSegments[Length[path], 2, sites]}
        ]
    ];
    If[Length[path] < 4 || states <= 1, Return[edges]];
    edits[i_] := If[KeyExistsQ[cache, i], cache[i],
        cache[i] = shortBridgeEdits[terms[[i]], rules, limit, states]];
    results[i_] := results[i] = First /@ edits[i];
    symbolic[i_] := symbolic[i] = ! FreeQ[results[i], _proofCheckVariable];
    heads[i_] := heads[i] = Union[shortHead /@ results[i]];
    positions[i_] := positions[i] = shortFixedPositions[First[results[i]]];
    children[i_, k_] := children[i, k] = Union[shortArgumentHead[#, k]& /@ results[i]];
    Do[
        If[attempts >= 16, Break[]];
        {i, end} = segment;
        If[ ! shortCompatibleHeads[heads[i], heads[end]], Continue[]];
        If[ ! symbolic[i] && ! symbolic[end],
            If[DisjointQ[results[i], results[end]], Continue[]],
            If[ ! AllTrue[DeleteDuplicates[Join[positions[i], positions[end]]],
                shortCompatibleHeads[children[i, #], children[end, #]]&], Continue[]]
        ];
        attempts++;
        pair = terms[[{i, end}]];
        bridge = shortMeet[pair, edits[i], edits[end], limit];
        If[ ! ListQ[bridge], Continue[]];
        mid = bridge[[1, 1, 1]];
        Do[AppendTo[edges, {Sort[{pair[[k]], mid}], bridge[[k, 2]]}], {k, 2}],
        {segment, shortSegments[Length[path], 3, sites]}
    ];
    If[depth < 2 || Length[path] < 5, Return[edges]];
    known = AssociationMap[True&, terms];
    middle[] := middle[] = shortMiddleRules[axioms];
    branch[i_] := branch[i] = AnyTrue[results[i],
        FreeQ[#, _proofCheckVariable] && ! KeyExistsQ[known, shortFromTree[#]]&];
    priority[{a_, b_}] := Which[
        symbolic[a] && symbolic[b], 0,
        branch[a] && symbolic[b] || branch[b] && symbolic[a], 0,
        b - a >= 5 && branch[a] && branch[b], 1,
        branch[a] || branch[b], 2,
        True, 3
    ];
    windows = Select[shortSegments[Length[path], 4, sites],
        edits[First[#]] =!= {} && edits[Last[#]] =!= {}&];
    If[FreeQ[rules, _proofCheckVariable],
        windows = Select[windows, branch[First[#]] && branch[Last[#]]&]
    ];
    If[Length[windows] > 8, windows = windows[[Ordering[priority /@ windows, 8]]]];
    Do[
        {i, end} = segment;
        pair = terms[[segment]];
        bridge = shortExtendBridge[pair, edits /@ segment, rules, limit, states, end - i - 1, middle];
        If[ListQ[bridge],
            edges = Join[edges, shortEdges[<|"Goal" -> pair, "Chain" -> bridge|>, Identity]]
        ],
        {segment, windows}
    ];
    edges
]

shortAncestors[steps_, roots_] :=
    FixedPoint[Union[#, Flatten[Last[steps[#]]& /@ #]]&, Union[roots]]

(* All critical-pair penalties together are less than one inference. *)
shortCharge[steps_, set_] := Length[set] + Count[steps /@ set, {"cp", _}]/(Length[steps] + 1)

shortRequired[steps_, choices_, roots_, includeMasks_:False] := Module[{common = <||>, parents, mask, rows},
    (* Dense row numbers follow their parents. One bit per row avoids
       recursively copying ancestor lists along long derivations. *)
    parents[row_] := Fold[BitOr, 0, common /@ Last[row]];
    Do[
        mask = BitAnd @@ (parents /@ Lookup[choices, i, {steps[i]}]);
        common[i] = BitSet[mask, i],
        {i, Keys[steps]}
    ];
    mask = Fold[BitOr, 0, common /@ roots];
    rows = Select[Keys[steps], BitGet[mask, #] === 1&];
    If[includeMasks, {rows, common}, rows]
]

shortDependencyBound[vars_, mandatory_, score_] := Module[{k = Ceiling[score] - mandatory - 1},
    If[k < 0, Return[False]];
    If[k >= Length[vars] || Binomial[Length[vars], k] > 256, Return[True]];
    BooleanCountingFunction[{0, k}, vars]
]

shortDependencyModels[initial_, choices_, derived_, required_, roots_, base_] := Module[{
    optional = Complement[derived, required], vars, symbol, available, formula, instance,
    enabled, selected, candidate, live, best = initial, score, cost, block, bound, mandatory
},
    If[optional === {} || Length[optional] > 24, Return[initial]];
    vars = Table[Unique["shortRow$", {Temporary}], {Length[optional]}];
    symbol = AssociationThread[optional, vars];
    available[row_] := And @@ Lookup[symbol, Last[row], True];
    formula = And @@ Table[
        Implies[Lookup[symbol, i, True],
            Or @@ (available /@ Lookup[choices, i, {initial[i]}])],
        {i, derived}
    ];
    score = shortCharge[initial, Intersection[derived, shortAncestors[initial, roots]]];
    mandatory = Length[derived] - Length[optional];
    bound = shortDependencyBound[vars, mandatory, score];
    Do[
        If[bound === False, Break[]];
        instance = Quiet[SatisfiabilityInstances[formula && bound, vars, 1]];
        If[ ! MatchQ[instance, {{(True | False)..}}], Break[]];
        enabled = Union[required, Pick[optional, First[instance]]];
        candidate = initial;
        Do[
            selected = Select[choices[i], ContainsAll[enabled, Select[Last[#], # >= base&]]&];
            candidate[i] = First[MinimalBy[selected, Boole[First[#] === "cp"]&]],
            {i, Intersection[enabled, Keys[choices]]}
        ];
        live = Intersection[derived, shortAncestors[candidate, roots]];
        cost = shortCharge[candidate, live];
        If[cost < score,
            best = candidate;
            score = cost;
            bound = shortDependencyBound[vars, mandatory, score]
        ];
        (* A strict superset adds a full inference. Equal sets already use
           the cheapest available inference kind at every live row. *)
        block = Intersection[live, optional];
        If[block === {}, Break[]];
        formula = And[formula, Not[And @@ Lookup[symbol, block]]],
        {64}
    ];
    best
]

(* When every choice is mandatory, each option has a fixed set of
   optional ancestors. A negative marker charges only the type penalty. *)
shortRequiredCut[steps_, choices_, required_, base_, common_] := Module[{
    optional, parents, options, support, charge, plan, selected, pick
},
    optional = Select[Complement[Keys[steps], required], # >= base&];
    parents[i_] := parents[i] = Select[optional, BitGet[common[i], #] === 1&];
    options = KeyValueMap[Function[{i, rows}, pick[i, #]& /@ rows], choices];
    support[pick[i_, row_]] := Union[If[First[row] === "cp", {-1 - i}, {}],
        Catenate[parents /@ Last[row]]];
    charge[set_] := shortCharge[steps, Select[set, NonNegative]] +
        Count[set, _?Negative]/(Length[steps] + 1);
    plan = shortPathGroupsByCost[shortPathChoices[options, support], support];
    selected = shortPathCut[plan, support, charge, 8];
    If[selected === None, None, Join[steps, AssociationThread[Keys[choices], Last /@ First[selected]]]]
]

shortSelectSteps[initial_, alternatives_, base_, roots_] := Module[{
    steps = initial, choices, parents, keys, cost, best, chosen, score, change,
    reachable, derived, links, parts, required, signature, groups, assignments, live,
    active, consider, users, options, budget, size, current, dormant, drop, common
},
    If[alternatives === <||>, Return[steps]];
    choices = Association @ KeyValueMap[Function[{i, alts},
        i -> DeleteDuplicates[Prepend[alts, initial[i]]]
    ], alternatives];
    parents[i_] := Flatten[Last /@ Lookup[choices, i, {initial[i]}]];
    reachable = FixedPoint[Union[#, Flatten[parents /@ #]]&, roots];
    keys = Intersection[Keys[choices], reachable];
    If[keys === {}, Return[steps]];
    cost[] := shortCharge[steps, Select[shortAncestors[steps, roots], # >= base&]];
    best = cost[];
    {required, common} = shortRequired[initial, choices, roots, True];
    (* Rows with identical paid options can all take the cheapest option
       used by any live member without introducing a new dependency. *)
    signature[row_] := {First[row], Complement[Select[Last[row], # >= base&], required]};
    {choices, groups} = shortChoiceGroups[keys, choices, signature];
    assignments[group_] := shortChoiceAssignments[group, choices];
    If[ Times @@ (Length /@ Lookup[choices, First /@ groups]) <= 256,
        chosen = initial;
        Do[
            steps = Join[initial, Sequence @@ tuple];
            score = cost[];
            If[score < best, best = score; chosen = steps],
            {tuple, Tuples[assignments /@ groups]}
        ];
        Return[chosen]
    ];
    If[ContainsAll[required, keys],
        chosen = shortRequiredCut[initial, choices, required, base, common];
        If[chosen =!= None,
            steps = chosen;
            Return[If[cost[] < best, steps, initial]]
        ]
    ];
    (* Every alternative pays for the same required rows. Cut incoming
       links there but include the rows in every component's score. *)
    derived = Select[reachable, # >= base&];
    links = Flatten[Table[UndirectedEdge[i, j],
        {i, derived}, {j, Select[Complement[parents[i], required], # >= base&]}]];
    parts = Select[ConnectedComponents[Graph[derived, links]], IntersectingQ[#, keys]&];
    If[ Length[parts] > 1,
        Do[
            steps = shortSelectSteps[steps, KeyTake[alternatives, part], base, required],
            {part, parts}
        ];
        Return[steps]
    ];
    consider[alt_] := Module[{old = steps},
        steps = Join[old, alt];
        score = cost[];
        steps = old;
        If[score < best, best = score; change = alt]
    ];
    While[True,
        change = None;
        live = shortAncestors[steps, roots];
        active = Select[groups, IntersectingQ[#, live]&];
        Do[consider[alt], {group, active}, {alt, assignments[group]}];
        If[change =!= None, steps = Join[steps, change]; Continue[]];
        (* Share a dormant parent or retire a live one across unlike groups. *)
        users = GroupBy[Catenate[Table[
            current = Union @@ (Last[signature[steps[#]]]& /@ Intersection[group, live]);
            dormant = Complement[Catenate[Last[signature[#]]& /@ choices[First[group]]], live];
            {#, group}& /@ Join[current, dormant],
            {group, active}
        ]], First -> Last];
        budget = 256;
        Do[
            If[Length[users[parent]] < 2, Continue[]];
            drop = MemberQ[live, parent];
            options = Table[
                Select[assignments[group], FreeQ[Last[First[#]], parent] === drop&],
                {group, users[parent]}
            ];
            size = Times @@ (Length /@ options);
            If[size === 0 || size > budget, Continue[]];
            Do[consider[Join @@ tuple], {tuple, Tuples[options]}];
            budget -= size;
            If[budget === 0, Break[]],
            {parent, Keys[users]}
        ];
        If[change === None, Break[]];
        steps = Join[steps, change]
    ];
    shortDependencyModels[steps, choices, derived, required, roots, base]
]

(* Preserve the selected joint proof. Price unused alternatives in parent
   order so an expensive first derivation cannot hide a new route. *)
shortSearchSupport[initial_, alternatives_, base_, roots_] := Module[{
    steps = initial, support = <||>, live, parents, cost
},
    live = AssociationMap[True&, shortAncestors[steps, roots]];
    parents[row_] := Union[Flatten[support /@ Last[row]]];
    cost[row_] := shortCharge[steps, parents[row]] +
        Boole[First[row] === "cp"]/(Length[steps] + 1);
    Do[
        If[ ! KeyExistsQ[live, i] && KeyExistsQ[alternatives, i],
            steps[i] = First[MinimalBy[Prepend[alternatives[i], steps[i]], cost]]
        ];
        (* One common sentinel keeps the join cost independent of the number of premises. *)
        support[i] = If[i < base, {0}, Union[{i}, parents[steps[i]]]],
        {i, Keys[steps]}
    ];
    {steps, support}
]

shortFilePattern[p_] := Module[{v = shortVars[p]},
    p /. Thread[v -> Table["X" <> ToString[i], {i, Length[v]}]]
]

shortFilePaths[eq_, goal_, limit_, edges_:{}, base_:Infinity] := Module[{
    pairs, patterns, rules, instances, terms, links, repeated, nested, targets, counts,
    variants, paths, axioms
},
    repeated = Keys[Select[Counts[Last /@ edges], # > 1&]];
    rules = AssociationMap[shortPairRules[KeyTake[eq, {#}]]&, repeated];
    nested = Table[
        With[{p = shortPairMatch[First[e], rules[Last[e]], True]},
            If[ListQ[p] && p =!= First[e], p, Nothing]
        ],
        {e, Select[edges, KeyExistsQ[rules, Last[#]]&]}
    ];
    targets = Prepend[nested, goal];
    terms = Cases[targets, _shortNode, Infinity];
    variants = shortVariants[eq, shortVars, Table["X" <> ToString[i], {i, #}]&];
    pairs = Last /@ variants;
    patterns = Select[DeleteDuplicates[Catenate[pairs]], shortVars[#] =!= {}&];
    rules = MapIndexed[shortRule[{#, {}}, First[#2]]&, patterns];
    instances = If[rules === {}, {}, Catenate[Table[
        patterns[[Last /@ ReplaceList[t, rules]]],
        {t, terms}
    ]]];
    links = <||>;
    counts = Merge[{Select[Counts[Join[terms, instances]], # > 1&],
        shortJointEndpoints[targets, variants, shortVars]}, Max];
    If[Length[counts] < 2, Return[{{}, links}]];
    If[ ! DuplicateFreeQ[terms],
        terms = Join[terms, Catenate[Select[pairs, shortVars[#] === {}&]]];
        links = GroupBy[shortInterior[terms, shortRules[eq], limit], First -> Last, Min]
    ];
    paths = shortSharedPaths[pairs, counts, Keys[links], shortVars];
    If[AnyTrue[repeated, # >= base&],
        (* A one-edge lemma can conceal a cheaper derivation using only premises. *)
        axioms = Last /@ Select[variants, First[#] < base&];
        paths = DeleteDuplicates[Join[paths, shortSharedPaths[axioms, counts,
            Keys[Select[links, # < base&]], shortVars]]]
    ];
    {paths, links}
]

shortRules[eq_] := Flatten[KeyValueMap[Function[{i, p},
    If[Max[shortSize /@ p] <= 12, {shortRule[p, i], shortRule[Reverse[p], i]}, {}]
], eq]]

shortOrderAlternatives[steps_, choices_, later_] := Module[{
    graph, parts, index, keep, accepted = choices, order, deferred = <||>, dag, descendants
},
    If[later === <||>, Return[{steps, choices}]];
    graph[extra_] := Graph[Keys[steps], Flatten[Table[
        DirectedEdge[parent, i],
        {i, Keys[steps]},
        {parent, Union[Last[steps[i]], Catenate[Last /@ Lookup[choices, i, {}]],
            Catenate[Last /@ Lookup[extra, i, {}]]]}
    ]]];
    (* Only new edges inside a strongly connected component can close a cycle. *)
    parts = ConnectedComponents[graph[later]];
    index = Association[Catenate[MapIndexed[
        Function[{part, k}, (# -> First[k])& /@ part], parts]]];
    Do[
        keep = Select[later[i], FreeQ[index /@ Last[#], index[i]]&];
        If[Length[keep] < Length[later[i]], deferred[i] = Complement[later[i], keep]];
        If[keep =!= {}, accepted[i] = Union[Lookup[choices, i, {}], keep]],
        {i, Keys[later]}
    ];
    dag = graph[accepted];
    (* Adding parents to one row cannot change its own descendants in a DAG. *)
    Do[
        descendants = VertexOutComponent[dag, i];
        keep = Select[deferred[i], DisjointQ[Last[#], descendants]&];
        If[keep === {}, Continue[]];
        accepted[i] = Union[Lookup[accepted, i, {}], keep];
        dag = EdgeAdd[dag, DirectedEdge[#, i]& /@ Union[Catenate[Last /@ keep]]],
        {i, Take[Keys[deferred], UpTo[64]]}
    ];
    If[accepted === choices, Return[{steps, choices}]];
    order = Join[Keys[Select[steps, First[#] === "axiom"&]],
        Select[TopologicalSort[dag], First[steps[#]] =!= "axiom"&]];
    {AssociationThread[order, Lookup[steps, order]], accepted}
]

shortShallowFirst[steps_, choices_] := Module[{depth = <||>, parents, order},
    Do[
        parents = Join[Last[steps[i]], Catenate[Last /@ Lookup[choices, i, {}]]];
        depth[i] = If[parents === {}, 0, 1 + Max[depth /@ parents]],
        {i, Keys[steps]}
    ];
    order = SortBy[Keys[steps], depth];
    AssociationThread[order, Lookup[steps, order]]
]

shortGroundEdges[axioms_] :=
    AssociationMap[True&, DeleteDuplicates[Sort /@ Select[Values[axioms], First[#] =!= Last[#]&]]]

shortComponentLabels[groups_] :=
    Association[Catenate[MapIndexed[Thread[#1 -> First[#2]]&, groups]]]

shortComponentIndex[edges_] :=
    shortComponentLabels[ConnectedComponents[Graph[UndirectedEdge @@@ edges]]]

shortPathGroups[pairs_, axioms_] := Module[{edges, groups, index, crowded, paths, links, parts},
    edges = shortGroundEdges[axioms];
    index = shortComponentIndex[Keys[edges]];
    groups = GatherBy[pairs, index[First[#]]&];
    crowded = Catenate[Select[groups, Length[#] > 1&]];
    If[crowded === {} || Length[crowded] > 16, Return[groups]];
    paths = Keys[shortPathBlocks[edges, {#}]]& /@ crowded;
    links = Select[Subsets[Range[Length[paths]], {2}], IntersectingQ @@ paths[[#]]&];
    parts = ConnectedComponents[Graph[Range[Length[paths]], UndirectedEdge @@@ links]];
    Join[Select[groups, Length[#] === 1&], crowded[[#]]& /@ parts]
]

shortTreePaths[pairs_, axioms_] := Module[{edges, graph, paths, uses, links, reuse},
    If[Length[pairs] > 16, Return[None]];
    edges = shortGroundEdges[axioms];
    graph = Graph[UndirectedEdge @@@ Keys[shortPathBlocks[edges, pairs]]];
    If[ ! AcyclicGraphQ[graph] || ! ContainsAll[VertexList[graph], Catenate[pairs]], Return[None]];
    paths = FindShortestPath[graph, First[#], Last[#]]& /@ pairs;
    If[MemberQ[paths, {}], Return[None]];
    paths = Partition[#, 2, 1]& /@ paths;
    uses = GroupBy[Catenate[MapIndexed[Function[{path, id}, {Sort[#], First[id]}& /@ path], paths]],
        First -> Last];
    links = Catenate[Partition[#, 2, 1]& /@ Values[uses]];
    reuse = Length[pairs] - Length[ConnectedComponents[
        Graph[Range[Length[pairs]], UndirectedEdge @@@ DeleteDuplicates[links]]]];
    {paths, uses, reuse}
]

shortTreeOverlap[parts_, axioms_] := Module[{tree, paths, uses, reuse, routes, split},
    tree = shortTreePaths[Last /@ parts, axioms];
    If[tree === None, Return[None]];
    {paths, uses, reuse} = tree;
    split[pos_, path_] := {pos, {First[First[#]], Last[Last[#]]}}& /@
        SplitBy[path, uses[Sort[#]]&];
    routes = Catenate[MapThread[split, {First /@ parts, paths}]];
    (* Connecting all paths needs at least one reuse per additional path. *)
    If[Length[routes] - Length[Union[Sort /@ Last /@ routes]] === reuse,
        routes, None]
]

shortGroundLabels[axioms_] := Association[Reverse[KeyValueMap[
    If[First[#2] === Last[#2], Nothing, Sort[#2] -> #1]&, axioms]]]

shortGroundWeights[labels_, extra_] :=
    Length[labels] + 1 + (Boole[MemberQ[extra, #]]& /@ Values[labels])

shortPairRoutes[parts_, axioms_, extra_, shareTies_:False] := Module[{
    pairs = Last /@ parts, labels, edges, weights, graph, vertices, a, b, c, d, price,
    best = parts, cost, start, end, links, network, trial, route, shared, split, scale
},
    labels = shortPathBlocks[shortGroundLabels[axioms], pairs];
    edges = UndirectedEdge @@@ Keys[labels];
    weights = shortGroundWeights[labels, extra];
    graph = Graph[edges, EdgeWeight -> weights];
    vertices = VertexList[graph];
    If[ ! ContainsAll[vertices, Catenate[pairs]] || ! ConnectedGraphQ[graph], Return[None]];
    {a, b, c, d} = GraphDistance[graph, #]& /@ Catenate[pairs];
    price = Length[labels] + 1;
    cost = Total[GraphDistance[graph, First[#], Last[#]]& /@ pairs];
    (* A simple shared path earns less than one unit of the original cost.
       Give the private solution the same discount as one shared edge. *)
    scale = If[shareTies, Length[vertices], 1];
    cost = scale cost - Boole[shareTies];
    links = Join[edges, UndirectedEdge[start, #]& /@ vertices, UndirectedEdge[#, end]& /@ vertices];
    split[{pos_, pair_}, middle_] := {pos, #}& /@
        Select[Partition[Join[{First[pair]}, middle, {Last[pair]}], 2, 1], First[#] =!= Last[#]&];
    Do[
        (* The two extra vertices price the four private tails at the ends of a shared path. *)
        network = Graph[links, EdgeWeight -> Join[scale weights - Boole[shareTies],
            scale (a + If[reverse, d, c]), scale (b + If[reverse, c, d])]];
        trial = GraphDistance[network, start, end] + scale price;
        If[trial >= cost, Continue[]];
        route = FindShortestPath[network, start, end];
        shared = route[[{2, -2}]];
        best = Join[split[First[parts], shared], split[Last[parts], If[reverse, Reverse[shared], shared]]];
        cost = trial,
        {reverse, {False, True}}
    ];
    best
]

shortGroundParts[goal_, axioms_] := Module[{roots, heads, split, parts},
    roots = DeleteDuplicates[Catenate[Select[Values[axioms], First[#] =!= Last[#]&]]];
    If[shortVars[{goal, roots}] =!= {}, Return[None]];
    heads = AssociationMap[True&, First /@ roots];
    split[pair_, pos_] := Module[{children},
        children = If[KeyExistsQ[heads, pair[[1, 1]]], {}, shortChangedChildren[pair]];
        If[children === {}, {{pos, pair}},
            Catenate[split[pair[[All, #]], Append[pos, #]]& /@ children]]
    ];
    parts = split[goal, {}];
    If[IntersectingQ[roots, Cases[Join[Catenate[Last /@ parts], roots], _shortNode,
        {2, Infinity}]], Return[None]];
    parts
]

shortArgumentOrders[axioms_] := Module[{valid, links, slots, groups, order, edges},
    valid[{a_shortNode, b_shortNode}] := (List @@ Rest[a]) === shortVars[a] &&
        (List @@ Rest[b]) === shortVars[b] && Sort[shortVars[a]] === Sort[shortVars[b]];
    valid[_] := False;
    If[ ! AllTrue[Values[axioms], valid], Return[None]];
    If[AllTrue[Values[axioms], Rest[First[#]] === Rest[Last[#]]&], Return[<||>]];
    slots[t_] := AssociationThread[shortVars[t], Table[shortSlot[First[t], i], {i, Length[t] - 1}]];
    links[{a_, b_}] := MapThread[UndirectedEdge, {Values[slots[a]], slots[b] /@ shortVars[a]}];
    edges = Catenate[links /@ Values[axioms]];
    groups = ConnectedComponents[Graph[DeleteDuplicates[edges]]];
    If[AnyTrue[groups, ! DuplicateFreeQ[First /@ #]&], Return[None]];
    order = GroupBy[Catenate[groups], First -> Last];
    Select[order, ! OrderedQ[#]&]
]

shortReorder[t_, order_] := If[order === <||>, t,
    Replace[t, shortNode[f_, args__] /; KeyExistsQ[order, f] :>
        shortNode[f, Sequence @@ {args}[[order[f]]]], {0, Infinity}]
]

shortHeadParts[goal_, axioms_] := Module[{positions, paths, vertex, parts, index},
    positions[t_] := Position[t, _shortNode, {0, Infinity}, Heads -> False];
    paths = positions[First[goal]];
    If[paths =!= positions[Last[goal]], Return[None]];
    vertex[t_] := shortNode[First[t], Sequence @@ Table["X" <> ToString[i], {i, Length[t] - 1}]];
    parts = Table[
        With[{p = Append[pos, 1], pair = If[pos === {}, goal, Extract[#, pos]& /@ goal]},
            If[First[First[pair]] === First[Last[pair]], Nothing, {p, vertex /@ pair}]
        ],
        {pos, paths}
    ];
    index = shortComponentIndex[Values[axioms]];
    If[AllTrue[Last /@ parts, index[First[#]] === index[Last[#]]&], parts, None]
]

shortRootRoutes[parts_, axioms_, extra_, partition_:Automatic] := Module[{byPair, groups, solve, routes},
    byPair = GroupBy[parts, Sort[Last[#]]&];
    If[Length[byPair] === 1, Return[parts]];
    groups = If[partition === Automatic, shortPathGroups[Keys[byPair], axioms], partition];
    solve[group_] := With[{items = Catenate[byPair /@ group]},
        Which[
            Length[group] === 1, items,
            Length[items] === 2, shortPairRoutes[items, axioms, extra],
            True, shortTreeOverlap[items, axioms]
        ]
    ];
    routes = solve /@ groups;
    If[MemberQ[routes, None], None, Catenate[routes]]
]

shortRelevantRules[goal_, axioms_] := Module[{symbols, links, root, any, active},
    If[AnyTrue[Values[axioms], AnyTrue[#, StringQ]&], Return[axioms]];
    symbols[p_] := DeleteDuplicates[Cases[p, shortNode[f_, ___] :> f, {0, Infinity}]];
    links[{a_, b_}] := If[ContainsAll[shortVars[a], shortVars[b]],
        DirectedEdge[First[a], #]& /@ symbols[b],
        {DirectedEdge[First[a], any]}
    ];
    active = VertexOutComponent[Graph[DeleteDuplicates[Join[
        DirectedEdge[root, #]& /@ symbols[goal],
        Catenate[links /@ Values[axioms]], Catenate[links /@ (Reverse /@ Values[axioms])]
    ]]], root];
    If[MemberQ[active, any], Return[axioms]];
    active = AssociationMap[True&, active];
    Select[axioms, KeyExistsQ[active, First[First[#]]]&]
]

shortRootPlan[goal_, axioms_, extra_] := Module[{plan, relevant},
    plan = shortExactPlan[goal, axioms, extra];
    If[plan =!= None, Return[plan]];
    relevant = shortRelevantRules[goal, axioms];
    If[relevant === axioms || relevant === <||>, None, shortExactPlan[goal, relevant, extra]]
]

shortProjection[goal_, axioms_] := Module[{parts, rules = axioms, heads, order = <||>},
    heads = shortVars[Values[axioms]] =!= {};
    If[heads,
        order = shortArgumentOrders[axioms];
        If[order === None, Return[None]];
        rules = shortFilePattern /@ shortReorder[axioms, order];
        parts = shortHeadParts[shortReorder[goal, order], rules],
        parts = shortGroundParts[goal, rules]
    ];
    If[ListQ[parts] && parts =!= {}, {parts, rules, heads, order}, None]
]

shortExactPlan[goal_, axioms_, extra_] := Module[{projection, parts, rules, heads, order, routes},
    projection = shortProjection[goal, axioms];
    If[projection === None, Return[None]];
    {parts, rules, heads, order} = projection;
    routes = shortRootRoutes[parts, rules, extra];
    If[ListQ[routes], {routes, rules, heads, order}, None]
]

shortRootOnlyQ[goal_, axioms_] := ListQ[shortRootPlan[goal, axioms, {}]]

shortFileBoundQ[trace_] := Module[{
    goal = trace["Goal"], axioms = trace["Axioms"], projection, tree
},
    If[shortRootOnlyQ[goal, axioms], Return[True]];
    If[AnyTrue[trace["Rows"], #[[3]] =!= "rw"&], Return[False]];
    projection = shortProjection[goal, axioms];
    If[projection === None, Return[False]];
    tree = shortTreePaths[Last /@ First[projection], projection[[2]]];
    ListQ[tree] && First[trace["Score"]] === Length[tree[[2]]] + Last[tree]
]

shortBoundVariants[eq_, variables_, names_] := Module[{variants, ordered},
    variants = shortVariants[eq, variables, names];
    (* Match an erasing equation in the variable order of its larger side as well. *)
    ordered = Table[
        With[{v = variables /@ Last[variant]},
            If[Length[First[v]] === Length[Last[v]], Nothing,
                With[{all = First[MaximalBy[v, Length]]},
                    {First[variant], Last[variant] /. Thread[all -> names[Length[all]]]}
                ]
            ]
        ],
        {variant, variants}
    ];
    DeleteDuplicates[Join[variants, ordered]]
]

shortFileInstances[goal_, eq_, limit_, states_, samples_:{}] := Module[{variants, terms, ground},
    If[states <= 1, Return[{}]];
    variants = shortBoundVariants[Select[eq, shortVars[#] =!= {} &&
        Max[shortSize /@ #] <= Min[12, limit]&], shortVars, Table["X" <> ToString[i], {i, #}]&];
    If[variants === {}, Return[{}]];
    ground = Select[Values[eq], shortVars[#] === {}&];
    terms = DeleteDuplicates[Join[Cases[goal, _shortNode, Infinity], samples,
        Cases[ground, _shortNode, Infinity]]];
    shortBoundInstances[terms, variants, shortVars, shortSize, limit, states]
]

shortObjectInstances[targets_, pairs_] := Module[{
    patterns, names, vars, eq, variants, terms
},
    patterns = Select[pairs, ! FreeQ[#, _Pattern]&];
    If[patterns === {}, Return[{}]];
    names = With[{ps = patterns}, proofCheckPatternNames[ps]];
    vars[t_] := DeleteDuplicates[Cases[t, s_Symbol /; MemberQ[names, s], {-1}, Heads -> True]];
    eq = AssociationThread[Range[Length[patterns]], stripPatterns /@ patterns];
    variants = shortBoundVariants[eq, vars, Take[names, #]&];
    terms = DeleteDuplicates[Catenate[Level[#, {0, Infinity}]& /@
        Catenate[Join[targets, Select[pairs, FreeQ[#, _Pattern]&]]]]];
    First /@ shortBoundInstances[terms, variants, vars, LeafCount, 128, 129]
]

shortBoundInstances[terms_, variants_, variables_, size_, limit_, states_] := Module[{
    patterns, rules, tuples = {}, instantiate, known
},
    If[variants === {}, Return[{}]];
    patterns = Select[DeleteDuplicates[Catenate[Last /@ variants]], variables[#] =!= {}&];
    rules = MapIndexed[shortJointPattern[#, Sort[variables[#]], First[#2]]&, patterns];
    known = AssociationMap[True&, terms];
    Do[
        tuples = Take[DeleteDuplicates[Join[tuples, First /@ ReplaceList[t, rules, 8]]], UpTo[4]];
        If[Length[tuples] === 4, Break[]],
        {t, terms}
    ];
    instantiate[variant_, tuple_] := Module[{vars, pair, fresh},
        vars = Sort[variables[Last[variant]]];
        If[Length[vars] =!= Length[tuple], Return[Nothing]];
        pair = Sort[Last[variant] /. Thread[vars -> tuple]];
        If[First[pair] === Last[pair] || Max[size /@ pair] > limit, Return[Nothing]];
        fresh = Select[pair, ! KeyExistsQ[known, #]&];
        If[Length[known] + Length[fresh] > Length[terms] + states - 1, Return[Nothing]];
        Do[known[t] = True, {t, fresh}];
        {pair, First[variant]}
    ];
    DeleteDuplicates[Catenate[Table[instantiate[#, tuple]& /@ variants, {tuple, tuples}]]]
]

shortTraceTerms[trace_] := Module[{edges},
    edges = DeleteDuplicates[First /@ shortEdges[trace, Identity]];
    FindShortestPath[Graph[trace["Goal"], UndirectedEdge @@@ edges],
        First[trace["Goal"]], Last[trace["Goal"]]]
]

shortLiftPairs[goal_, graph_, reached_, file_:True] := Module[{
    nearest, ends, shape, eligible, constants, class, offset = Boole[file],
    choose, pairs, known, shapes, other, components, links, middle
},
    nearest[t_] := If[VertexQ[graph, t],
        First /@ TakeSmallestBy[Select[Transpose[{VertexList[graph], GraphDistance[graph, t]}],
            Length[First[#]] > offset && IntegerQ[Last[#]]&], Last, UpTo[256]], {}];
    ends = MapThread[Function[{side, root},
        DeleteDuplicates[Join[Select[Keys[side], Length[#] > offset&, 256], nearest[root]]]],
        {reached, goal}];
    (* A component containing only constants cannot escape via an argument rewrite. *)
    components = ConnectedComponents[graph];
    constants = shortComponentLabels[Select[components,
        AllTrue[#, Length[#] === offset&]&]];
    class[t_] := Which[
        Length[t] > offset, All,
        KeyExistsQ[constants, t], constants[t],
        VertexQ[graph, t], All,
        True, t
    ];
    shape[t_] := shape[t] = If[file,
        {First[t], class /@ Rest[t]}, {Head[t], class /@ (List @@ t)}];
    eligible[t_, index_] := KeyExistsQ[index, shape[t]] && index[shape[t]] =!= {t};
    choose[sides_] := Module[{groups = GroupBy[#, shape]& /@ sides, candidates},
        candidates = MapThread[Function[{terms, index}, Select[terms, eligible[#, index]&, 16]],
            {sides, Reverse[groups]}];
        Select[Tuples[candidates], First[#] =!= Last[#] && shape[First[#]] === shape[Last[#]]&, 16]
    ];
    pairs = DeleteDuplicatesBy[choose[ends], Sort];
    If[Length[pairs] >= 16 || MemberQ[ends, {}], Return[pairs]];
    known = DeleteDuplicates[Catenate[ends]];
    shapes = AssociationMap[True&, shape /@ known];
    other = Select[Complement[VertexList[graph], known],
        Length[#] > offset && KeyExistsQ[shapes, shape[#]]&, 256];
    If[other === {}, Return[pairs]];
    links = Take[choose[{known, other}], UpTo[16 - Length[pairs]]];
    pairs = Join[pairs, links];
    If[Length[pairs] >= 16 || Length[links] < 2, Return[pairs]];
    middle = Select[components, IntersectingQ[#, Last /@ links]&];
    If[Length[middle] < 2, Return[pairs]];
    middle = Select[Complement[Catenate[middle], other, known], Length[#] > offset&, 256];
    Take[DeleteDuplicatesBy[Join[pairs, choose[{middle, middle}]], Sort], UpTo[16]]
]

shortObjectLift[targets_, graph_, positions_] := Module[{
    edges = positions, windows, path, term, key, room = 128
},
    windows = DeleteDuplicatesBy[Catenate[shortLiftPairs[#, graph, {<||>, <||>}, False]& /@
        Take[targets, UpTo[5]]], Sort];
    Do[
        term = First[pair];
        path = shortGroundSteps[graph, term, Last[pair], positions];
        If[ ! ListQ[path] || Length[path] > room + 1 || AllTrue[path, Last[#] === {}&] ||
            AnyTrue[path, LeafCount[First[#]] > 128&], Continue[]];
        room -= Length[path] - 1;
        Do[
            key = Sort[{term, First[step]}];
            If[ ! KeyExistsQ[edges, key], edges[key] = Last[step]];
            term = First[step],
            {step, path}
        ],
        {pair, windows}
    ];
    If[Length[edges] === Length[positions], {graph, positions},
        {Graph[VertexList[graph], UndirectedEdge @@@ Keys[edges]], edges}]
]

shortLiftEdges[goal_, ground_, limit_, states_, trace_:None, reached_:None] := Module[{
    labels, graph, terms, windows = {}, lift, room = states - 1
},
    If[states <= 1, Return[{}]];
    If[trace =!= None && Length[trace["Chain"]] > 3,
        terms = shortTraceTerms[trace];
        If[Length[terms] > 4,
            windows = Select[terms[[#]]& /@ shortSegments[Length[terms] - 1, 3],
                shortChangedChildren[#, 1] =!= {}&, 16]
        ]
    ];
    If[shortChangedChildren[goal, 1] =!= {}, PrependTo[windows, goal]];
    labels = GroupBy[ground, First -> Last];
    graph = Graph[UndirectedEdge @@@ Keys[labels]];
    If[ListQ[reached],
        windows = DeleteDuplicates[Join[windows, shortLiftPairs[goal, graph, reached]]]
    ];
    If[windows === {}, Return[{}]];
    lift[{start_, end_}] := Module[{path, term = start, next, pos, pair, edge},
        If[room <= 0, Return[{}]];
        path = shortGroundSteps[graph, term, end];
        If[ ! ListQ[path] || Length[path] > room + 1 || AllTrue[path, Last[#] === {}&] ||
            AnyTrue[path, shortSize[First[#]] > limit&], Return[{}]];
        room -= Length[path] - 1;
        Catenate[Table[
            {next, pos} = step;
            pair = Sort[{term, next}];
            edge = Sort[Extract[#, pos]& /@ pair];
            term = next;
            {pair, #}& /@ labels[edge],
            {step, path}
        ]]
    ];
    Catenate[lift /@ windows]
]

shortRootPath[goal_, axioms_, extra_, derive_:None] := Module[{
    labels, weights, graph, path, pos, pair, parts, current = First[goal], chain, uses,
    key, shared = <||>, edges, plan, rules, heads, order, restore
},
    plan = shortRootPlan[goal, axioms, extra];
    If[plan === None, Return[None]];
    {parts, rules, heads, order} = plan;
    current = shortReorder[current, order];
    restore = Ordering /@ order;
    labels = shortGroundLabels[rules];
    weights = shortGroundWeights[labels, extra];
    graph = Graph[Union[Catenate[Last /@ parts], Catenate[Keys[labels]]],
        UndirectedEdge @@@ Keys[labels], EdgeWeight -> weights];
    uses = Counts[Sort /@ Last /@ parts];
    chain = Catenate[Table[
        {pos, pair} = part;
        key = Sort[pair];
        If[ ! KeyExistsQ[shared, key],
            path = FindShortestPath[graph, First[pair], Last[pair]];
            edges = Partition[path, 2, 1];
            If[derive =!= None && uses[key] > 1 && Length[edges] > 1,
                shared[key] = derive[shortReorder[path, restore], labels /@ (Sort /@ edges)]
            ]
        ];
        If[KeyExistsQ[shared, key], edges = {pair}];
        Table[
            current = If[pos === {}, Last[edge],
                ReplacePart[current, pos -> If[heads, First[Last[edge]], Last[edge]]]];
            {{shortReorder[current, restore], Last[goal]},
                Lookup[shared, Key[Sort[edge]], labels[Sort[edge]]]},
            {edge, edges}
        ],
        {part, parts}
    ]];
    If[shortReorder[current, restore] === Last[goal], chain, None]
]

shortImprove[trace_, hints_, {depth_, limit_, states_}, premises_:<||>] := Module[
    {ids = <||>, eq = <||>, steps = <||>, names, key, n, chain, rules, live, cost, left, right,
        join, pair, label, alternatives = <||>, max, roots, derivation, parent, result,
        paths, links, anchor, edge, rule, vertices, interior, hintSamples, later = <||>, rank,
        ground, quantified, derive, discarded, preferred,
        support = <||>, samples, expansions, edges = {}, known, base, axioms, direct, charge, bridges},
    axioms = Join[trace["Axioms"], First /@ premises];
    Do[
        key = shortKey[axioms[name]];
        If[KeyExistsQ[ids, key], Continue[]];
        n = Length[eq];
        ids[key] = n;
        label[n] = name;
        eq[n] = axioms[name];
        steps[n] = {"axiom", {}},
        {name, Keys[axioms]}
    ];
    base = Length[eq];
    Do[
        names = (ids[shortKey[#]]&) /@ source["Axioms"];
        If[ ! AllTrue[Values[names], IntegerQ[#] && # < base&], shortFail["DifferentAxiom"]];
        Do[
            key = shortKey[row[[2]]];
            derivation = {row[[3]], names /@ row[[4]]};
            If[ ! KeyExistsQ[ids, key],
                n = Length[eq];
                ids[key] = n;
                eq[n] = row[[2]];
                steps[n] = derivation,
                n = ids[key];
                If[n >= base && First[derivation] =!= "orient" && derivation =!= steps[n],
                    If[AllTrue[Last[derivation], # < n&],
                        alternatives[n] = Union[Lookup[alternatives, n, {}], {derivation}],
                        later[n] = Union[Lookup[later, n, {}], {derivation}]
                    ]
                ]
            ];
            names[First[row]] = ids[key],
            {row, source["Rows"]}
        ];
        edges = Join[edges, shortEdges[source, names]],
        {source, Append[hints, trace]}
    ];
    pair = trace["Goal"];
    If[ First[pair] === Last[pair],
        Return[shortWrite[trace, {}, {}, eq, steps, base, label, premises]]
    ];
    derive[path_, refs_] := Module[{prev = First[refs], anchor = First[path], id},
        Do[
            id = Length[eq];
            eq[id] = If[First[shortFilePattern[eq[prev]]] === shortFilePattern[anchor],
                {anchor, path[[i + 1]]}, {path[[i + 1]], anchor}];
            steps[id] = {"rw", {prev, refs[[i]]}};
            prev = id,
            {i, 2, Length[refs]}
        ];
        prev
    ];
    chain = shortRootPath[pair, Take[eq, base], Select[Range[0, base - 1],
        KeyExistsQ[premises, label[#]]&], derive];
    If[ListQ[chain],
        Return[shortWrite[trace, chain, shortAncestors[steps, Last /@ chain], eq, steps,
            base, label, premises]]
    ];
    direct = shortDirect[pair, Take[eq, base]];
    If[ IntegerQ[direct],
        chain = {{{Last[pair], Last[pair]}, direct}};
        Return[shortWrite[trace, chain, {direct}, eq, steps, base, label, premises]]
    ];
    chain = {First[#], names[Last[#]]}& /@ trace["Chain"];
    (* Reflexivity and every direct axiom instance have already been checked. *)
    live[path_] := shortAncestors[steps, Last /@ path];
    charge[set_] := shortCharge[steps, set];
    cost[path_] := Length[path] + charge[Select[live[path], # >= base&]];
    If[Length[chain] <= 2 && cost[chain] === 2,
        Return[shortWrite[trace, chain, live[chain], eq, steps, base, label, premises]]
    ];
    If[ First[trace["Score"]] > 2 || trace["Score"][[2]] > 0,
        join = shortBridge[pair, Take[eq, base], limit, states,
            If[depth >= 2, Ceiling[cost[chain]] - 1, 2]];
        If[ ListQ[join],
            If[Length[join] === 2,
                Return[shortWrite[trace, join, live[join], eq, steps, base, label, premises]]
            ];
            chain = join
        ]
    ];
    {paths, links} = shortFilePaths[eq, pair, limit, edges, base];
    preferred = shortRepeated[{pair}, {}];
    Do[
        Do[
            {anchor, edge} = move;
            parent = ids[shortKey[{anchor, First[edge]}]];
            rule = Lookup[ids, Key[shortKey[edge]], links[Sort[edge]]];
            result = If[shortFilePattern[eq[parent]] === shortFilePattern[{anchor, First[edge]}],
                {anchor, Last[edge]}, {Last[edge], anchor}];
            key = shortKey[result];
            If[ ! KeyExistsQ[ids, key],
                n = Length[eq];
                ids[key] = n;
                eq[n] = result;
                steps[n] = {"rw", {parent, rule}}
            ],
            {move, shortPathMoves[path, KeyExistsQ[ids, shortKey[#]]&, shortVars, preferred]}
        ],
        {path, paths}
    ];
    {steps, alternatives} = shortOrderAlternatives[steps, alternatives, later];
    steps = shortShallowFirst[steps, alternatives];
    rank = AssociationThread[Keys[steps], Range[Length[steps]]];
    rules = shortRules[eq];
    max = Max[shortSize /@ Flatten[Values[eq]]];
    Do[
        n = ids[shortKey[{First[e], Last[p]}]];
        If[ IntegerQ[n] && n >= base && rank[n] > Max[rank[i], rank[Last[e]]],
            alternatives[n] = Union[Lookup[alternatives, n, {}], {{"rw", {i, Last[e]}}}]
        ],
        {i, Keys[eq]}, {p, {eq[i], Reverse[eq[i]]}}, {e, shortEdits[First[p], rules, max]}
    ];
    Do[alternatives[i] = Union[alternatives[i], {steps[i]}], {i, Keys[alternatives]}];
    roots = Union[Last /@ chain];
    steps = shortSelectSteps[steps, alternatives, base, roots];
    {steps, support} = shortSearchSupport[steps, alternatives, base, roots];
    samples = DeleteDuplicates[Cases[{trace["Goal"], First /@ trace["Chain"]},
        _shortNode, Infinity]];
    hintSamples = Complement[Cases[{#["Goal"], First /@ #["Chain"]}& /@ hints,
        _shortNode, Infinity], samples];
    expansions = Flatten[KeyValueMap[Function[{i, p},
        {shortExpansions[p, i, samples, limit, hintSamples],
            shortExpansions[Reverse[p], i, samples, limit, hintSamples]}
    ], eq]];
    rules = Join[rules, expansions];
    {left, right, discarded} = shortRadii[pair, rules, depth, limit, states, support, charge];
    edges = shortConnect[trace["Goal"], edges, left, right];
    If[Length[chain] > 2,
        vertices = Flatten[First /@ edges, 1];
        interior = shortInterior[vertices, rules, limit, pair, left, right, states - 1];
        edges = Join[edges, shortConnect[pair, interior, left, right, vertices]]
    ];
    (* Ground equations already describe concrete edges without generating any states. *)
    ground = KeyValueMap[
        If[First[#2] =!= Last[#2] && shortVars[#2] === {}, {Sort[#2], #1}, Nothing]&,
        eq];
    If[ground =!= {},
        quantified = KeyDrop[eq, Last /@ ground];
        If[quantified =!= <||>,
            ground = Join[ground, shortInterior[Flatten[First /@ ground, 1],
                shortRules[quantified], limit]]
        ]
    ];
    ground = Join[ground, shortFileInstances[pair, eq, limit, states, Join[samples, hintSamples]]];
    If[ground =!= {},
        ground = Join[ground, shortLiftEdges[pair, ground, limit, states, trace, {left, right}]];
        edges = DeleteDuplicates[Join[edges, shortConnect[pair, ground, left, right]]]
    ];
    If[discarded =!= {}, edges = DeleteDuplicates[Join[edges, discarded]]];
    known = shortKnownPath[trace["Goal"], edges, support, charge];
    bridges = shortInteriorBridges[First[pair], known, Take[eq, base], limit, states, depth];
    If[bridges =!= {},
        known = shortKnownPath[pair, Join[edges, bridges], support, charge]
    ];
    If[ known =!= {} && cost[known] < cost[chain],
        chain = {{First[#], Last[trace["Goal"]]}, Last[#]}& /@ known
    ];
    join = shortJoin[left, right, cost[chain] + 1, charge];
    If[ join =!= None,
        pair = trace["Goal"];
        chain = Flatten[Table[
            pair[[side]] = First[e];
            {pair, Last[e]},
            {side, 2}, {e, join[[side]]}
        ], 1]
    ];
    If[ roots =!= Union[Last /@ chain],
        steps = shortSelectSteps[steps, alternatives, base, Union[Last /@ chain]]
    ];
    shortWrite[trace, chain, live[chain], eq, steps, base, label, premises]
]

shortInference[name_, formula_, kind_, refs_] := "cnf(" <> name <> ", plain, " <>
    formula <> ", inference(" <> kind <> ", [status(thm)], [" <> StringRiffle[refs, ", "] <> "]))."

shortWrite[trace_, chain_, cited_, eq_, steps_, base_, label_, premises_] := Module[{
    used, out, write, prev, live = AssociationMap[True&, cited]
},
    used = Select[Keys[steps], # >= base && KeyExistsQ[live, #]&];
    label[i_] := "tL" <> ToString[i];
    write[name_, p_, sign_, kind_, refs_] :=
        shortInference[name, StringRiffle[shortText /@ p, sign], kind, refs];
    prev = "goal_0";
    out = Join[trace["Prefix"],
        Last /@ Values[KeyTake[premises, label /@ Select[cited, # < base&]]],
        Table[write[label[i], eq[i], " = ", First[steps[i]], label /@ Last[steps[i]]], {i, used}],
        trace["Middle"],
        Table[With[{name = "g0_" <> ToString[i - 1], parent = prev},
            prev = name;
            write[name, chain[[i, 1]], " != ", "rw", {parent, label[chain[[i, 2]]]}]
        ], {i, Length[chain]}],
        {shortEnd[prev]}, trace["Tail"]];
    StringRiffle[out, "\n"] <> "\n"
]

shortProblem[clean_String] := Module[{records, fields, formula, pieces, pair, axioms = <||>,
    goals = <||>, name},
    records = atpTstpRecords[clean];
    If[records === {} || ! AllTrue[records, First[#] === "cnf"&] ||
        StringRiffle[("cnf(" <> Last[#] <> ").")& /@ records, "\n"] =!= clean,
        shortFail["UnsupportedUnitProblem"]];
    Do[
        fields = atpTstpSplit[Last[record]];
        If[ ! MatchQ[fields, {_, "axiom" | "negated_conjecture", _}], shortFail["UnsupportedUnitProblem"]];
        name = First[fields];
        If[ ! StringMatchQ[name, RegularExpression["[A-Za-z0-9_]+"]] ||
            KeyExistsQ[axioms, name] || KeyExistsQ[goals, name], shortFail["UnsupportedUnitProblem"]];
        formula = Last[fields];
        While[StringStartsQ[formula, "("] && StringEndsQ[formula, ")"],
            formula = StringTrim[StringTake[formula, {2, -2}]]];
        pieces = StringSplit[formula, If[fields[[2]] === "axiom", "=", "!="], All];
        If[Length[pieces] =!= 2, shortFail["UnsupportedUnitProblem"]];
        pair = shortTerm /@ pieces;
        If[fields[[2]] === "axiom", axioms[name] = shortKey[pair], goals[name] = Sort[pair]],
        {record, records}
    ];
    If[axioms === <||> || Length[goals] =!= 1 || shortVars[First[goals]] =!= {},
        shortFail["UnsupportedUnitProblem"]];
    {axioms, goals}
]
shortProblem[_] := shortFail["UnsupportedUnitProblem"]

(* A scheduled clausal run may finish by demodulation before completion
   starts. Translate its positive units and one negative chain. shortReplay
   checks the translated leaves against the input and every inference. *)
shortScheduledLines[proof_, source_] := Module[{
    ids = <||>, positive = {}, negative = {}, prev = None, label, name, formula,
    step, kind, refs, parents, next, reason, fail, closed = False, record, fields,
    tag, seen = <||>, closing = None
},
    fail[] := shortFail["UnsupportedCompletionTrace"];
    label[] := If[Length[negative] === 1, "goal_0", "g0_" <> ToString[Length[negative] - 2]];
    Do[
        If[First[record] =!= "cnf", Continue[]];
        fields = atpTstpSplit[Last[record]];
        If[ ! MatchQ[fields, {_, "plain" | "axiom" | "negated_conjecture", _, _}], Continue[]];
        {name, formula} = fields[[{1, 3}]];
        If[fields[[2]] =!= "plain" && ! StringMatchQ[name, "c" ~~ DigitCharacter..], Continue[]];
        If[closed || KeyExistsQ[seen, name], fail[]];
        seen[name] = True;
        If[fields[[2]] =!= "plain",
            (* The native writer can cite an original unit by name. Keep that
               name so replay must check the particular input clause. *)
            tag = StringCases[Last[fields], RegularExpression[
                "^file\\('(?:\\./)?input',\\s*([A-Za-z0-9_]+)\\)$"] -> "$1"];
            If[ ! MatchQ[tag, {_String}] ||
                (fields[[2]] === "negated_conjecture") =!= StringContainsQ[formula, "!="], fail[]];
            While[StringStartsQ[formula, "("] && StringEndsQ[formula, ")"],
                formula = StringTrim[StringTake[formula, {2, -2}]]];
            kind = "cnf_transformation";
            reason = "file('./" <> source <> "', " <> First[tag] <> ")",
            step = atpTstpGeneral[Last[fields]];
            If[ ! MatchQ[step, "inference"[_String, _List, {__String}]], fail[]];
            {kind, refs} = {First[step], Last[step]};
            If[kind === "equality_resolution" && formula === "$false" && refs === {prev},
                closed = True;
                Continue[]
            ];
            If[kind === "resolution" && formula === "$false" && Length[refs] === 2,
                parents = DeleteCases[refs, prev];
                If[Length[parents] =!= 1 || ! KeyExistsQ[ids, First[parents]], fail[]];
                closing = shortInference["contradiction_0", "$false", "resolution", {label[], ids[First[parents]]}];
                closed = True;
                Continue[]
            ];
            If[kind === "cnf_transformation",
                reason = "file('./" <> source <> "')",
                If[ ! MemberQ[{"demodulation", "superposition"}, kind] || Length[refs] =!= 2, fail[]];
                reason = If[kind === "demodulation", "rw", "cp"]
            ]
        ];
        If[StringContainsQ[formula, "!="],
            If[prev === None,
                If[kind =!= "cnf_transformation", fail[]];
                AppendTo[negative, "cnf(goal_0, negated_conjecture, " <> formula <> ", " <> reason <> ")."],
                parents = DeleteCases[refs, prev];
                If[kind === "cnf_transformation" || Length[parents] =!= 1 || ! KeyExistsQ[ids, First[parents]], fail[]];
                next = "g0_" <> ToString[Length[negative] - 1];
                AppendTo[negative, shortInference[next, formula, "rw", {label[], ids[First[parents]]}]]
            ];
            prev = name,
            next = "t" <> ToString[Length[ids]];
            If[kind === "cnf_transformation",
                AppendTo[positive, "cnf(" <> next <> ", axiom, " <> formula <> ", " <> reason <> ")."],
                If[ ! ContainsAll[Keys[ids], refs], fail[]];
                AppendTo[positive, shortInference[next, formula, reason, ids /@ refs]]
            ];
            ids[name] = next
        ],
        {record, atpTstpRecords[proof]}
    ];
    If[ ! closed || negative === {}, fail[]];
    Join[positive, negative, {If[closing === None, shortEnd[label[]], closing]}]
]

(* The library calls its source "input". Replay checks the converted units
   against the actual source before any of them can enter the search. *)
shortLibraryProof[input_, lane_, seconds_, shorten_:Automatic] := Module[{
    problem, config, result, lines, source, convert, method
},
    {problem, source} = Switch[input,
        shortInput[_String], {First[input], "input"},
        _String, {Import[input, "Text"], FileNameTake[input]},
        _, shortFail["UnsupportedUnitProblem"]
    ];
    If[ ! StringQ[problem], shortFail["UnsupportedUnitProblem"]];
    problem = shortUnitText[problem];
    shortProblem[problem];
    If[ ! TrueQ[$TPTPInProcess], shortFail["FindProofUnavailable"]];
    config = Switch[lane,
        "bare", {"GoalWeightMode" -> 0, "LRS" -> False, "GoalConeRequired" -> False, "SInE" -> False},
        "weighted", {"GoalConeRequired" -> False},
        "cone", {"GoalWeightMode" -> 2},
        Automatic, None,
        _, shortFail["UnsupportedLane"]
    ];
    method = If[config === None, {"Clausal"}, {"Clausal", "Strategy" -> "GoalWeightedCompletion", Sequence @@ config}];
    result = Catch[atpTptpRunText[problem, seconds, Sequence @@ atpClausalArguments[
        Append[method, "ShortenProof" -> shorten], Automatic]], "TATPError"];
    If[ ! AssociationQ[result] || ! MemberQ[{"Theorem", "Unsatisfiable"}, result["SZS"]] ||
        ! StringQ[result["Proof"]] || result["Proof"] === "", shortFail["FindProofFailed"]];
    If[ ! StringFreeQ[source, "'" | "\\" | "\r" | "\n"], shortFail["UnsupportedAxiomSource"]];
    lines = Select[StringSplit[result["Proof"], "\n"],
        StringContainsQ[#, RegularExpression["^cnf\\((?:t\\w*|goal_0|g0_\\w+|contradiction_0),"]]&];
    convert[line_] := Module[{fields = atpTstpSplit[StringTake[line, {5, -3}]]},
        If[Length[fields] =!= 4 || ! StringStartsQ[Last[fields], "inference(equality_encoding," | "file("],
            Return[line]];
        If[fields[[2]] === "plain", fields[[2]] = "axiom"];
        "cnf(" <> StringRiffle[Most[fields], ", "] <> ", file('./" <> source <> "'))."
    ];
    lines = If[lines === {} && lane === Automatic,
        shortScheduledLines[result["Proof"], source], convert /@ lines];
    StringRiffle[Join[{"% SZS output start CNFRefutation"}, lines,
        {"% SZS output end CNFRefutation"}], "\n"] <> "\n"
]

shortProofTree[pair_, tag_] := proofCheckMark[
    Replace[pair, shortNode[f_, args___] :> proofCheckNode[f, {args}], {0, Infinity}],
    shortVars[pair], ToString[tag]]

shortInstanceQ[parent_, result_] :=
    ReplaceList[result, shortPairRules[<|1 -> parent|>], 1] =!= {}

(* A demodulation can use a separate instance of the same directed equality
   at several disjoint sites. All sites and unchanged branches must agree
   on one substitution for the source clause. *)
shortParallelQ[host_, law_, result_] := Module[{
    source = shortProofTree[host, 1], rule = shortProofTree[law, 2],
    goal = shortProofTree[result, 0], try
},
    try[{from_, to_}, target_] := Module[{walk, match, pairs = {}, changed = False},
        If[ ! MatchQ[from, _proofCheckNode], Return[False]];
        match[p_, t_] := proofCheckUnifier[p, t, MatchQ[#, proofCheckVariable["2", _]]&];
        walk[x_, y_] := Module[{left, right},
            If[ MatchQ[x, _proofCheckVariable],
                AppendTo[pairs, {x, y}];
                Return[True]
            ];
            If[ First[x] === First[from],
                left = match[from, x];
                If[ AssociationQ[left],
                    right = match[to, y];
                    If[ AssociationQ[right],
                        changed = True;
                        Do[AppendTo[pairs, {left[v], right[v]}], {v, Intersection[Keys[left], Keys[right]]}];
                        Return[True]
                    ]
                ]
            ];
            MatchQ[y, _proofCheckNode] && First[x] === First[y] &&
                Length[Last[x]] === Length[Last[y]] && And @@ MapThread[walk, {Last[x], Last[y]}]
        ];
        If[ ! And @@ MapThread[walk, {source, target}] || ! changed, Return[False]];
        pairs === {} || AssociationQ[proofCheckUnifier[
            proofCheckNode[0, pairs[[All, 1]]], proofCheckNode[0, pairs[[All, 2]]],
            MatchQ[#, proofCheckVariable["1", _]]&
        ]]
    ];
    AnyTrue[Tuples[{{rule, Reverse[rule]}, {goal, Reverse[goal]}}], try @@ #&]
]

(* Standardize the two parents apart. Only parent variables may bind.
   One substitution must justify both the overlap and the resulting equation. *)
shortOverlapQ[parents_, conclusion_] := Module[{a, b, goal, check},
    {a, b} = MapIndexed[shortProofTree[#, First[#2]]&, parents];
    goal = shortProofTree[conclusion, 0];
    check[{lhs_, rhs_}, {from_, to_}] := AnyTrue[
        Position[lhs, _proofCheckNode | _proofCheckVariable, {0, Infinity}, Heads -> False],
        Function[pos, With[{sub = If[pos === {}, lhs, Extract[lhs, pos]],
            replaced = If[pos === {}, to, ReplacePart[lhs, pos -> to]]},
            AnyTrue[{goal, Reverse[goal]}, Function[pair,
                AssociationQ[proofCheckUnifier[proofCheckNode[0, {sub, rhs, replaced}],
                    proofCheckNode[0, Prepend[pair, from]], MatchQ[#, proofCheckVariable["1" | "2", _]]&]]]]
        ]]];
    AnyTrue[{{a, b}, {b, a}}, Function[p,
        AnyTrue[Tuples[Transpose[{p, Reverse /@ p}]], check @@ #&]]]
]

shortReplay[path_, text_, input_:None] := Module[{trace, prefix, leaves, files, source, problem, checked,
    invalid, pair, parents, prev, rule, step, refs, cites},
    invalid[] := shortFail["StrictReplayFailed", <|"Source" -> path|>];
    trace = shortTrace[text];
    prefix = Select[trace["Prefix"], ! StringStartsQ[#, "%"]&];
    leaves = Join[prefix, trace["Middle"]];
    refs = StringCases[leaves, RegularExpression[
        "^cnf\\(\\w+, (?:axiom|negated_conjecture), [^']+, file\\('([^']+)'(?:,\\s*(\\w+))?\\)\\)\\.$"] ->
        {"$1", "$2"}];
    If[Length[trace["Middle"]] =!= 1 || Length[prefix] =!= Length[trace["Axioms"]] ||
        ! StringStartsQ[Last[leaves], "cnf(goal_0, negated_conjecture, "] ||
        ! MatchQ[refs, {{{_String, _String}}..}], invalid[]];
    refs = First /@ refs;
    If[MatchQ[input, shortInput[_String]],
        If[Union[refs[[All, 1]]] =!= {"./input"}, invalid[]];
        source = First[input],
        files = DeleteDuplicates[ExpandFileName[If[StringStartsQ[#, "/"], #,
            FileNameJoin[{DirectoryName[path], #}]]]& /@ refs[[All, 1]]];
        If[Length[files] =!= 1 || FileType[First[files]] =!= File, invalid[]];
        source = Import[First[files], "Text"]
    ];
    If[ ! StringQ[source], invalid[]];
    problem = shortProblem[shortUnitText[source]];
    checked = trace["Axioms"];
    cites[records_, name_, eq_] := If[name === "", MemberQ[Values[records], eq], records[name] === eq];
    If[ ! cites[Last[problem], refs[[-1, 2]], Sort[trace["Goal"]]] ||
        ! And @@ MapThread[cites[First[problem], #1, shortKey[#2]]&,
            {Most[refs[[All, 2]]], Values[checked]}], invalid[]];
    Do[
        pair = row[[2]];
        parents = checked /@ Last[row];
        If[ ! TrueQ[Switch[row[[3]],
            "orient", Length[parents] === 1 && shortKey[First[parents]] === shortKey[pair],
            "rw", If[Length[parents] === 1, shortKey[First[parents]] === shortKey[pair],
                Length[parents] === 2 && (shortOverlapQ[parents, pair] || shortParallelQ[First[parents], Last[parents], pair])],
            "instantiate", Length[parents] === 1 && shortInstanceQ[First[parents], pair],
            "cp", Length[parents] === 2 && shortOverlapQ[parents, pair],
            _, False]], invalid[]];
        checked[First[row]] = pair,
        {row, trace["Rows"]}
    ];
    prev = trace["Goal"];
    step[next_] := AnyTrue[{1, 2}, Function[i,
        prev[[3 - i]] === next[[3 - i]] &&
        shortDirect[{prev[[i]], next[[i]]}, <|1 -> rule|>] === 1]];
    Do[
        pair = First[edge];
        rule = checked[Last[edge]];
        If[ shortVars[pair] =!= {} || ! TrueQ[step[pair] || step[Reverse[pair]] || shortParallelQ[prev, rule, pair]],
            invalid[]
        ];
        prev = pair,
        {edge, trace["Chain"]}
    ];
    If[First[prev] =!= Last[prev], invalid[]];
    trace
]

shortCheck[path_] := shortReplay[path, Import[path, "Text"]]

shortCheckText[path_, text_] := (
    If[ ! StringQ[Export[path, text, "Text"]], shortFail["ProofWriteFailed"]];
    shortCheck[path]
)

shortCompatibleHints[trace_, premises_, candidates_] := Module[{allowed, goal},
    allowed = shortKey /@ Join[Values[trace["Axioms"]], First /@ Values[premises]];
    goal = Sort[trace["Goal"]];
    Select[candidates, Sort[#["Goal"]] === goal &&
        ContainsAll[allowed, shortKey /@ Values[#["Axioms"]]]&]
]

(* A TSTP file never directs us to launch a search on a path taken from a citation. *)
shortNativeTrial[input_, temp_, lane_, slice_, shorten_:Automatic] := Catch[Module[{text},
    text = shortLibraryProof[input, lane, slice, shorten];
    Append[shortReplay[temp, text, input], "Certificate" -> text]
], shortFail]

shortDistinctTraces[traces_] := DeleteDuplicatesBy[SortBy[traces, #["Score"]&],
    {#["Goal"], #["Axioms"], #["Rows"], #["Chain"]}&]

shortFileHints[path_, temp_, trace_, premises_, seconds_] := Module[{
    lanes = {"bare", "weighted", "cone", Automatic}, deadline, remaining,
    slice, trial, found = {}, weights
},
    If[seconds <= 0, Return[{}]];
    weights = ConstantArray[1, Length[lanes]];
    deadline = SessionTime[] + seconds;
    Do[
        remaining = deadline - SessionTime[];
        If[remaining < 0.1, Break[]];
        slice = Min[30., atpScheduleSlice[remaining, weights, i]];
        trial = shortNativeTrial[path, temp, lanes[[i]], slice, True];
        If[ AssociationQ[trial] && (trace === None ||
            shortCompatibleHints[trace, premises, {trial}] =!= {}),
            AppendTo[found, trial];
            If[First[trial["Score"]] <= 1, Break[]]
        ],
        {i, Length[lanes]}
    ];
    shortDistinctTraces[found]
]

shortReproofWindow[trace_, unused_, expanded_:False] := Module[{
    terms, rules, matches, active, relevant, segments, segment, components
},
    If[Length[trace["Chain"]] < 4, Return[None]];
    terms = shortTraceTerms[trace];
    If[Length[terms] < 5, Return[None]];
    rules = shortBridgeRules[unused];
    components = If[AnyTrue[Catenate[Values[unused]], StringQ], None,
        shortComponentIndex[Map[First, Values[unused], {2}]]];
    matches[t_] := matches[t] = ReplaceList[t, rules, 1] =!= {};
    active[t_] := active[t] = AnyTrue[Cases[t, _shortNode, {0, Infinity}], matches];
    relevant[pair_] := Module[{changed = shortChangedChildren[pair]},
        If[components =!= None && components[pair[[1, 1]]] =!= components[pair[[2, 1]]],
            Return[False]];
        If[changed === {} || AnyTrue[pair, matches], Return[AllTrue[pair, active]]];
        AnyTrue[changed, relevant[pair[[All, #]]]&]
    ];
    segments = shortSegments[Length[terms] - 1, 3];
    segment = SelectFirst[segments, relevant[terms[[#]]]&, None];
    If[segment === None && expanded && relevant[trace["Goal"]], Return[trace["Goal"]]];
    If[segment === None, segment = SelectFirst[segments, AllTrue[terms[[#]], active]&, None]];
    If[segment === None, None, terms[[segment]]]
]

shortWindowPremises[unused_, axioms_] := Module[{
    nested, cited, labels, paths, instances, terms, interior, arguments
},
    nested = DeleteDuplicates[Cases[Values[unused], _shortNode, {3, Infinity}]];
    If[Length[nested] < 2, Return[unused]];
    cited = KeyDrop[axioms, Keys[unused]];
    terms = Select[nested, shortVars[#] === {}&];
    instances = shortFileInstances[terms, cited, 12, 129];
    terms = Join[terms, Catenate[Select[Values[cited], shortVars[#] === {}&]],
        Catenate[First /@ instances]];
    interior = shortInterior[terms, shortRules[cited], 12, {}, <||>, <||>, 128];
    labels = Join[Association[Rule @@@ Join[interior, instances]], shortGroundLabels[cited]];
    arguments = DeleteDuplicates[Cases[Values[unused], _shortNode, {3}]];
    paths = If[Length[arguments] >= 2, shortPathBlocks[labels, {arguments}], <||>];
    If[paths === <||> && arguments =!= nested, paths = shortPathBlocks[labels, {nested}]];
    Join[unused, KeyTake[cited, Values[paths]]]
]

shortReproofHints[temp_, trace_, seconds_, premises_, original_] := Module[{
    text, used, unused, found = {}, native = {}, trial, slice, remaining, deadline, window,
    selected
},
    If[seconds <= 0, Return[{{}, {}}]];
    deadline = SessionTime[] + seconds;
    used = AssociationMap[True&, Last /@ trace["Chain"]];
    Do[
        If[KeyExistsQ[used, First[row]], Do[used[parent] = True, {parent, Last[row]}]],
        {row, Reverse[trace["Rows"]]}
    ];
    unused = Join[KeyDrop[trace["Axioms"], Keys[used]], First /@ premises];
    text[axioms_, goal_] := shortInput[StringJoin[MapIndexed[Function[{pair, i},
        "cnf(ax" <> ToString[First[i]] <> ",axiom," <>
            StringRiffle[shortText /@ pair, " = "] <> ").\n"], Values[axioms]],
        "cnf(goal,negated_conjecture," <> StringRiffle[shortText /@ goal, " != "] <> ").\n"]];
    If[unused =!= <||> && seconds >= 0.5,
        slice = Min[30., atpScheduleSlice[seconds, {1, 4}, 1]];
        trial = shortNativeTrial[text[unused, trace["Goal"]], temp, "bare", slice, True];
        If[AssociationQ[trial], found = shortCompatibleHints[trace, premises, {trial}]];
        If[found === {} && deadline - SessionTime[] >= 0.5,
            remaining = deadline - SessionTime[];
            selected = TimeConstrained[shortWindowPremises[unused, trace["Axioms"]],
                remaining/5, unused];
            remaining = deadline - SessionTime[];
            window = If[remaining >= 0.5,
                TimeConstrained[shortReproofWindow[trace, unused, selected =!= unused],
                    remaining/5, None], None
            ];
            remaining = deadline - SessionTime[];
            If[ListQ[window] && remaining >= 0.5,
                slice = Min[30., atpScheduleSlice[remaining, {1, 4}, 1]];
                trial = shortNativeTrial[text[selected, window], temp, "bare", slice, True];
                If[AssociationQ[trial],
                    found = shortCompatibleHints[Append[trace, "Goal" -> window], premises, {trial}]
                ]
            ]
        ]
    ];
    remaining = deadline - SessionTime[];
    If[remaining >= 0.1,
        If[original === None,
            found = Join[found, shortFileHints[text[trace["Axioms"], trace["Goal"]], temp,
                trace, <||>, remaining]],
            native = shortFileHints[original, temp, trace, premises, remaining]
        ]
    ];
    {KeyDrop[#, "Certificate"]& /@ shortDistinctTraces[found], native}
]

(* Pooling can lock an equation to a costlier earlier derivation. *)
shortBestCertificate[rebuilt_, native_] :=
    First[MinimalBy[Prepend[native, rebuilt], #["Score"]&]]

shortCheckedImprovement[temp_, current_, rebuilt_, native_] := Module[{trial, checked, choices},
    choices = Prepend[native, rebuilt];
    While[choices =!= {},
        trial = shortBestCertificate[First[choices], Rest[choices]];
        If[trial["Score"] === current["Score"] ||
            ! OrderedQ[{trial["Score"], current["Score"]}], Break[]];
        checked = Catch[shortReplay[temp, trial["Certificate"]]; True, shortFail];
        If[TrueQ[checked], Return[trial]];
        If[ ! MatchQ[checked, Failure["StrictReplayFailed" | "FindProofFailed", _]],
            Throw[checked, shortFail]
        ];
        choices = DeleteCases[choices, trial]
    ];
    None
]

TShortenProof[File[src_String], File[dst_String], OptionsPattern[]] := Catch[
    Module[{hints = OptionValue["Hints"], limits, paths, output = ExpandFileName[dst], dir, temp,
        text, trace, before, trial, candidate, accepted = 0, problem = None, premises,
        seconds = OptionValue[TimeConstraint], extra = {}},
        limits = OptionValue[{MaxIterations, "SearchDepth", "TermLimit", "StateLimit"}];
        If[ ! MatchQ[hints, {File[_String]...}] || ! AllTrue[limits, IntegerQ[#] && Positive[#]&] ||
            ! (NumberQ[seconds] && TrueQ[seconds >= 0]),
            shortFail["InvalidProofOptions"]
        ];
        paths = ExpandFileName /@ Prepend[First /@ hints, src];
        dir = DirectoryName[First[paths]];
        If[ ! AllTrue[paths, FileType[#] === File&] || FileExistsQ[output] || DirectoryName[output] =!= dir,
            shortFail["InvalidProofFiles"]
        ];
        temp = FileNameJoin[{dir, CreateUUID[]}];
        WithCleanup[
            text = Import[First[paths], "Text"];
            If[shortAnnotatedQ[text],
                trace = shortReplay[First[paths], text],
                problem = text;
                trial = shortNativeTrial[First[paths], temp, "bare", 30];
                If[FailureQ[trial],
                    extra = shortFileHints[First[paths], temp, None, <||>, seconds];
                    If[extra === {}, Throw[trial, shortFail]];
                    trial = First[extra];
                    extra = Rest[extra];
                    seconds = 0
                ];
                text = trial["Certificate"];
                trace = KeyDrop[trial, "Certificate"]
            ];
            before = First[trace["Score"]];
            hints = shortCheck /@ Rest[paths];
            Do[
                premises = If[problem === None, <||>,
                    shortPremises[problem, FileNameTake[First[paths]], trace]];
                If[pass === 1 && extra =!= {},
                    extra = shortCompatibleHints[trace, premises, extra]
                ];
                If[pass === 2 && First[trace["Score"]] > 2,
                    If[problem === None && shortFileBoundQ[trace], Break[]];
                    {hints, extra} = shortReproofHints[temp, trace, seconds, premises,
                        If[problem === None, None, First[paths]]]
                ];
                candidate = shortImprove[trace, Join[hints, extra], Rest[limits], premises];
                trial = shortCheckedImprovement[temp, trace,
                    Append[shortTrace[candidate], "Certificate" -> candidate], extra];
                If[AssociationQ[trial],
                    trace = KeyDrop[trial, "Certificate"];
                    text = trial["Certificate"];
                    accepted++,
                    If[ hints === {} && extra === {} &&
                        ! (pass === 1 && seconds > 0 &&
                            First[trace["Score"]] > 2), Break[]]
                ];
                hints = {};
                extra = {},
                {pass, First[limits]}
            ];
            shortCheckText[temp, text];
            If[ ! StringQ[RenameFile[temp, output]],
                shortFail["ProofWriteFailed"]
            ];
            <|"Before" -> before, "After" -> First[trace["Score"]], "Improvements" -> accepted,
                "Output" -> File[output]|>,
            If[FileExistsQ[temp], DeleteFile[temp]]
        ]
    ],
    shortFail
]

End[];
EndPackage[];
