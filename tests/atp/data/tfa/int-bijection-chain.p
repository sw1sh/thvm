% The two inverse pairs connect crate to the integers via box.
tff(crate_t,type,crate:$tType).
tff(box_t,type,box:$tType).
tff(label_t,type,label:$tType).
tff(c_t,type,c:label>crate).
tff(d_t,type,d:label).
tff(wrap_t,type,wrap:box>crate).
tff(unwrap_t,type,unwrap:crate>box).
tff(pack_t,type,pack:$int>box).
tff(unpack_t,type,unpack:box>$int).
tff(marked_t,type,marked:crate>$o).
tff(label,axiom,! [X:label] : X = d).
tff(outer_left,axiom,! [B:box] : unwrap(wrap(B)) = B).
tff(outer_right,axiom,! [C:crate] : wrap(unwrap(C)) = C).
tff(left,axiom,! [I:$int] : unpack(pack(I)) = I).
tff(right,axiom,! [X:box] : pack(unpack(X)) = X).
tff(negative,axiom,$less(unpack(unwrap(c(d))),0)).
tff(rule,axiom,! [B:box] : ($less(unpack(B),0) => marked(wrap(B)))).
tff(goal,conjecture,marked(c(d))).
