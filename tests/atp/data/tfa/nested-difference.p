tff(a_t,type,a:$int).
tff(b_t,type,b:$int).
tff(k_t,type,k:$int).
tff(marked_t,type,marked:$int>$o).
tff(binding,axiom,$difference(b,a)=k).
tff(seed,axiom,marked($difference(a,$difference(b,a)))).
tff(goal,conjecture,marked($difference(a,k))).
