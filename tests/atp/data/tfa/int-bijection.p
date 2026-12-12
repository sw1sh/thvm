% A box represents an integer. The label domain can be finite.
tff(box_t,type,box:$tType).
tff(label_t,type,label:$tType).
tff(c_t,type,c:label>box).
tff(d_t,type,d:label).
tff(pack_t,type,pack:$int>box).
tff(unpack_t,type,unpack:box>$int).
tff(marked_t,type,marked:box>$o).
tff(label,axiom,! [X:label] : X = d).
tff(left,axiom,! [I:$int] : unpack(pack(I)) = I).
tff(right,axiom,! [X:box] : pack(unpack(X)) = X).
tff(negative,axiom,$less(unpack(c(d)),0)).
tff(rule,axiom,! [I:$int] : ($less(I,0) => marked(pack(I)))).
tff(goal,conjecture,marked(c(d))).
