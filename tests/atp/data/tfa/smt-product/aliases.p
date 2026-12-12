% Status   : Theorem
% SWW609_2. The mean bound and m >= y imply q >= y, so y*q >= y*y.
tff(x_type,type,x:$int).
tff(y_type,type,y:$int).
tff(m_type,type,m:$int).
tff(q_type,type,q:$int).
tff(t_type,type,t:$int).
tff(u_type,type,u:$int).
tff(alias_t,axiom,t=$sum(q,y)).
tff(alias_u,axiom,$product(y,y)=u).
tff(positive_y,axiom,$less(0,y)).
tff(order_m,axiom,~ $less(m,y)).
tff(mean_bound,axiom,~ $less(t,$product(2,m))).
tff(square_upper,axiom,$less(x,u)).
tff(product_lower,axiom,~ $less(x,$product(y,q))).
tff(impossible,conjecture,$false).
