% Status   : Theorem
% SWW609_2. A positive integer times a nonnegative integer cannot be negative.
tff(y_type,type,y:$int).
tff(q_type,type,q:$int).
tff(positive_y,axiom,$less(0,y)).
tff(nonnegative_q,axiom,~ $less(q,0)).
tff(negative_product,axiom,$less($product(y,q),0)).
tff(impossible,conjecture,$false).
