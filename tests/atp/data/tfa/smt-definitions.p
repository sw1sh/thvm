% Nested ground definitions and quantified array index from SWW676_1.
tff('Array',type,'Array[Int,Int]':$tType).
tff(select,type,'select:(Array[Int,Int]*Int)>Int':('Array[Int,Int]'*$int)>$int).
tff(base,type,b:$int).
tff(mid,type,mid:$int>$int).
tff(element,type,e:$int).
tff(left,type,x:$int).
tff(right,type,y:$int).
tff(found,axiom,x=e).
tff(different,axiom,y!=e).
tff(impossible,conjecture, ! [A:'Array[Int,Int]',I:$int] :
  (('select:(Array[Int,Int]*Int)>Int'(A,mid(b))=y & ~$less(I,mid(b)) & $less(I,$sum(mid(b),1))) => 'select:(Array[Int,Int]*Int)>Int'(A,I) != x)).
