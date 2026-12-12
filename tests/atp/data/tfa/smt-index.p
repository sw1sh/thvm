% Ground form of SWW676_1 guards 17,3,20,~16,21,90,~87.
tff('Array',type,'Array[Int,Int]':$tType).
tff(select,type,'select:(Array[Int,Int]*Int)>Int':('Array[Int,Int]'*$int)>$int).
tff(array,type,a:'Array[Int,Int]').
tff(index,type,i:$int).
tff(middle,type,m:$int).
tff(upper,type,t:$int).
tff(element,type,e:$int).
tff(left,type,x:$int).
tff(right,type,y:$int).
tff(read_left,axiom,'select:(Array[Int,Int]*Int)>Int'(a,i)=x).
tff(found,axiom,x=e).
tff(read_right,axiom,'select:(Array[Int,Int]*Int)>Int'(a,m)=y).
tff(different,axiom,y!=e).
tff(limit,axiom,t=$sum(m,1)).
tff(below,axiom,$less(i,t)).
tff(above,axiom,~$less(i,m)).
tff(impossible,conjecture,$false).
