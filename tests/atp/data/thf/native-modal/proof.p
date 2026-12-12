% SZS output start Proof for input
fof(f0, axiom, (! [S] : (? [T] : rel_d(S,T))), file('input', a1), [definition_unfolding([mserial])]).
fof(f0_nnf, plain, ! [S] : (? [T] : (rel_d(S,T))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [S] : (rel_d(S,sk0(S))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f0_nnf])).
cnf(c0, plain, rel_d(X0,sk0(X0)), inference(cnf_transformation, [status(esa)], [f0_sk])).
fof(f1, conjecture, (! [W] : (~ (~ ((~ ((! [V] : (~ (rel_d(W,V)) | p(V)))) | ~ ((! [V1] : (~ (rel_d(W,V1)) | (~ (p(V1)) | q(V1)))))))) | ~ ((! [V2] : (~ (rel_d(W,V2)) | ~ (q(V2))))))), file('input', prove), [definition_unfolding([mvalid, mimplies, mor, mnot, mand, mbox_d, mdia_d])]).
fof(f1_neg, negated_conjecture, ~((! [W] : (~ (~ ((~ ((! [V] : (~ (rel_d(W,V)) | p(V)))) | ~ ((! [V1] : (~ (rel_d(W,V1)) | (~ (p(V1)) | q(V1)))))))) | ~ ((! [V2] : (~ (rel_d(W,V2)) | ~ (q(V2)))))))), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, ? [W] : (((! [V] : ((~(rel_d(W,V)) | p(V))) & ! [V1] : ((~(rel_d(W,V1)) | (~(p(V1)) | q(V1))))) & ! [V2] : ((~(rel_d(W,V2)) | ~(q(V2)))))), inference(nnf_transformation, [status(thm)], [f1_neg])).
fof(f1_sk, plain, ! [V,V1,V2] : ((((~(rel_d(sk1,V)) | p(V)) & (~(rel_d(sk1,V1)) | (~(p(V1)) | q(V1)))) & (~(rel_d(sk1,V2)) | ~(q(V2))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1])], [f1_nnf])).
cnf(c3, plain, ~rel_d(sk1,X3) | ~q(X3), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(c1, plain, ~rel_d(sk1,X1) | p(X1), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(c2, plain, ~rel_d(sk1,X2) | ~p(X2) | q(X2), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p4, plain, ~rel_d(sk1,X0) | q(X0), inference(resolution, [status(thm)], [c1, c2])).
cnf(p5, plain, ~rel_d(sk1,X0), inference(resolution, [status(thm)], [c3, p4])).
cnf(p6, plain, $false, inference(resolution, [status(thm)], [c0, p5])).
% SZS output end Proof for input
