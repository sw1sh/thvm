% SZS output start Proof for input
fof(f0, axiom, ! [X,U] : (~int_less(int_sum(count(U),int_m1),int_0) | ~mem(X,U)), file('input', bound)).
fof(f0_nnf, plain, ! [X,U] : (~int_less(int_sum(count(U),int_m1),int_0) | ~mem(X,U)), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [X,U] : (~int_less(int_sum(count(U),int_m1),int_0) | ~mem(X,U)), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, ~int_less(int_sum(count(X0),int_m1),int_0) | ~mem(X1,X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(d, plain, ~int_less(count(X0),int_1) | ~mem(X1,X0), inference(cancellation, [status(thm)], [c0, theory(arithmetic)])).
fof(f1, axiom, mem(int_1,c), file('input', here)).
fof(f1_nnf, plain, mem(int_1,c), inference(nnf_transformation, [status(thm)], [f1])).
cnf(c1, plain, mem(int_1,c), inference(cnf_transformation, [status(esa)], [f1_nnf])).
cnf(r1, plain, ~int_less(count(c),int_1), inference(resolution, [status(thm)], [d, c1])).
fof(f2, conjecture, ~int_less(count(c),int_1), file('input', goal)).
fof(f2_neg, negated_conjecture, ~(~int_less(count(c),int_1)), inference(negated_conjecture, [status(cth)], [f2])).
fof(f2_nnf, plain, int_less(count(c),int_1), inference(nnf_transformation, [status(thm)], [f2_neg])).
cnf(c2, plain, int_less(count(c),int_1), inference(cnf_transformation, [status(esa)], [f2_nnf])).
cnf(done, plain, $false, inference(resolution, [status(thm)], [r1, c2])).
% SZS output end Proof for input
