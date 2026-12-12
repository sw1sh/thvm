% SZS output start Proof for input
fof(sdef2, definition, (spl2 <=> (cP)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p12, plain, (cP | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
fof(sdef1, definition, (spl1 <=> (~cP)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p10, plain, (~cP | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p13, plain, ($false | ~spl1 | ~spl2), inference(resolution, [status(thm)], [p12, p10])).
cnf(sct0, plain, (~spl1 | ~spl2), inference(avatar_contradiction_clause, [status(thm)], [p13])).
fof(sdef30, definition, (spl30 <=> (def0(eqr_fi_ox_fi_ox_o))), introduced(definition, [new_symbols(naming, [spl30])], [avatar_definition])).
cnf(p968, plain, (def0(eqr_fi_ox_fi_ox_o) | ~spl30), inference(avatar_component_clause, [status(thm)], [sdef30])).
fof(sdef5, definition, (spl5 <=> (~def0(eqr_fi_ox_fi_ox_o))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p185, plain, (~def0(eqr_fi_ox_fi_ox_o) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p970, plain, ($false | ~spl5 | ~spl30), inference(resolution, [status(thm)], [p968, p185])).
cnf(sct1, plain, (~spl5 | ~spl30), inference(avatar_contradiction_clause, [status(thm)], [p970])).
fof(sdef0, definition, (spl0 <=> (! [X0] : (app_i_o(lam1,X0)))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p9, plain, (app_i_o(lam1,X0) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
fof(sdef31, definition, (spl31 <=> (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,lam1),lam2))), introduced(definition, [new_symbols(naming, [spl31])], [avatar_definition])).
cnf(p969, plain, (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,lam1),lam2) | ~spl31), inference(avatar_component_clause, [status(thm)], [sdef31])).
fof(f14, axiom, (! [X2] : (! [Y5] : (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X2),Y5) <=> tag_fn_i_o(X2) = tag_fn_i_o(Y5)))), introduced(definition, [new_symbols(definition, [eqr_fi_ox_fi_ox_o])])).
fof(f14_nnf, plain, ! [X2,Y5] : (((~(app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X2),Y5)) | tag_fn_i_o(X2) = tag_fn_i_o(Y5)) & (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X2),Y5) | tag_fn_i_o(X2) != tag_fn_i_o(Y5)))), inference(nnf_transformation, [status(thm)], [f14])).
fof(f14_sk, plain, ! [X2,Y5] : (((~(app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X2),Y5)) | tag_fn_i_o(X2) = tag_fn_i_o(Y5)) & (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X2),Y5) | tag_fn_i_o(X2) != tag_fn_i_o(Y5)))), inference(skolemisation, [status(esa)], [f14_nnf])).
cnf(c39, plain, ~app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X0),X1) | tag_fn_i_o(X0) = tag_fn_i_o(X1), inference(cnf_transformation, [status(esa)], [f14_sk])).
fof(f20, axiom, tag_fn_i_o(lam1) = lam1, introduced(definition, [new_symbols(definition, [tag_fn_i_o])])).
fof(f20_nnf, plain, tag_fn_i_o(lam1) = lam1, inference(nnf_transformation, [status(thm)], [f20])).
cnf(c55, plain, tag_fn_i_o(lam1) = lam1, inference(cnf_transformation, [status(esa)], [f20_nnf])).
cnf(p971_f0, plain, (tag_fn_i_o(lam1) = tag_fn_i_o(lam2) | ~spl31), inference(resolution, [status(thm)], [p969, c39])).
cnf(p971, plain, (lam1 = tag_fn_i_o(lam2) | ~spl31), inference(demodulation, [status(thm)], [p971_f0, c55])).
fof(f21, axiom, tag_fn_i_o(lam2) = lam2, introduced(definition, [new_symbols(definition, [tag_fn_i_o])])).
fof(f21_nnf, plain, tag_fn_i_o(lam2) = lam2, inference(nnf_transformation, [status(thm)], [f21])).
cnf(c56, plain, tag_fn_i_o(lam2) = lam2, inference(cnf_transformation, [status(esa)], [f21_nnf])).
cnf(p977, plain, (lam1 = lam2 | ~spl31), inference(demodulation, [status(thm)], [p971, c56])).
fof(sdef3, definition, (spl3 <=> (! [X0] : (~app_i_o(lam2,X0)))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p15, plain, (~app_i_o(lam2,X0) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
cnf(p994, plain, (~app_i_o(lam1,X0) | ~spl3 | ~spl31), inference(demodulation, [status(thm)], [p977, p15])).
cnf(p1011, plain, ($false | ~spl0 | ~spl3 | ~spl31), inference(resolution, [status(thm)], [p9, p994])).
cnf(sct2, plain, (~spl0 | ~spl3 | ~spl31), inference(avatar_contradiction_clause, [status(thm)], [p1011])).
fof(f1, axiom, (! [Xx2] : (app_i_o(lam1,Xx2) <=> (cP | ~ (cP)))), introduced(definition, [new_symbols(definition, [lam1])])).
fof(f1_nnf, plain, ! [Xx2] : (((~(app_i_o(lam1,Xx2)) | (cP | ~(cP))) & (app_i_o(lam1,Xx2) | (~(cP) & cP)))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ! [Xx2] : (((~(app_i_o(lam1,Xx2)) | (cP | ~(cP))) & (app_i_o(lam1,Xx2) | (~(cP) & cP)))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c9, plain, app_i_o(lam1,X0) | ~cP, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c9, sdef0, sdef1])).
cnf(c10, plain, app_i_o(lam1,X0) | cP, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp1, plain, (spl0 | spl2), inference(avatar_split_clause, [status(thm)], [c10, sdef0, sdef2])).
fof(f2, axiom, (! [Xx3] : (app_i_o(lam2,Xx3) <=> (cP & ~ (cP)))), introduced(definition, [new_symbols(definition, [lam2])])).
fof(f2_nnf, plain, ! [Xx3] : (((~(app_i_o(lam2,Xx3)) | (cP & ~(cP))) & (app_i_o(lam2,Xx3) | (~(cP) | cP)))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ! [Xx3] : (((~(app_i_o(lam2,Xx3)) | (cP & ~(cP))) & (app_i_o(lam2,Xx3) | (~(cP) | cP)))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c11, plain, ~app_i_o(lam2,X0) | cP, inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp2, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [c11, sdef2, sdef3])).
cnf(c12, plain, ~app_i_o(lam2,X0) | ~cP, inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp3, plain, (spl1 | spl3), inference(avatar_split_clause, [status(thm)], [c12, sdef1, sdef3])).
fof(f0, conjecture, (? [R] : ((~ (app_fi_ox_o(app_fi_ox_fi_ox_o(R,lam1),lam2)) & (! [Xx] : ((tag_fn_i_o(Xx) = Xx) => app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx),Xx)))) & (! [Xx1] : ((tag_fn_i_o(Xx1) = Xx1) => (! [Xy] : ((tag_fn_i_o(Xy) = Xy) => (! [Xz] : ((tag_fn_i_o(Xz) = Xz) => ((app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xy) & app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xy),Xz)) => app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xz)))))))))), file('input', cTHM120J_pme)).
fof(f0_neg, negated_conjecture, ~((? [R] : ((~ (app_fi_ox_o(app_fi_ox_fi_ox_o(R,lam1),lam2)) & (! [Xx] : ((tag_fn_i_o(Xx) = Xx) => app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx),Xx)))) & (! [Xx1] : ((tag_fn_i_o(Xx1) = Xx1) => (! [Xy] : ((tag_fn_i_o(Xy) = Xy) => (! [Xz] : ((tag_fn_i_o(Xz) = Xz) => ((app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xy) & app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xy),Xz)) => app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xz))))))))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, ! [R] : (((app_fi_ox_o(app_fi_ox_fi_ox_o(R,lam1),lam2) | ? [Xx] : ((tag_fn_i_o(Xx) = Xx & ~(app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx),Xx))))) | ? [Xx1] : ((tag_fn_i_o(Xx1) = Xx1 & ? [Xy] : ((tag_fn_i_o(Xy) = Xy & ? [Xz] : ((tag_fn_i_o(Xz) = Xz & ((app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xy) & app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xy),Xz)) & ~(app_fi_ox_o(app_fi_ox_fi_ox_o(R,Xx1),Xz))))))))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [R] : (((app_fi_ox_o(app_fi_ox_fi_ox_o(R,lam1),lam2) | (tag_fn_i_o(sk0(R)) = sk0(R) & ~(app_fi_ox_o(app_fi_ox_fi_ox_o(R,sk0(R)),sk0(R))))) | (tag_fn_i_o(sk1(R)) = sk1(R) & (tag_fn_i_o(sk2(R)) = sk2(R) & (tag_fn_i_o(sk3(R)) = sk3(R) & ((app_fi_ox_o(app_fi_ox_fi_ox_o(R,sk1(R)),sk2(R)) & app_fi_ox_o(app_fi_ox_fi_ox_o(R,sk2(R)),sk3(R))) & ~(app_fi_ox_o(app_fi_ox_fi_ox_o(R,sk1(R)),sk3(R))))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0,sk1,sk2,sk3])], [f0_nnf])).
cnf(c5, plain, ~def0(X0) | app_fi_ox_o(app_fi_ox_fi_ox_o(X0,sk1(X0)),sk2(X0)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f0_sk])).
cnf(p183, plain, tag_fn_i_o(sk2(eqr_fi_ox_fi_ox_o)) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)) | ~def0(eqr_fi_ox_fi_ox_o), inference(resolution, [status(thm)], [c39, c5])).
fof(sdef4, definition, (spl4 <=> (tag_fn_i_o(sk2(eqr_fi_ox_fi_ox_o)) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(ssp4, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [p183, sdef4, sdef5])).
cnf(p184, plain, (tag_fn_i_o(sk2(eqr_fi_ox_fi_ox_o)) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(c3, plain, ~def0(X0) | tag_fn_i_o(sk2(X0)) = sk2(X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p189, plain, (sk2(eqr_fi_ox_fi_ox_o) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)) | ~def0(eqr_fi_ox_fi_ox_o) | ~spl4), inference(superposition, [status(thm)], [p184, c3])).
fof(sdef7, definition, (spl7 <=> (sk2(eqr_fi_ox_fi_ox_o) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(ssp6, plain, (~spl4 | spl5 | spl7), inference(avatar_split_clause, [status(thm)], [p189, sdef5, sdef7])).
cnf(p190, plain, (sk2(eqr_fi_ox_fi_ox_o) = tag_fn_i_o(sk1(eqr_fi_ox_fi_ox_o)) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(c2, plain, ~def0(X0) | tag_fn_i_o(sk1(X0)) = sk1(X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p227, plain, (sk2(eqr_fi_ox_fi_ox_o) = sk1(eqr_fi_ox_fi_ox_o) | ~def0(eqr_fi_ox_fi_ox_o) | ~spl7), inference(superposition, [status(thm)], [p190, c2])).
fof(sdef8, definition, (spl8 <=> (sk2(eqr_fi_ox_fi_ox_o) = sk1(eqr_fi_ox_fi_ox_o))), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(ssp7, plain, (~spl7 | spl5 | spl8), inference(avatar_split_clause, [status(thm)], [p227, sdef5, sdef8])).
cnf(c7, plain, ~def0(X0) | ~app_fi_ox_o(app_fi_ox_fi_ox_o(X0,sk1(X0)),sk3(X0)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c6, plain, ~def0(X0) | app_fi_ox_o(app_fi_ox_fi_ox_o(X0,sk2(X0)),sk3(X0)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p228, plain, (sk2(eqr_fi_ox_fi_ox_o) = sk1(eqr_fi_ox_fi_ox_o) | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p238, plain, (app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,sk1(eqr_fi_ox_fi_ox_o)),sk3(eqr_fi_ox_fi_ox_o)) | ~def0(eqr_fi_ox_fi_ox_o) | ~spl8), inference(superposition, [status(thm)], [c6, p228])).
cnf(p239, plain, (~def0(eqr_fi_ox_fi_ox_o) | ~spl8), inference(resolution, [status(thm)], [c7, p238])).
cnf(ssp9, plain, (~spl8 | spl5), inference(avatar_split_clause, [status(thm)], [p239, sdef5])).
cnf(c40, plain, app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X0),X1) | tag_fn_i_o(X0) != tag_fn_i_o(X1), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(p225, plain, app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,X0),X0), inference(equality_resolution, [status(thm)], [c40])).
cnf(c1, plain, app_fi_ox_o(app_fi_ox_fi_ox_o(X0,lam1),lam2) | def0(X0) | ~app_fi_ox_o(app_fi_ox_fi_ox_o(X0,sk0(X0)),sk0(X0)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p967, plain, def0(eqr_fi_ox_fi_ox_o) | app_fi_ox_o(app_fi_ox_fi_ox_o(eqr_fi_ox_fi_ox_o,lam1),lam2), inference(resolution, [status(thm)], [p225, c1])).
cnf(ssp37, plain, (spl30 | spl31), inference(avatar_split_clause, [status(thm)], [p967, sdef30, sdef31])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, ssp3, ssp4, ssp6, ssp7, ssp9, ssp37, sct0, sct1, sct2])).
% SZS output end Proof for input
