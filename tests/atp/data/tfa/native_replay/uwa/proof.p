% SZS output start Proof for input
tff(p244, axiom, ! [Y:$int] : (1 = power(Y,0)), file('input', zero)).
tff(schema, axiom, ! [U:$int,V:$int] : ($product(V,power(V,U)) = power(V,$sum(U,1)) | $less(U,0)), file('input', successor)).
tff(p310, plain, ! [T:$int,A:$int] : ($product(A,power(A,T)) = power(A,$sum(T,1)) | $less(T,0)), inference(cnf_transformation, [status(thm)], [schema])).
tff(p389, axiom, power(2,f(c)) = c, file('input', value)).
tff(nonunit_leaf, axiom, 1 != c, file('input', nonunit)).
tff(bound_leaf, axiom, (0 = f(c) | ~ $less($sum(f(c),$uminus(1)),0)), file('input', bound)).
tff(goal_leaf, conjecture, $product(2,power(2,$sum(f(c),$uminus(1)))) = c, file('input', goal)).
tff(negative, negated_conjecture, $product(2,power(2,$sum(f(c),$uminus(1)))) != c, inference(negated_conjecture, [status(cth)], [goal_leaf])).
tff(p1736, plain, (1 = c | 0 != f(c)), inference(constrained_superposition, [status(thm)], [p244,p389])).
tff(p1737, plain, ! [X:$int] : ($less(X,0) | c = $product(2,power(2,X)) | f(c) != $sum(X,1)), inference(constrained_superposition, [status(thm)], [p310,p389])).
tff(p1765, plain, ($less($sum(f(c),$uminus(1)),0) | $product(2,power(2,$sum(f(c),$uminus(1)))) = c), inference(gaussian_variable_elimination, [status(thm)], [p1737,theory(arithmetic)])).
tff(p1878, plain, 0 != f(c), inference(resolution, [status(thm)], [p1736,nonunit_leaf])).
tff(bound_unit, plain, ~ $less($sum(f(c),$uminus(1)),0), inference(resolution, [status(thm)], [p1878,bound_leaf])).
tff(unit, plain, $product(2,power(2,$sum(f(c),$uminus(1)))) = c, inference(resolution, [status(thm)], [p1765,bound_unit])).
tff(close, plain, $false, inference(resolution, [status(thm)], [unit,negative])).
% SZS output end Proof for input
