tff(f1, axiom, (! [X:$int] : (~ (p(X)) | r)), file('input', connect)).
tff(c1, plain, (! [X0:$int] : (~ (p(X0)) | r)), inference(cnf_transformation, [status(thm)], [f1])).
tff(f0, axiom, (! [X:$int] : (~ ($less(73,X)) | (~ ($less(X,75)) | p(X)))), file('input', interval)).
tff(c0, plain, (! [X0:$int] : (~ ($less(73,X0)) | (~ ($less(X0,75)) | p(X0)))), inference(cnf_transformation, [status(thm)], [f0])).
tff(p44, plain, p(74), inference(theory_instantiation, [status(thm)], [c0, theory(arithmetic)])).
tff(p46, plain, r, inference(resolution, [status(thm)], [c1, p44])).
tff(f2, conjecture, r, file('input', goal)).
tff(f2_neg, negated_conjecture, ~ (r), inference(negated_conjecture, [status(cth)], [f2])).
tff(f2_nnf, plain, ~ (r), inference(nnf_transformation, [status(thm)], [f2_neg])).
tff(f2_sk, plain, ~ (r), inference(skolemisation, [status(esa)], [f2_nnf])).
tff(c2, plain, ~ (r), inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(p47, plain, $false, inference(resolution, [status(thm)], [p46, c2])).
