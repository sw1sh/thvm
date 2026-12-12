% SZS output start Proof for input
fof(f0, conjecture, (! [W] : (~ ((! [Y] : (thf_csk_1(W,Y) => (~ (thf_csk_2(Y)) | thf_csk_3(Y))))) | (~ ((! [Y1] : (thf_csk_1(W,Y1) => thf_csk_2(Y1)))) | (! [Y2] : (thf_csk_1(W,Y2) => thf_csk_3(Y2)))))), file('input', thm), [definition_unfolding([mvalid, mimpl, mor, mnot, mbox]), new_symbols(skolem, [thf_csk_1, thf_csk_2, thf_csk_3])]).
fof(f0_neg, negated_conjecture, ~((! [W] : (~ ((! [Y] : (thf_csk_1(W,Y) => (~ (thf_csk_2(Y)) | thf_csk_3(Y))))) | (~ ((! [Y1] : (thf_csk_1(W,Y1) => thf_csk_2(Y1)))) | (! [Y2] : (thf_csk_1(W,Y2) => thf_csk_3(Y2))))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, ? [W] : ((! [Y] : ((~(thf_csk_1(W,Y)) | (~(thf_csk_2(Y)) | thf_csk_3(Y)))) & (! [Y1] : ((~(thf_csk_1(W,Y1)) | thf_csk_2(Y1))) & ? [Y2] : ((thf_csk_1(W,Y2) & ~(thf_csk_3(Y2))))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [Y,Y1] : (((~(thf_csk_1(sk0,Y)) | (~(thf_csk_2(Y)) | thf_csk_3(Y))) & ((~(thf_csk_1(sk0,Y1)) | thf_csk_2(Y1)) & (thf_csk_1(sk0,sk1) & ~(thf_csk_3(sk1)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0,sk1])], [f0_nnf])).
cnf(c3, plain, ~thf_csk_3(sk1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c1, plain, ~thf_csk_1(sk0,X2) | thf_csk_2(X2), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c0, plain, ~thf_csk_1(sk0,X1) | ~thf_csk_2(X1) | thf_csk_3(X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p5, plain, ~thf_csk_1(sk0,X0) | thf_csk_3(X0), inference(resolution, [status(thm)], [c1, c0])).
cnf(c2, plain, thf_csk_1(sk0,sk1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p6, plain, thf_csk_3(sk1), inference(resolution, [status(thm)], [p5, c2])).
cnf(p7, plain, $false, inference(resolution, [status(thm)], [c3, p6])).
% SZS output end Proof for input
