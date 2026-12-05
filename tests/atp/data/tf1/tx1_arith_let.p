tff(id_type,type,id:!>[A:$tType]:A>A).
tff(identity,axiom,![A:$tType,X:A]:id(A,X)=X).
tff(goal,conjecture,
    $let(choose:($o*$int*$int)>$int,
         choose(P,X,Y):=$ite(P,X,Y),
         choose($less(0,1),id($int,$sum(2,3)),0)=5)).
