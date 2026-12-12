% SZS output start Proof for input
fof(f0, conjecture, ((! [A] : (! [Xphi] : (! [Xx] : (in(Xx,A) => (app_i_o(Xphi,Xx) => in(Xx,dsetconstr(A,Xphi))))))) => ((! [Xx1] : ~ (in(Xx1,emptyset))) => (! [A1] : (! [Xphi2] : ((tag_fn_i_o(Xphi2) = Xphi2) => (! [Xx2] : (in(Xx2,A1) => (app_i_o(Xphi2,Xx2) => ~ (dsetconstr(A1,Xphi2) = emptyset))))))))), file('input', nonemptyI), [definition_unfolding([dsetconstrI, emptysetE, nonempty])]).
fof(f0_neg, negated_conjecture, ~(((! [A] : (! [Xphi] : (! [Xx] : (in(Xx,A) => (app_i_o(Xphi,Xx) => in(Xx,dsetconstr(A,Xphi))))))) => ((! [Xx1] : ~ (in(Xx1,emptyset))) => (! [A1] : (! [Xphi2] : ((tag_fn_i_o(Xphi2) = Xphi2) => (! [Xx2] : (in(Xx2,A1) => (app_i_o(Xphi2,Xx2) => ~ (dsetconstr(A1,Xphi2) = emptyset)))))))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, (! [A,Xphi,Xx] : ((~(in(Xx,A)) | (~(app_i_o(Xphi,Xx)) | in(Xx,dsetconstr(A,Xphi))))) & (! [Xx1] : (~(in(Xx1,emptyset))) & ? [A1,Xphi2] : ((tag_fn_i_o(Xphi2) = Xphi2 & ? [Xx2] : ((in(Xx2,A1) & (app_i_o(Xphi2,Xx2) & dsetconstr(A1,Xphi2) = emptyset))))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [Xx,A,Xphi,Xx1] : (((~(in(Xx,A)) | (~(app_i_o(Xphi,Xx)) | in(Xx,dsetconstr(A,Xphi)))) & (~(in(Xx1,emptyset)) & (tag_fn_i_o(sk1) = sk1 & (in(sk2,sk0) & (app_i_o(sk1,sk2) & dsetconstr(sk0,sk1) = emptyset)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0,sk1,sk2])], [f0_nnf])).
cnf(c3, plain, in(sk2,sk0), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c1, plain, ~in(X3,emptyset), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c0, plain, ~in(X2,X0) | ~app_i_o(X1,X2) | in(X2,dsetconstr(X0,X1)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c5, plain, dsetconstr(sk0,sk1) = emptyset, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p9, plain, in(X0,emptyset) | ~app_i_o(sk1,X0) | ~in(X0,sk0), inference(superposition, [status(thm)], [c0, c5])).
cnf(p10, plain, ~app_i_o(sk1,X0) | ~in(X0,sk0), inference(resolution, [status(thm)], [c1, p9])).
cnf(c4, plain, app_i_o(sk1,sk2), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p23, plain, ~in(sk2,sk0), inference(resolution, [status(thm)], [p10, c4])).
cnf(p24, plain, $false, inference(resolution, [status(thm)], [c3, p23])).
% SZS output end Proof for input
