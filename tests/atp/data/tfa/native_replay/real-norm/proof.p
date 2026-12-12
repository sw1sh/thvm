% SZS output start Proof for input
fof(f0, axiom, ! [X,Y] : (real_less(X,Y) | p(X,Y)), file('input', bound)).
fof(f0_nnf, plain, ! [X,Y] : (real_less(X,Y) | p(X,Y)), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [X,Y] : (real_less(X,Y) | p(X,Y)), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, real_less(X0,X1) | p(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(n0, plain, real_less(real_0,real_sum(X0,real_neg(X1))) | p(X1,X0), inference(inequality_normalization, [status(thm)], [c0, theory(arithmetic)])).
fof(f1, axiom, ~p(c,d), file('input', side)).
fof(f1_nnf, plain, ~p(c,d), inference(nnf_transformation, [status(thm)], [f1])).
cnf(c1, plain, ~p(c,d), inference(cnf_transformation, [status(esa)], [f1_nnf])).
cnf(r1, plain, real_less(real_0,real_sum(d,real_neg(c))), inference(resolution, [status(thm)], [n0, c1])).
fof(f2, conjecture, real_less(c,d), file('input', goal)).
fof(f2_neg, negated_conjecture, ~real_less(c,d), inference(negated_conjecture, [status(cth)], [f2])).
fof(f2_nnf, plain, ~real_less(c,d), inference(nnf_transformation, [status(thm)], [f2_neg])).
cnf(c2, plain, ~real_less(c,d), inference(cnf_transformation, [status(esa)], [f2_nnf])).
cnf(n2, plain, ~real_less(real_0,real_sum(d,real_neg(c))), inference(inequality_normalization, [status(thm)], [c2, theory(arithmetic)])).
cnf(done, plain, $false, inference(resolution, [status(thm)], [r1, n2])).
% SZS output end Proof for input
