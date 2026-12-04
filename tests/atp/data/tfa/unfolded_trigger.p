tff(mod_type,type,m: ($int * $int) > $int).
tff(divisible_type,type,d: ($int * $int) > $o).
tff(even_type,type,e: $int > $o).
tff(divisible,axiom, ! [X:$int,Y:$int] : (d(X,Y) <=> m(X,Y) = 0)).
tff(even,axiom, ! [X:$int] : (e(X) <=> d(X,2))).
tff(closure,axiom, ! [N:$int,A:$int,B:$int] :
    (($lesseq(0,N) & d(A,$sum(N,1)) & d(B,$sum(N,1))) =>
      d($sum(A,B),$sum(N,1)))).
tff(goal,conjecture, ! [X:$int,Y:$int] : ((e(X) & e(Y)) => e($sum(X,Y)))).
