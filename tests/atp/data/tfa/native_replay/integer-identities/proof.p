tff(f21, axiom, (! [X:$int,Y:$int,Z:$int] : $sum($sum(X,Y),Z) = $sum(X,$sum(Y,Z))), introduced(theory_axiom, [])).
tff(c25, plain, (! [X0:$int,X1:$int,X2:$int] : $sum($sum(X0,X1),X2) = $sum(X0,$sum(X1,X2))), inference(cnf_transformation, [status(thm)], [f21])).
tff(f33, axiom, (! [X:$int,Y:$int,Z:$int] : $product(X,$sum(Y,Z)) = $sum($product(X,Y),$product(X,Z))), introduced(theory_axiom, [])).
tff(c37, plain, (! [X0:$int,X1:$int,X2:$int] : $product(X0,$sum(X1,X2)) = $sum($product(X0,X1),$product(X0,X2))), inference(cnf_transformation, [status(thm)], [f33])).
tff(f31, axiom, (! [X:$int] : $product(X,1) = X), introduced(theory_axiom, [])).
tff(c35, plain, (! [X0:$int] : $product(X0,1) = X0), inference(cnf_transformation, [status(thm)], [f31])).
tff(f68, axiom, $sum(-1,2) = 1, introduced(theory_axiom, [])).
tff(f68_nnf, plain, $sum(-1,2) = 1, inference(nnf_transformation, [status(thm)], [f68])).
tff(c72, plain, $sum(-1,2) = 1, inference(cnf_transformation, [status(esa)], [f68_nnf])).
tff(target, conjecture, $sum(-1,2) = 1, file('input', goal)).
tff(negative, negated_conjecture, $sum(-1,2) != 1, inference(negated_conjecture, [status(cth)], [target])).
tff(close, plain, $false, inference(resolution, [status(thm)], [c72, negative])).
