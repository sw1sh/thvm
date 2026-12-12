tff(c_type,type,c:$int).
tff(d_type,type,d:$int).
tff(f_type,type,f:$int>$int).
tff(power_type,type,power:($int*$int)>$int).
tff(mark_type,type,mark:$int>$o).
tff(zero,axiom, ! [X:$int] : (1 = power(X,0))).
tff(successor,axiom, ! [N:$int,B:$int] : ($product(B,power(B,N)) = power(B,$sum(N,1)) | $less(N,0))).
tff(value,axiom,power(2,f(c)) = c).
tff(nonunit,axiom,$less(1,c)).
tff(nat,axiom,~ $less(f(c),0)).
tff(upper,axiom,~ $less(c,$product(2,d))).
tff(lower,axiom,~ $less($product(2,d),$sum(c,-1))).
tff(marked,axiom,mark(c)).
tff(goal,conjecture,mark($product(2,d))).
