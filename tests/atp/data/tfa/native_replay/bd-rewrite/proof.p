tff(f1, axiom, (f(a) = 2 | q(a)), file('input', rule)).
tff(c1, plain, (f(a) = 2 | q(a)), inference(cnf_transformation, [status(thm)], [f1])).
tff(f2, axiom, ~ (q(a)), file('input', block)).
tff(c2, plain, ~ (q(a)), inference(cnf_transformation, [status(thm)], [f2])).
tff(p111, plain, f(a) = 2, inference(resolution, [status(thm)], [c1, c2])).
tff(f0, axiom, p($sum(f(a),5)), file('input', seed)).
tff(f0_nnf, plain, p($sum(f(a),5)), inference(nnf_transformation, [status(thm)], [f0])).
tff(c0, plain, p($sum(f(a),5)), inference(cnf_transformation, [status(esa)], [f0_nnf])).
tff(p112, plain, p($sum(2,5)), inference(demodulation, [status(thm)], [p111, c0])).
tff(p113, plain, p(7), inference(evaluation, [status(thm)], [p112, theory(arithmetic)])).
tff(f3, conjecture, p(7), file('input', goal)).
tff(f3_neg, negated_conjecture, ~ (p(7)), inference(negated_conjecture, [status(cth)], [f3])).
tff(f3_nnf, plain, ~ (p(7)), inference(nnf_transformation, [status(thm)], [f3_neg])).
tff(f3_sk, plain, ~ (p(7)), inference(skolemisation, [status(esa)], [f3_nnf])).
tff(c3, plain, ~ (p(7)), inference(cnf_transformation, [status(esa)], [f3_sk])).
tff(p114, plain, $false, inference(resolution, [status(thm)], [p113, c3])).
