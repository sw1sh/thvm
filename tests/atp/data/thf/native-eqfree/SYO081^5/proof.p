% SZS output start Proof for input
fof(f0, conjecture, ((! [X] : cR(X,cA)) => (? [Y] : cR(cB,Y))), file('input', cTHM137)).
fof(f0_neg, negated_conjecture, ~(((! [X] : cR(X,cA)) => (? [Y] : cR(cB,Y)))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, (! [X] : (cR(X,cA)) & ! [Y] : (~(cR(cB,Y)))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [X,Y] : ((cR(X,cA) & ~(cR(cB,Y)))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c1, plain, ~cR(cB,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c0, plain, cR(X0,cA), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p2, plain, $false, inference(resolution, [status(thm)], [c1, c0])).
% SZS output end Proof for input
