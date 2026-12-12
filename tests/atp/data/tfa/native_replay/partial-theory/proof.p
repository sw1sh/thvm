tff(f1, axiom, g0 = 1, file('input', formula_2)).
tff(f1_nnf, plain, g0 = 1, inference(nnf_transformation, [status(thm)], [f1])).
tff(c1, plain, g0 = 1, inference(cnf_transformation, [status(esa)], [f1_nnf])).
tff(f6, axiom, (! [X:$int,Y:$int,Z:$int] : ((~ ($less(0,X)) => v0(X,Y,Z) = Z) & (~ (~ ($less(0,X))) => v0(X,Y,Z) = g0))), file('input', formula_7)).
tff(c8, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | v0(X0,X1,X2) = g0)), inference(cnf_transformation, [status(thm)], [f6])).
tff(p99, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | v0(X0,X1,X2) = 1)), inference(demodulation, [status(thm)], [c1, c8])).
tff(f0, axiom, (! [X:$int,Y:$int] : f0(X,Y) = $sum($product(2,$product(X,X)),$sum($product(X,$product(X,X)),$sum($product(X,$product(X,Y)),$product(2,$product(X,Y)))))), inference(theory_normalization, [status(thm)], [file('input', formula_1)])).
tff(c0, plain, (! [X0:$int,X1:$int] : f0(X0,X1) = $sum($product(2,$product(X0,X0)),$sum($product(X0,$product(X0,X0)),$sum($product(X0,$product(X0,X1)),$product(2,$product(X0,X1)))))), inference(cnf_transformation, [status(thm)], [f0])).
tff(f5, axiom, (! [X:$int,Y:$int,Z:$int] : ((~ ($less(0,X)) => u0(X,Y,Z) = Y) & (~ (~ ($less(0,X))) => u0(X,Y,Z) = f0(u0($sum(X,-1),Y,Z),v0($sum(X,-1),Y,Z))))), file('input', formula_6)).
tff(c6, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | u0(X0,X1,X2) = f0(u0($sum(X0,-1),X1,X2),v0($sum(X0,-1),X1,X2)))), inference(cnf_transformation, [status(thm)], [f5])).
tff(p86, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | u0(X0,X1,X2) = $sum($product(2,$product(u0($sum(X0,-1),X1,X2),u0($sum(X0,-1),X1,X2))),$sum($product(u0($sum(X0,-1),X1,X2),$product(u0($sum(X0,-1),X1,X2),u0($sum(X0,-1),X1,X2))),$sum($product(u0($sum(X0,-1),X1,X2),$product(u0($sum(X0,-1),X1,X2),v0($sum(X0,-1),X1,X2))),$product(2,$product(u0($sum(X0,-1),X1,X2),v0($sum(X0,-1),X1,X2)))))))), inference(demodulation, [status(thm)], [c0, c6])).
tff(p100, plain, (! [X0:$int,X1:$int] : v0(1,X0,X1) = 1), inference(theory_instantiation, [status(thm)], [p99, theory(arithmetic)])).
tff(c7, plain, (! [X0:$int,X1:$int,X2:$int] : ($less(0,X0) | v0(X0,X1,X2) = X2)), inference(cnf_transformation, [status(thm)], [f6])).
tff(p98, plain, (! [X0:$int,X1:$int] : v0(0,X0,X1) = X1), inference(theory_instantiation, [status(thm)], [c7, theory(arithmetic)])).
tff(c5, plain, (! [X0:$int,X1:$int,X2:$int] : ($less(0,X0) | u0(X0,X1,X2) = X1)), inference(cnf_transformation, [status(thm)], [f5])).
tff(p97, plain, (! [X0:$int,X1:$int] : u0(0,X0,X1) = X0), inference(theory_instantiation, [status(thm)], [c5, theory(arithmetic)])).
tff(p1514, plain, (! [X0:$int,X1:$int] : u0(1,X0,X1) = $sum($product(2,$product(u0($sum(1,-1),X0,X1),u0($sum(1,-1),X0,X1))),$sum($product(u0($sum(1,-1),X0,X1),$product(u0($sum(1,-1),X0,X1),u0($sum(1,-1),X0,X1))),$sum($product(u0($sum(1,-1),X0,X1),$product(u0($sum(1,-1),X0,X1),v0($sum(1,-1),X0,X1))),$product(2,$product(u0($sum(1,-1),X0,X1),v0($sum(1,-1),X0,X1))))))), inference(theory_instantiation, [status(thm)], [p86, theory(arithmetic)])).
tff(f12, axiom, (! [X:$int,Y:$int] : ((~ ($less(0,X)) => u1(X,Y) = Y) & (~ (~ ($less(0,X))) => u1(X,Y) = f1(u1($sum(X,-1),Y))))), file('input', formula_13)).
tff(c14, plain, (! [X0:$int,X1:$int] : ($less(0,X0) | u1(X0,X1) = X1)), inference(cnf_transformation, [status(thm)], [f12])).
tff(p96, plain, (! [X0:$int] : u1(0,X0) = X0), inference(theory_instantiation, [status(thm)], [c14, theory(arithmetic)])).
tff(f9, axiom, (! [X:$int] : f1(X) = $sum($product($product(X,X),X),$uminus(X))), file('input', formula_10)).
tff(c11, plain, (! [X0:$int] : f1(X0) = $sum($product($product(X0,X0),X0),$uminus(X0))), inference(cnf_transformation, [status(thm)], [f9])).
tff(c15, plain, (! [X0:$int,X1:$int] : (~ ($less(0,X0)) | u1(X0,X1) = f1(u1($sum(X0,-1),X1)))), inference(cnf_transformation, [status(thm)], [f12])).
tff(p89, plain, (! [X0:$int,X1:$int] : (~ ($less(0,X0)) | u1(X0,X1) = $sum($product($product(u1($sum(X0,-1),X1),u1($sum(X0,-1),X1)),u1($sum(X0,-1),X1)),$uminus(u1($sum(X0,-1),X1))))), inference(demodulation, [status(thm)], [c11, c15])).
tff(p109, plain, (! [X0:$int] : u1(1,X0) = $sum($product($product(u1($sum(1,-1),X0),u1($sum(1,-1),X0)),u1($sum(1,-1),X0)),$uminus(u1($sum(1,-1),X0)))), inference(theory_instantiation, [status(thm)], [p89, theory(arithmetic)])).
tff(unit, plain, v0(1,2,3) = 1, inference(instantiation, [status(thm), bind(X0,2), bind(X1,3)], [p100])).
tff(target, conjecture, v0(1,2,3) = 1, file('input', goal)).
tff(negative, negated_conjecture, v0(1,2,3) != 1, inference(negated_conjecture, [status(cth)], [target])).
tff(close, plain, $false, inference(resolution, [status(thm)], [unit, negative])).
