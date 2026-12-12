% SZS output start Proof for input
cnf(p43, plain, real_less(real_0,real_product(real_47_93,c)) | ~real_less(real_0,c), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(f0, axiom, (! [X] : (~ (real_less(real_0,X)) | real_less(real_product(real_47_93,c),X))), inference(theory_normalization, [status(thm)], [file('input', threshold)])).
fof(f0_nnf, plain, ! [X] : ((~(real_less(real_0,X)) | real_less(real_product(real_47_93,c),X))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [X] : ((~(real_less(real_0,X)) | real_less(real_product(real_47_93,c),X))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, ~real_less(real_0,X0) | real_less(real_product(real_47_93,c),X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
fof(f2, axiom, ! [X] : ~ real_less(X,X), introduced(theory_axiom, [])).
fof(f2_nnf, plain, ! [X] : (~(real_less(X,X))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ! [X] : (~(real_less(X,X))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c2, plain, ~real_less(X0,X0), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p41, plain, ~real_less(real_0,real_product(real_47_93,c)), inference(resolution, [status(thm)], [c0, c2])).
cnf(p44, plain, ~real_less(real_0,c), inference(resolution, [status(thm)], [p43, p41])).
fof(f1, conjecture, ~ (real_less(real_0,c)), file('input', nonpositive)).
fof(f1_neg, negated_conjecture, ~(~ (real_less(real_0,c))), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, real_less(real_0,c), inference(nnf_transformation, [status(thm)], [f1_neg])).
cnf(c1, plain, real_less(real_0,c), inference(cnf_transformation, [status(esa)], [f1_nnf])).
cnf(p45, plain, $false, inference(resolution, [status(thm)], [p44, c1])).
% SZS output end Proof for input
