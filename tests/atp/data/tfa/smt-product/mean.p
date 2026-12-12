% Status   : Theorem
% SWW609_2. The mean bound and m >= y imply q >= y, so y*q >= y*y.
tff(x_type,type,x:$int).
tff(y_type,type,y:$int).
tff(m_type,type,m:$int).
tff(q_type,type,q:$int).
tff(positive_y,axiom,$less(0,y)).
tff(order_m,axiom,~ $less(m,y)).
tff(mean_bound,axiom,~ $less($sum(q,y),$product(2,m))).
tff(square_upper,axiom,$less(x,$product(y,y))).
tff(product_lower,axiom,~ $less(x,$product(y,q))).
tff(impossible,conjecture,$false).
