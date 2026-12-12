tff(f0, axiom, (! [X:$int,Y:$int] : f0(X,Y) = $sum($product(2,$product(X,X)),$sum($product(X,$product(X,X)),$sum($product(X,$product(X,Y)),$product(2,$product(X,Y)))))), inference(theory_normalization, [status(thm)], [file('input', formula_1)])).
tff(f5, axiom, (! [X:$int,Y:$int,Z:$int] : ((~ ($less(0,X)) => u0(X,Y,Z) = Y) & (~ (~ ($less(0,X))) => u0(X,Y,Z) = f0(u0($sum(X,-1),Y,Z),v0($sum(X,-1),Y,Z))))), file('input', formula_6)).
tff(f12, axiom, (! [X:$int,Y:$int] : ((~ ($less(0,X)) => u1(X,Y) = Y) & (~ (~ ($less(0,X))) => u1(X,Y) = f1(u1($sum(X,-1),Y))))), file('input', formula_13)).
tff(f9, axiom, (! [X:$int] : f1(X) = $sum($product($product(X,X),X),$uminus(X))), file('input', formula_10)).
tff(f11, axiom, (! [X:$int] : h1(X) = $sum($product(3,X),4)), inference(theory_normalization, [status(thm)], [file('input', formula_12)])).
