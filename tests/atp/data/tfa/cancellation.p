% Common offset of two integer upper bounds, adapted from NUM861_1.
tff(tc,type,c:$int).
tff(tx,type,x:$int).
tff(ty,type,y:$int).
tff(bound,axiom,$less($sum(c,x),$sum(y,c))).
tff(goal,conjecture,$less(x,y)).
