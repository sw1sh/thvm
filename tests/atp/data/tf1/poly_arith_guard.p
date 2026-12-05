tff(unit_type,type,unit:$tType).
tff(id_type,type,id:!>[A:$tType]:A>A).
tff(singleton,axiom,![X:unit,Y:unit]:X=Y).
tff(zero,axiom,id($int,0)=0).
tff(goal,conjecture,![A:$tType,X:A,Y:A]:X=Y).
