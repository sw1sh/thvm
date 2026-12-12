% The fresh upper endpoint occurs in a successor equation and a predicate.
tff(array_type,type,array:$tType).
tff(box_type,type,box:$tType).
tff(color_type,type,color:$tType).
tff(a_type,type,a:array).
tff(white_type,type,white:color).
tff(box_index_type,type,t2tb:$int>box).
tff(read_type,type,get:(array*box)>box).
tff(unbox_type,type,tb2t2:box>color).
tff(i_type,type,i:$int).
tff(valid_type,type,valid:$int>$o).
tff(at_i,axiom,tb2t2(get(a,t2tb(i)))=white).
tff(witness,axiom,! [J:$int] : (valid(J) | ? [K:$int] :
  (white!=tb2t2(get(a,t2tb(K))) & $less(K,J) & ~$less(K,i)))).
tff(goal,conjecture,! [T:$int] : (T=$sum(i,1) => valid(T))).
