tff(p0_type,type,p0:$int>$o).
tff(p1_type,type,p1:$int>$o).
tff(p2_type,type,p2:$int>$o).
tff(p3_type,type,p3:$int>$o).
tff(r0,axiom,! [X:$int] : (p0(X) | $less(X,0) | ~ $less(X,300))).
tff(r1,axiom,! [X:$int] : (~p0(X) | p1(X))).
tff(r2,axiom,! [X:$int] : (~p1(X) | p2(X))).
tff(r3,axiom,! [X:$int] : (~p2(X) | p3(X))).
tff(goal,conjecture,p3(1)).
