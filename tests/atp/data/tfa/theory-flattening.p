tff(a_type,type,a:$int).
tff(b_type,type,b:$int).
tff(p0_type,type,p0:$int>$o).
tff(p1_type,type,p1:$int>$o).
tff(p2_type,type,p2:$int>$o).
tff(p3_type,type,p3:$int>$o).
tff(p4_type,type,p4:$int>$o).
tff(p5_type,type,p5:$int>$o).
tff(r0,axiom,! [X:$int] : (~p0(X) | p1(X) | $less(X,0))).
tff(r1,axiom,! [X:$int] : (~p1(X) | p2(X) | $less(X,0))).
tff(r2,axiom,! [X:$int] : (~p2(X) | p3(X) | $less(X,0))).
tff(r3,axiom,! [X:$int] : (~p3(X) | p4(X) | $less(X,0))).
tff(r4,axiom,! [X:$int] : (~p4(X) | p5(X) | $less(X,0))).
tff(bound,axiom,$less(a,b)).
tff(base,axiom,~$less(a,b) | p0(1)).
tff(goal,conjecture,p5(1)).
