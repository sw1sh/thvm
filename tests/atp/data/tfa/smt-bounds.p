tff(c_type,type,c:$int).
tff(d_type,type,div1:($int*$int)>$int).
tff(f_type,type,f:$int>$int).
tff(power_type,type,power:($int*$int)>$int).
tff(mark_type,type,mark:$int>$o).
tff(zero,axiom, ! [X:$int] : (1 = power(X,0))).
tff(successor,axiom, ! [N:$int,B:$int] : ($product(B,power(B,N)) = power(B,$sum(N,1)) | $less(N,0))).
tff(value,axiom,power(2,f(c)) = c).
tff(nonunit,axiom,$less(1,c)).
tff(nat,axiom,~ $less(f(c),0)).
tff(upper,axiom, ! [X:$int] : ($less(X,0) | ~ $less(X,$product(2,div1(X,2))))).
tff(lower,axiom, ! [X:$int] : ($less(X,0) | ~ $less($sum($product(2,div1(X,2)),1),X))).
tff(marked,axiom,mark(c)).
tff(goal,conjecture,mark($product(2,div1(c,2)))).
