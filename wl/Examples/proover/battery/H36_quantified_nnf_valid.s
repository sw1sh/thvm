% Proof    : Problems/NNF000+1.p
fof(a, axiom, ((! [X] : p(X)) <=> q), file('Problems/NNF000+1.p', a)).
fof(b, axiom, ! [X] : p(X), file('Problems/NNF000+1.p', b)).
fof(c, conjecture, q, file('Problems/NNF000+1.p', c)).
fof(n, plain, (((? [Y] : ~p(Y)) | q) & ((! [Z] : p(Z)) | ~q)),
    inference(nnf_transformation, [status(thm)], [a])).
fof(cneg, negated_conjecture, ~q, inference(negated_conjecture, [status(cth)], [c])).
fof(end, plain, $false, inference(consequence, [status(thm)], [n, b, cneg])).
