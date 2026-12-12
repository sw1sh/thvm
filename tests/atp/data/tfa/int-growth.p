% Iterating next gives distinct integer ranks. The label domain can be finite.
tff(box_t,type,box:$tType).
tff(label_t,type,label:$tType).
tff(c_t,type,c:label>box).
tff(d_t,type,d:label).
tff(pack_t,type,pack:$int>box).
tff(unpack_t,type,unpack:box>$int).
tff(marked_t,type,marked:box>$o).
tff(label,axiom,! [X:label] : X = d).
tff(next_t,type,next:box>box).
tff(rank_t,type,rank:(label*box)>$int).
tff(growth,axiom,! [L:label] : ! [X:box] : rank(L,next(X)) = $sum(1,rank(L,X))).
tff(right,axiom,! [X:box] : pack(unpack(X)) = X).
tff(negative,axiom,$less(unpack(c(d)),0)).
tff(rule,axiom,! [I:$int] : ($less(I,0) => marked(pack(I)))).
tff(goal,conjecture,marked(c(d))).
