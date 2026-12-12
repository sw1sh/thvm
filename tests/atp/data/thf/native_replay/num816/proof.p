% SZS output start Proof for /mnt/atp-data/TPTP-v10.0.0/Problems/NUM/NUM816^5.p
% SZS output start Proof for input
fof(sdef3, definition, (spl3 <=> (app_i_o(eq_i_o(cS(c0)),c0))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p462, plain, (app_i_o(eq_i_o(cS(c0)),c0) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
fof(f5, axiom, (! [Y1] : (! [X] : (app_i_o(eq_i_o(Y1),X) <=> tag_i(X) = tag_i(Y1)))), introduced(definition, [new_symbols(definition, [eq_i_o])])).
fof(f5_nnf, plain, ! [Y1,X] : (((~(app_i_o(eq_i_o(Y1),X)) | tag_i(X) = tag_i(Y1)) & (app_i_o(eq_i_o(Y1),X) | tag_i(X) != tag_i(Y1)))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ! [Y1,X] : (((~(app_i_o(eq_i_o(Y1),X)) | tag_i(X) = tag_i(Y1)) & (app_i_o(eq_i_o(Y1),X) | tag_i(X) != tag_i(Y1)))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c15, plain, ~app_i_o(eq_i_o(X0),X1) | tag_i(X1) = tag_i(X0), inference(cnf_transformation, [status(esa)], [f5_sk])).
fof(f9, axiom, tag_i(c0) = c0, introduced(definition, [new_symbols(definition, [tag_i])])).
fof(f9_nnf, plain, tag_i(c0) = c0, inference(nnf_transformation, [status(thm)], [f9])).
cnf(c24, plain, tag_i(c0) = c0, inference(cnf_transformation, [status(esa)], [f9_nnf])).
cnf(p495_f0, plain, (tag_i(c0) = tag_i(cS(c0)) | ~spl3), inference(resolution, [status(thm)], [p462, c15])).
cnf(p495, plain, (c0 = tag_i(cS(c0)) | ~spl3), inference(demodulation, [status(thm)], [p495_f0, c24])).
fof(f8, axiom, ! [X1] : tag_i(cS(X1)) = cS(X1), introduced(definition, [new_symbols(definition, [tag_i])])).
fof(f8_nnf, plain, ! [X1] : (tag_i(cS(X1)) = cS(X1)), inference(nnf_transformation, [status(thm)], [f8])).
fof(f8_sk, plain, ! [X1] : (tag_i(cS(X1)) = cS(X1)), inference(skolemisation, [status(esa)], [f8_nnf])).
cnf(c23, plain, tag_i(cS(X0)) = cS(X0), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(p512, plain, (c0 = cS(c0) | ~spl3), inference(superposition, [status(thm)], [p495, c23])).
fof(f0, conjecture, (((! [Xu] : ~ (cS(Xu) = c0)) & (! [Xv] : (! [Xw] : (cS(Xv) = cS(Xw) => tag_i(Xv) = tag_i(Xw))))) => ~ ((! [Xp] : ((app_i_o(Xp,c0) & (! [Xx] : ((tag_i(Xx) = Xx) => (app_i_o(Xp,Xx) => app_i_o(Xp,cS(cS(Xx))))))) => app_i_o(Xp,cS(c0)))))), file('input', cTHM406), [definition_unfolding([cODD1_def, cEVEN1_def])]).
fof(f0_neg, negated_conjecture, ~((((! [Xu] : ~ (cS(Xu) = c0)) & (! [Xv] : (! [Xw] : (cS(Xv) = cS(Xw) => tag_i(Xv) = tag_i(Xw))))) => ~ ((! [Xp] : ((app_i_o(Xp,c0) & (! [Xx] : ((tag_i(Xx) = Xx) => (app_i_o(Xp,Xx) => app_i_o(Xp,cS(cS(Xx))))))) => app_i_o(Xp,cS(c0))))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, ((! [Xu] : (cS(Xu) != c0) & ! [Xv,Xw] : ((cS(Xv) != cS(Xw) | tag_i(Xv) = tag_i(Xw)))) & ! [Xp] : (((~(app_i_o(Xp,c0)) | ? [Xx] : ((tag_i(Xx) = Xx & (app_i_o(Xp,Xx) & ~(app_i_o(Xp,cS(cS(Xx)))))))) | app_i_o(Xp,cS(c0))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [Xu,Xv,Xw,Xp] : (((cS(Xu) != c0 & (cS(Xv) != cS(Xw) | tag_i(Xv) = tag_i(Xw))) & ((~(app_i_o(Xp,c0)) | (tag_i(sk0(Xp)) = sk0(Xp) & (app_i_o(Xp,sk0(Xp)) & ~(app_i_o(Xp,cS(cS(sk0(Xp)))))))) | app_i_o(Xp,cS(c0))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f0_nnf])).
cnf(c0, plain, cS(X0) != c0, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p523, plain, (c0 != c0 | ~spl3), inference(superposition, [status(thm)], [p512, c0])).
cnf(p524, plain, ($false | ~spl3), inference(equality_resolution, [status(thm)], [p523])).
cnf(sct1, plain, (~spl3), inference(avatar_contradiction_clause, [status(thm)], [p524])).
fof(sdef5, definition, (spl5 <=> (app_i_o(eq_i_o(cS(c0)),cS(cS(sk0(not_i_o(eq_i_o(cS(c0))))))))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p466, plain, (app_i_o(eq_i_o(cS(c0)),cS(cS(sk0(not_i_o(eq_i_o(cS(c0))))))) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p1546_f0, plain, (tag_i(cS(cS(sk0(not_i_o(eq_i_o(cS(c0))))))) = tag_i(cS(c0)) | ~spl5), inference(resolution, [status(thm)], [p466, c15])).
cnf(p1546, plain, (tag_i(cS(cS(sk0(not_i_o(eq_i_o(cS(c0))))))) = cS(c0) | ~spl5), inference(demodulation, [status(thm)], [p1546_f0, c23])).
cnf(p1884, plain, (cS(c0) = cS(cS(sk0(not_i_o(eq_i_o(cS(c0)))))) | ~spl5), inference(superposition, [status(thm)], [p1546, c23])).
cnf(c1, plain, cS(X1) != cS(X2) | tag_i(X1) = tag_i(X2), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p1891_f0, plain, (tag_i(c0) = tag_i(cS(sk0(not_i_o(eq_i_o(cS(c0)))))) | ~spl5), inference(resolution, [status(thm)], [p1884, c1])).
cnf(p1891, plain, (c0 = tag_i(cS(sk0(not_i_o(eq_i_o(cS(c0)))))) | ~spl5), inference(demodulation, [status(thm)], [p1891_f0, c24])).
cnf(p1896, plain, (c0 = cS(sk0(not_i_o(eq_i_o(cS(c0))))) | ~spl5), inference(superposition, [status(thm)], [p1891, c23])).
cnf(p1930, plain, (c0 != c0 | ~spl5), inference(superposition, [status(thm)], [p1896, c0])).
cnf(p1931, plain, ($false | ~spl5), inference(equality_resolution, [status(thm)], [p1930])).
cnf(sct6, plain, (~spl5), inference(avatar_contradiction_clause, [status(thm)], [p1931])).
cnf(c16, plain, app_i_o(eq_i_o(X0),X1) | tag_i(X1) != tag_i(X0), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p66, plain, app_i_o(eq_i_o(X0),X0), inference(equality_resolution, [status(thm)], [c16])).
fof(f2, axiom, (! [P] : (! [X] : (app_i_o(not_i_o(P),X) <=> ~ (app_i_o(P,X))))), introduced(definition, [new_symbols(definition, [not_i_o])])).
fof(f2_nnf, plain, ! [P,X] : (((~(app_i_o(not_i_o(P),X)) | ~(app_i_o(P,X))) & (app_i_o(not_i_o(P),X) | app_i_o(P,X)))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ! [P,X] : (((~(app_i_o(not_i_o(P),X)) | ~(app_i_o(P,X))) & (app_i_o(not_i_o(P),X) | app_i_o(P,X)))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c8, plain, app_i_o(not_i_o(X0),X1) | app_i_o(X0,X1), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(c4, plain, ~app_i_o(X3,c0) | app_i_o(X3,cS(c0)) | ~app_i_o(X3,cS(cS(sk0(X3)))), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p30, plain, app_i_o(X0,cS(cS(sk0(not_i_o(X0))))) | ~app_i_o(not_i_o(X0),c0) | app_i_o(not_i_o(X0),cS(c0)), inference(resolution, [status(thm)], [c8, c4])).
cnf(p35, plain, app_i_o(X0,cS(cS(sk0(not_i_o(X0))))) | app_i_o(not_i_o(X0),cS(c0)) | app_i_o(X0,c0), inference(resolution, [status(thm)], [p30, c8])).
cnf(c7, plain, ~app_i_o(not_i_o(X0),X1) | ~app_i_o(X0,X1), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p36, plain, app_i_o(X0,cS(cS(sk0(not_i_o(X0))))) | app_i_o(X0,c0) | ~app_i_o(X0,cS(c0)), inference(resolution, [status(thm)], [p35, c7])).
cnf(p465, plain, app_i_o(eq_i_o(cS(c0)),cS(cS(sk0(not_i_o(eq_i_o(cS(c0))))))) | app_i_o(eq_i_o(cS(c0)),c0), inference(resolution, [status(thm)], [p66, p36])).
cnf(ssp3, plain, (spl3 | spl5), inference(avatar_split_clause, [status(thm)], [p465, sdef3, sdef5])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp3, sct1, sct6])).
% SZS output end Proof for input
