% SZS output start Proof for input
tff(f2, axiom, 1 != k, file('input', nonunit)).
tff(c2, plain, 1 != k, inference(cnf_transformation, [status(thm)], [f2])).
tff(f3, axiom, f(k) = 0, file('input', exponent)).
tff(f3_nnf, plain, f(k) = 0, inference(nnf_transformation, [status(thm)], [f3])).
tff(c3, plain, f(k) = 0, inference(cnf_transformation, [status(esa)], [f3_nnf])).
tff(f1, axiom, power(2,f(k)) = k, file('input', instance)).
tff(f1_nnf, plain, power(2,f(k)) = k, inference(nnf_transformation, [status(thm)], [f1])).
tff(c1, plain, power(2,f(k)) = k, inference(cnf_transformation, [status(esa)], [f1_nnf])).
tff(p8, plain, power(2,0) = k, inference(superposition, [status(thm)], [c3, c1])).
tff(f0, axiom, (! [X:$int] : 1 = power(X,0)), file('input', zero)).
tff(c0, plain, (! [X0:$int] : 1 = power(X0,0)), inference(cnf_transformation, [status(thm)], [f0])).
tff(p9, plain, 1 = k, inference(superposition, [status(thm)], [p8, c0])).
tff(p10, plain, $false, inference(resolution, [status(thm)], [c2, p9])).
% SZS output end Proof for input
