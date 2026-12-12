% Distinct reads in a complete table force range and injectivity.
tff(box_type,type,box:$tType).
tff(index_type,type,idx:$int>box).
tff(read_type,type,get:box>$int).
tff(first,axiom,get(idx(0))=2).
tff(second,axiom,0=get(idx(1))).
tff(third,axiom,get(idx(2))=1).
tff(goal,conjecture,! [I:$int,J:$int] :
  ((~$less(I,0) & $less(I,3) & ~$less(J,0) & $less(J,3)) =>
   (~$less(get(idx(I)),0) & $less(get(idx(I)),3) &
    (get(idx(I))=get(idx(J)) => I=J)))).
