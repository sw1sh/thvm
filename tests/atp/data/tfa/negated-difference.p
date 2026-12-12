tff(a_t,type,a:$int).
tff(b_t,type,b:$int).
tff(marked_t,type,marked:$int>$o).
tff(distribute,axiom,! [X:$int,Y:$int] : $uminus($sum(X,Y))=$sum($uminus(X),$uminus(Y))).
tff(inverse,axiom,! [X:$int] : $uminus($uminus(X))=X).
tff(seed,axiom,marked($uminus($difference(a,b)))).
tff(goal,conjecture,marked($sum($uminus(a),b))).
