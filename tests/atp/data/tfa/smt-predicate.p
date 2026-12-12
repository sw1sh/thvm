tff(c_type,type,c:$int).
tff(d_type,type,d:$int).
tff(p_type,type,p:$int).
tff(mark_type,type,mark:$int>$o).
tff(even,axiom,c = $product(2,p)).
tff(upper,axiom,~ $less(c,$product(2,d))).
tff(lower,axiom,~ $less($product(2,d),$sum(c,-1))).
tff(marked,axiom,mark(c)).
tff(goal,conjecture,mark($product(2,d))).
