% Grounding the quantified interval produces an integer Skolem function.
tff(array_type,type,array:$tType).
tff(box_type,type,box:$tType).
tff(color_type,type,color:$tType).
tff(a_type,type,a:array).
tff(white_type,type,white:color).
tff(box_index_type,type,t2tb:$int>box).
tff(read_type,type,get:(array*box)>box).
tff(unbox_type,type,tb2t2:box>color).
tff(i_type,type,i:$int).
tff(j_type,type,j:$int).
tff(mark_type,type,mark:array>$o).
tff(trigger,axiom,mark(a)).
tff(at_i,axiom,tb2t2(get(a,t2tb(i)))=white).
tff(next,axiom,j=$sum(i,1)).
tff(witness,axiom,! [A:array] : (mark(A) => ? [K:$int] :
  (white!=tb2t2(get(A,t2tb(K))) & $less(K,j) & ~$less(K,i)))).
tff(impossible,conjecture,$false).
