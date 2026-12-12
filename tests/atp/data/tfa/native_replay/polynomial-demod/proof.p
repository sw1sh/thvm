tff(f1, axiom, (f(a,b,c) = $sum(b,c) | q(a)), file('input', choose)).
tff(c1, plain, (f(a,b,c) = $sum(b,c) | q(a)), inference(cnf_transformation, [status(thm)], [f1])).
tff(f2, axiom, ~ (q(a)), file('input', block)).
tff(c2, plain, ~ (q(a)), inference(cnf_transformation, [status(thm)], [f2])).
tff(p7, plain, f(a,b,c) = $sum(b,c), inference(resolution, [status(thm)], [c1, c2])).
tff(f0, axiom, p($product(2,f(a,b,c))), file('input', seed)).
tff(f0_nnf, plain, p($product(2,f(a,b,c))), inference(nnf_transformation, [status(thm)], [f0])).
tff(c0, plain, p($product(2,f(a,b,c))), inference(cnf_transformation, [status(esa)], [f0_nnf])).
tff(p8, plain, p($product(2,$sum(b,c))), inference(demodulation, [status(thm)], [p7, c0])).
tff(p9, plain, p($sum($product(2,b),$product(2,c))), inference(polynomial_evaluation, [status(thm)], [p8, theory(arithmetic)])).
tff(f3, axiom, ~ (p($sum($product(2,b),$product(2,c)))), file('input', expanded)).
tff(c3, plain, ~ (p($sum($product(2,b),$product(2,c)))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p10, plain, $false, inference(resolution, [status(thm)], [p9, c3])).
