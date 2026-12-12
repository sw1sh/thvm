% Ground form of the SWW597_2 Dutch flag index conflict.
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
tff(k_type,type,k:$int).
tff(at_i,axiom,tb2t2(get(a,t2tb(i)))=white).
tff(at_k,axiom,white!=tb2t2(get(a,t2tb(k)))).
tff(next,axiom,j=$sum(i,1)).
tff(upper,axiom,$less(k,j)).
tff(lower,axiom,~$less(k,i)).
tff(impossible,conjecture,$false).
