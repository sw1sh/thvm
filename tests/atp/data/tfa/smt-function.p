% SWW633_2 even branch with the two powers named separately.
tff(base_type,type,base:$int).
tff(n_type,type,n:$int).
tff(q_type,type,q:$int).
tff(r_type,type,r:$int).
tff(a_type,type,a:$int).
tff(b_type,type,b:$int).
tff(power_type,type,power:($int*$int)>$int).
tff(div_mod,axiom,n=$sum($product(2,q),r)).
tff(even,axiom,r=0).
tff(exponent,axiom,power(base,n)=a).
tff(double,axiom,b=power(base,$sum(q,q))).
tff(different,axiom,b!=a).
tff(impossible,conjecture,$false).
