% Quantified index and reversed successor equation from SWW676_1.
tff('Array',type,'Array[Int,Int]':$tType).
tff(select,type,'select:(Array[Int,Int]*Int)>Int':('Array[Int,Int]'*$int)>$int).
tff(array,type,a:'Array[Int,Int]').
tff(middle,type,m:$int).
tff(upper,type,t:$int).
tff(element,type,e:$int).
tff(left,type,x:$int).
tff(right,type,y:$int).
tff(found,axiom,x=e).
tff(read_right,axiom,'select:(Array[Int,Int]*Int)>Int'(a,m)=y).
tff(different,axiom,y!=e).
tff(limit,axiom,$sum(m,1)=t).
tff(impossible,conjecture, ! [I:$int] :
  ((~$less(I,m) & $less(I,t)) => 'select:(Array[Int,Int]*Int)>Int'(a,I) != x)).
