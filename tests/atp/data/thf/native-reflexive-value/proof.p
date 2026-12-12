% SZS output start Proof for input
fof(f0, conjecture, cA = cA, file('input', cEQ_THM)).
fof(f0_neg, negated_conjecture, ~(cA = cA), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, cA != cA, inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, cA != cA, inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, cA != cA, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p4, plain, $false, inference(equality_resolution, [status(thm)], [c0])).
% SZS output end Proof for input
