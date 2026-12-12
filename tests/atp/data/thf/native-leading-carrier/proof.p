% SZS output start Proof for input
fof(sdef21, definition, (spl21 <=> (def1(sk17))), introduced(definition, [new_symbols(naming, [spl21])], [avatar_definition])).
cnf(p86, plain, (def1(sk17) | ~spl21), inference(avatar_component_clause, [status(thm)], [sdef21])).
fof(sdef7, definition, (spl7 <=> (~def1(sk17))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p44, plain, (~def1(sk17) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(p87, plain, ($false | ~spl7 | ~spl21), inference(resolution, [status(thm)], [p86, p44])).
cnf(sct0, plain, (~spl7 | ~spl21), inference(avatar_contradiction_clause, [status(thm)], [p87])).
fof(sdef22, definition, (spl22 <=> (def3(sk17))), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
cnf(p93, plain, (def3(sk17) | ~spl22), inference(avatar_component_clause, [status(thm)], [sdef22])).
fof(sdef1, definition, (spl1 <=> (~def3(sk17))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p34, plain, (~def3(sk17) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p96, plain, ($false | ~spl1 | ~spl22), inference(resolution, [status(thm)], [p93, p34])).
cnf(sct1, plain, (~spl1 | ~spl22), inference(avatar_contradiction_clause, [status(thm)], [p96])).
fof(sdef28, definition, (spl28 <=> (def4(sk17))), introduced(definition, [new_symbols(naming, [spl28])], [avatar_definition])).
cnf(p106, plain, (def4(sk17) | ~spl28), inference(avatar_component_clause, [status(thm)], [sdef28])).
fof(sdef3, definition, (spl3 <=> (~def4(sk17))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p37, plain, (~def4(sk17) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
cnf(p107, plain, ($false | ~spl3 | ~spl28), inference(resolution, [status(thm)], [p106, p37])).
cnf(sct2, plain, (~spl3 | ~spl28), inference(avatar_contradiction_clause, [status(thm)], [p107])).
fof(sdef33, definition, (spl33 <=> (~def0(sk17))), introduced(definition, [new_symbols(naming, [spl33])], [avatar_definition])).
cnf(p122, plain, (~def0(sk17) | ~spl33), inference(avatar_component_clause, [status(thm)], [sdef33])).
fof(sdef5, definition, (spl5 <=> (def0(sk17))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p41, plain, (def0(sk17) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p124, plain, ($false | ~spl5 | ~spl33), inference(resolution, [status(thm)], [p122, p41])).
cnf(sct3, plain, (~spl5 | ~spl33), inference(avatar_contradiction_clause, [status(thm)], [p124])).
fof(sdef37, definition, (spl37 <=> (! [X0] : (app_a_o(sk17,sk2(X0)) | ~def0(X0)))), introduced(definition, [new_symbols(naming, [spl37])], [avatar_definition])).
cnf(p132, plain, (app_a_o(sk17,sk2(X0)) | ~def0(X0) | ~spl37), inference(avatar_component_clause, [status(thm)], [sdef37])).
fof(f0, conjecture, (! [Xx] : (! [Xy] : ((! [Xq] : (((! [Xw] : (((! [Xq0] : (((! [Xw0] : (thf_csk_1(Xx,Xw0) => app_a_o(Xq0,Xw0))) & (! [Xu] : (! [Xv] : ((app_a_o(Xq0,Xu) & thf_csk_1(Xu,Xv)) => app_a_o(Xq0,Xv))))) => app_a_o(Xq0,Xw))) | (! [Xq01] : (((! [Xw01] : (thf_csk_2(Xx,Xw01) => app_a_o(Xq01,Xw01))) & (! [Xu1] : (! [Xv1] : ((app_a_o(Xq01,Xu1) & thf_csk_2(Xu1,Xv1)) => app_a_o(Xq01,Xv1))))) => app_a_o(Xq01,Xw)))) => app_a_o(Xq,Xw))) & (! [Xu2] : (! [Xv2] : ((app_a_o(Xq,Xu2) & ((! [Xq02] : (((! [Xw1] : (thf_csk_1(Xu2,Xw1) => app_a_o(Xq02,Xw1))) & (! [Xu0] : (! [Xv0] : ((app_a_o(Xq02,Xu0) & thf_csk_1(Xu0,Xv0)) => app_a_o(Xq02,Xv0))))) => app_a_o(Xq02,Xv2))) | (! [Xq03] : (((! [Xw2] : (thf_csk_2(Xu2,Xw2) => app_a_o(Xq03,Xw2))) & (! [Xu01] : (! [Xv01] : ((app_a_o(Xq03,Xu01) & thf_csk_2(Xu01,Xv01)) => app_a_o(Xq03,Xv01))))) => app_a_o(Xq03,Xv2))))) => app_a_o(Xq,Xv2))))) => app_a_o(Xq,Xy))) => (! [Xq1] : ((tag_fn_a_o(Xq1) = Xq1) => (((! [Xw3] : ((thf_csk_1(Xx,Xw3) | thf_csk_2(Xx,Xw3)) => app_a_o(Xq1,Xw3))) & (! [Xu3] : (! [Xv3] : ((app_a_o(Xq1,Xu3) & (thf_csk_1(Xu3,Xv3) | thf_csk_2(Xu3,Xv3))) => app_a_o(Xq1,Xv3))))) => app_a_o(Xq1,Xy))))))), file('input', cTHM251C_pme), [new_symbols(skolem, [thf_csk_1, thf_csk_2])]).
fof(f0_neg, negated_conjecture, ~((! [Xx] : (! [Xy] : ((! [Xq] : (((! [Xw] : (((! [Xq0] : (((! [Xw0] : (thf_csk_1(Xx,Xw0) => app_a_o(Xq0,Xw0))) & (! [Xu] : (! [Xv] : ((app_a_o(Xq0,Xu) & thf_csk_1(Xu,Xv)) => app_a_o(Xq0,Xv))))) => app_a_o(Xq0,Xw))) | (! [Xq01] : (((! [Xw01] : (thf_csk_2(Xx,Xw01) => app_a_o(Xq01,Xw01))) & (! [Xu1] : (! [Xv1] : ((app_a_o(Xq01,Xu1) & thf_csk_2(Xu1,Xv1)) => app_a_o(Xq01,Xv1))))) => app_a_o(Xq01,Xw)))) => app_a_o(Xq,Xw))) & (! [Xu2] : (! [Xv2] : ((app_a_o(Xq,Xu2) & ((! [Xq02] : (((! [Xw1] : (thf_csk_1(Xu2,Xw1) => app_a_o(Xq02,Xw1))) & (! [Xu0] : (! [Xv0] : ((app_a_o(Xq02,Xu0) & thf_csk_1(Xu0,Xv0)) => app_a_o(Xq02,Xv0))))) => app_a_o(Xq02,Xv2))) | (! [Xq03] : (((! [Xw2] : (thf_csk_2(Xu2,Xw2) => app_a_o(Xq03,Xw2))) & (! [Xu01] : (! [Xv01] : ((app_a_o(Xq03,Xu01) & thf_csk_2(Xu01,Xv01)) => app_a_o(Xq03,Xv01))))) => app_a_o(Xq03,Xv2))))) => app_a_o(Xq,Xv2))))) => app_a_o(Xq,Xy))) => (! [Xq1] : ((tag_fn_a_o(Xq1) = Xq1) => (((! [Xw3] : ((thf_csk_1(Xx,Xw3) | thf_csk_2(Xx,Xw3)) => app_a_o(Xq1,Xw3))) & (! [Xu3] : (! [Xv3] : ((app_a_o(Xq1,Xu3) & (thf_csk_1(Xu3,Xv3) | thf_csk_2(Xu3,Xv3))) => app_a_o(Xq1,Xv3))))) => app_a_o(Xq1,Xy)))))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, ? [Xx,Xy] : ((! [Xq] : (((? [Xw] : (((! [Xq0] : (((? [Xw0] : ((thf_csk_1(Xx,Xw0) & ~(app_a_o(Xq0,Xw0)))) | ? [Xu,Xv] : (((app_a_o(Xq0,Xu) & thf_csk_1(Xu,Xv)) & ~(app_a_o(Xq0,Xv))))) | app_a_o(Xq0,Xw))) | ! [Xq01] : (((? [Xw01] : ((thf_csk_2(Xx,Xw01) & ~(app_a_o(Xq01,Xw01)))) | ? [Xu1,Xv1] : (((app_a_o(Xq01,Xu1) & thf_csk_2(Xu1,Xv1)) & ~(app_a_o(Xq01,Xv1))))) | app_a_o(Xq01,Xw)))) & ~(app_a_o(Xq,Xw)))) | ? [Xu2,Xv2] : (((app_a_o(Xq,Xu2) & (! [Xq02] : (((? [Xw1] : ((thf_csk_1(Xu2,Xw1) & ~(app_a_o(Xq02,Xw1)))) | ? [Xu0,Xv0] : (((app_a_o(Xq02,Xu0) & thf_csk_1(Xu0,Xv0)) & ~(app_a_o(Xq02,Xv0))))) | app_a_o(Xq02,Xv2))) | ! [Xq03] : (((? [Xw2] : ((thf_csk_2(Xu2,Xw2) & ~(app_a_o(Xq03,Xw2)))) | ? [Xu01,Xv01] : (((app_a_o(Xq03,Xu01) & thf_csk_2(Xu01,Xv01)) & ~(app_a_o(Xq03,Xv01))))) | app_a_o(Xq03,Xv2))))) & ~(app_a_o(Xq,Xv2))))) | app_a_o(Xq,Xy))) & ? [Xq1] : ((tag_fn_a_o(Xq1) = Xq1 & ((! [Xw3] : (((~(thf_csk_1(Xx,Xw3)) & ~(thf_csk_2(Xx,Xw3))) | app_a_o(Xq1,Xw3))) & ! [Xu3,Xv3] : (((~(app_a_o(Xq1,Xu3)) | (~(thf_csk_1(Xu3,Xv3)) & ~(thf_csk_2(Xu3,Xv3)))) | app_a_o(Xq1,Xv3)))) & ~(app_a_o(Xq1,Xy))))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ! [Xq0,Xq,Xq01,Xq02,Xq03,Xw3,Xu3,Xv3] : (((((((((thf_csk_1(sk0,sk3(Xq0)) & ~(app_a_o(Xq0,sk3(Xq0)))) | ((app_a_o(Xq0,sk4(Xq0)) & thf_csk_1(sk4(Xq0),sk5(Xq0))) & ~(app_a_o(Xq0,sk5(Xq0))))) | app_a_o(Xq0,sk2(Xq))) | (((thf_csk_2(sk0,sk6(Xq01)) & ~(app_a_o(Xq01,sk6(Xq01)))) | ((app_a_o(Xq01,sk7(Xq01)) & thf_csk_2(sk7(Xq01),sk8(Xq01))) & ~(app_a_o(Xq01,sk8(Xq01))))) | app_a_o(Xq01,sk2(Xq)))) & ~(app_a_o(Xq,sk2(Xq)))) | ((app_a_o(Xq,sk9(Xq)) & ((((thf_csk_1(sk9(Xq),sk11(Xq,Xq02)) & ~(app_a_o(Xq02,sk11(Xq,Xq02)))) | ((app_a_o(Xq02,sk12(Xq02)) & thf_csk_1(sk12(Xq02),sk13(Xq02))) & ~(app_a_o(Xq02,sk13(Xq02))))) | app_a_o(Xq02,sk10(Xq))) | (((thf_csk_2(sk9(Xq),sk14(Xq,Xq03)) & ~(app_a_o(Xq03,sk14(Xq,Xq03)))) | ((app_a_o(Xq03,sk15(Xq03)) & thf_csk_2(sk15(Xq03),sk16(Xq03))) & ~(app_a_o(Xq03,sk16(Xq03))))) | app_a_o(Xq03,sk10(Xq))))) & ~(app_a_o(Xq,sk10(Xq))))) | app_a_o(Xq,sk1)) & (tag_fn_a_o(sk17) = sk17 & ((((~(thf_csk_1(sk0,Xw3)) & ~(thf_csk_2(sk0,Xw3))) | app_a_o(sk17,Xw3)) & ((~(app_a_o(sk17,Xu3)) | (~(thf_csk_1(Xu3,Xv3)) & ~(thf_csk_2(Xu3,Xv3)))) | app_a_o(sk17,Xv3))) & ~(app_a_o(sk17,sk1)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0,sk1,sk2,sk3,sk4,sk5,sk6,sk7,sk8,sk9,sk10,sk11,sk12,sk13,sk14,sk15,sk16,sk17])], [f0_nnf])).
cnf(c22, plain, ~def0(X2) | ~app_a_o(X2,sk2(X2)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f0_sk])).
cnf(p135, plain, (~def0(sk17) | ~spl37), inference(resolution, [status(thm)], [p132, c22])).
cnf(p136, plain, ($false | ~spl5 | ~spl37), inference(resolution, [status(thm)], [p41, p135])).
cnf(sct4, plain, (~spl5 | ~spl37), inference(avatar_contradiction_clause, [status(thm)], [p136])).
fof(sdef38, definition, (spl38 <=> (def2(sk17))), introduced(definition, [new_symbols(naming, [spl38])], [avatar_definition])).
cnf(p138, plain, (def2(sk17) | ~spl38), inference(avatar_component_clause, [status(thm)], [sdef38])).
fof(sdef9, definition, (spl9 <=> (~def2(sk17))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p47, plain, (~def2(sk17) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
cnf(p139, plain, ($false | ~spl9 | ~spl38), inference(resolution, [status(thm)], [p138, p47])).
cnf(sct5, plain, (~spl9 | ~spl38), inference(avatar_contradiction_clause, [status(thm)], [p139])).
cnf(c26, plain, ~app_a_o(sk17,X24) | app_a_o(sk17,X25) | ~thf_csk_1(X24,X25), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c19, plain, ~def3(X4) | app_a_o(X4,sk4(X4)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def3])], [f0_sk])).
cnf(p32, plain, app_a_o(sk17,X0) | ~thf_csk_1(sk4(sk17),X0) | ~def3(sk17), inference(resolution, [status(thm)], [c26, c19])).
fof(sdef0, definition, (spl0 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_1(sk4(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [p32, sdef0, sdef1])).
cnf(c28, plain, ~app_a_o(sk17,sk1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c0, plain, def0(X2) | app_a_o(X2,sk1) | app_a_o(X2,sk9(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p38, plain, app_a_o(sk17,X0) | ~thf_csk_1(sk9(sk17),X0) | app_a_o(sk17,sk1) | def0(sk17), inference(resolution, [status(thm)], [c26, c0])).
cnf(p39, plain, app_a_o(sk17,X0) | ~thf_csk_1(sk9(sk17),X0) | def0(sk17), inference(resolution, [status(thm)], [c28, p38])).
fof(sdef4, definition, (spl4 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_1(sk9(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(ssp2, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [p39, sdef4, sdef5])).
cnf(c8, plain, ~def1(X14) | app_a_o(X14,sk12(X14)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def1])], [f0_sk])).
cnf(p42, plain, app_a_o(sk17,X0) | ~thf_csk_1(sk12(sk17),X0) | ~def1(sk17), inference(resolution, [status(thm)], [c26, c8])).
fof(sdef6, definition, (spl6 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_1(sk12(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(ssp3, plain, (spl6 | spl7), inference(avatar_split_clause, [status(thm)], [p42, sdef6, sdef7])).
cnf(c27, plain, ~app_a_o(sk17,X24) | app_a_o(sk17,X25) | ~thf_csk_2(X24,X25), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c16, plain, ~def4(X8) | app_a_o(X8,sk7(X8)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def4])], [f0_sk])).
cnf(p52, plain, app_a_o(sk17,X0) | ~thf_csk_2(sk7(sk17),X0) | ~def4(sk17), inference(resolution, [status(thm)], [c27, c16])).
fof(sdef11, definition, (spl11 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_2(sk7(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(ssp6, plain, (spl3 | spl11), inference(avatar_split_clause, [status(thm)], [p52, sdef3, sdef11])).
cnf(p54, plain, app_a_o(sk17,X0) | ~thf_csk_2(sk9(sk17),X0) | app_a_o(sk17,sk1) | def0(sk17), inference(resolution, [status(thm)], [c27, c0])).
cnf(p55, plain, app_a_o(sk17,X0) | ~thf_csk_2(sk9(sk17),X0) | def0(sk17), inference(resolution, [status(thm)], [c28, p54])).
fof(sdef12, definition, (spl12 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_2(sk9(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(ssp7, plain, (spl5 | spl12), inference(avatar_split_clause, [status(thm)], [p55, sdef5, sdef12])).
cnf(c5, plain, ~def2(X18) | app_a_o(X18,sk15(X18)), inference(cnf_transformation, [status(esa), new_symbols(definition, [def2])], [f0_sk])).
cnf(p59, plain, app_a_o(sk17,X0) | ~thf_csk_2(sk15(sk17),X0) | ~def2(sk17), inference(resolution, [status(thm)], [c27, c5])).
fof(sdef14, definition, (spl14 <=> (! [X0] : (app_a_o(sk17,X0) | ~thf_csk_2(sk15(sk17),X0)))), introduced(definition, [new_symbols(naming, [spl14])], [avatar_definition])).
cnf(ssp9, plain, (spl9 | spl14), inference(avatar_split_clause, [status(thm)], [p59, sdef9, sdef14])).
cnf(c21, plain, ~def3(X4) | ~app_a_o(X4,sk5(X4)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p33, plain, (app_a_o(sk17,X0) | ~thf_csk_1(sk4(sk17),X0) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(c20, plain, ~def3(X4) | thf_csk_1(sk4(X4),sk5(X4)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p48, plain, (app_a_o(sk17,sk5(sk17)) | ~def3(sk17) | ~spl0), inference(resolution, [status(thm)], [p33, c20])).
cnf(p49, plain, (~def3(sk17) | ~spl0), inference(resolution, [status(thm)], [c21, p48])).
cnf(ssp10, plain, (~spl0 | spl1), inference(avatar_split_clause, [status(thm)], [p49, sdef1])).
cnf(c10, plain, ~def1(X14) | ~app_a_o(X14,sk13(X14)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p43, plain, (app_a_o(sk17,X0) | ~thf_csk_1(sk12(sk17),X0) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
cnf(c9, plain, ~def1(X14) | thf_csk_1(sk12(X14),sk13(X14)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p62, plain, (app_a_o(sk17,sk13(sk17)) | ~def1(sk17) | ~spl6), inference(resolution, [status(thm)], [p43, c9])).
cnf(p63, plain, (~def1(sk17) | ~spl6), inference(resolution, [status(thm)], [c10, p62])).
cnf(ssp11, plain, (~spl6 | spl7), inference(avatar_split_clause, [status(thm)], [p63, sdef7])).
cnf(c2, plain, def0(X2) | app_a_o(X2,sk1) | thf_csk_1(sk9(X2),sk11(X2,X14)) | def1(X14) | app_a_o(X14,sk10(X2)) | ~app_a_o(X18,sk14(X2,X18)) | def2(X18) | app_a_o(X18,sk10(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p40, plain, (app_a_o(sk17,X0) | ~thf_csk_1(sk9(sk17),X0) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p64, plain, (app_a_o(sk17,sk1) | def0(sk17) | def1(X0) | app_a_o(X0,sk10(sk17)) | ~app_a_o(X1,sk14(sk17,X1)) | def2(X1) | app_a_o(X1,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0)) | ~spl4), inference(resolution, [status(thm)], [c2, p40])).
cnf(p65, plain, (def0(sk17) | def1(X0) | app_a_o(X0,sk10(sk17)) | ~app_a_o(X1,sk14(sk17,X1)) | def2(X1) | app_a_o(X1,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0)) | ~spl4), inference(resolution, [status(thm)], [c28, p64])).
fof(sdef15, definition, (spl15 <=> (! [X0] : (def1(X0) | app_a_o(X0,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0))))), introduced(definition, [new_symbols(naming, [spl15])], [avatar_definition])).
fof(sdef16, definition, (spl16 <=> (! [X0] : (~app_a_o(X0,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17))))), introduced(definition, [new_symbols(naming, [spl16])], [avatar_definition])).
cnf(ssp12, plain, (~spl4 | spl5 | spl15 | spl16), inference(avatar_split_clause, [status(thm)], [p65, sdef5, sdef15, sdef16])).
cnf(c1, plain, def0(X2) | app_a_o(X2,sk1) | thf_csk_1(sk9(X2),sk11(X2,X14)) | def1(X14) | app_a_o(X14,sk10(X2)) | thf_csk_2(sk9(X2),sk14(X2,X18)) | def2(X18) | app_a_o(X18,sk10(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p68, plain, (app_a_o(sk17,sk1) | def0(sk17) | def1(X0) | app_a_o(X0,sk10(sk17)) | thf_csk_2(sk9(sk17),sk14(sk17,X1)) | def2(X1) | app_a_o(X1,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0)) | ~spl4), inference(resolution, [status(thm)], [c1, p40])).
cnf(p69, plain, (def0(sk17) | def1(X0) | app_a_o(X0,sk10(sk17)) | thf_csk_2(sk9(sk17),sk14(sk17,X1)) | def2(X1) | app_a_o(X1,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0)) | ~spl4), inference(resolution, [status(thm)], [c28, p68])).
fof(sdef17, definition, (spl17 <=> (! [X0] : (thf_csk_2(sk9(sk17),sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17))))), introduced(definition, [new_symbols(naming, [spl17])], [avatar_definition])).
cnf(ssp13, plain, (~spl4 | spl5 | spl15 | spl17), inference(avatar_split_clause, [status(thm)], [p69, sdef5, sdef15, sdef17])).
cnf(c18, plain, ~def4(X8) | ~app_a_o(X8,sk8(X8)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p53, plain, (app_a_o(sk17,X0) | ~thf_csk_2(sk7(sk17),X0) | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
cnf(c17, plain, ~def4(X8) | thf_csk_2(sk7(X8),sk8(X8)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p71, plain, (app_a_o(sk17,sk8(sk17)) | ~def4(sk17) | ~spl11), inference(resolution, [status(thm)], [p53, c17])).
cnf(p72, plain, (~def4(sk17) | ~spl11), inference(resolution, [status(thm)], [c18, p71])).
cnf(ssp14, plain, (~spl11 | spl3), inference(avatar_split_clause, [status(thm)], [p72, sdef3])).
cnf(p56, plain, (app_a_o(sk17,X0) | ~thf_csk_2(sk9(sk17),X0) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
cnf(c3, plain, def0(X2) | app_a_o(X2,sk1) | ~app_a_o(X14,sk11(X2,X14)) | def1(X14) | app_a_o(X14,sk10(X2)) | thf_csk_2(sk9(X2),sk14(X2,X18)) | def2(X18) | app_a_o(X18,sk10(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p75, plain, (app_a_o(sk17,sk14(sk17,X0)) | app_a_o(sk17,sk1) | ~app_a_o(X1,sk11(sk17,X1)) | def1(X1) | app_a_o(X1,sk10(sk17)) | def0(sk17) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl12), inference(resolution, [status(thm)], [p56, c3])).
cnf(p76, plain, (app_a_o(sk17,sk14(sk17,X0)) | ~app_a_o(X1,sk11(sk17,X1)) | def1(X1) | app_a_o(X1,sk10(sk17)) | def0(sk17) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl12), inference(resolution, [status(thm)], [c28, p75])).
fof(sdef18, definition, (spl18 <=> (! [X0] : (app_a_o(sk17,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17))))), introduced(definition, [new_symbols(naming, [spl18])], [avatar_definition])).
fof(sdef19, definition, (spl19 <=> (! [X0] : (~app_a_o(X0,sk11(sk17,X0)) | def1(X0) | app_a_o(X0,sk10(sk17))))), introduced(definition, [new_symbols(naming, [spl19])], [avatar_definition])).
cnf(ssp15, plain, (~spl12 | spl5 | spl18 | spl19), inference(avatar_split_clause, [status(thm)], [p76, sdef5, sdef18, sdef19])).
cnf(c7, plain, ~def2(X18) | ~app_a_o(X18,sk16(X18)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p60, plain, (app_a_o(sk17,X0) | ~thf_csk_2(sk15(sk17),X0) | ~spl14), inference(avatar_component_clause, [status(thm)], [sdef14])).
cnf(c6, plain, ~def2(X18) | thf_csk_2(sk15(X18),sk16(X18)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p79, plain, (app_a_o(sk17,sk16(sk17)) | ~def2(sk17) | ~spl14), inference(resolution, [status(thm)], [p60, c6])).
cnf(p80, plain, (~def2(sk17) | ~spl14), inference(resolution, [status(thm)], [c7, p79])).
cnf(ssp16, plain, (~spl14 | spl9), inference(avatar_split_clause, [status(thm)], [p80, sdef9])).
cnf(p66, plain, (def1(X0) | app_a_o(X0,sk10(sk17)) | app_a_o(sk17,sk11(sk17,X0)) | ~spl15), inference(avatar_component_clause, [status(thm)], [sdef15])).
cnf(c4, plain, def0(X2) | app_a_o(X2,sk1) | ~app_a_o(X14,sk11(X2,X14)) | def1(X14) | app_a_o(X14,sk10(X2)) | ~app_a_o(X18,sk14(X2,X18)) | def2(X18) | app_a_o(X18,sk10(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p83, plain, (app_a_o(sk17,sk10(sk17)) | def1(sk17) | app_a_o(sk17,sk1) | def0(sk17) | ~app_a_o(X0,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl15), inference(resolution, [status(thm)], [p66, c4])).
cnf(p84, plain, (app_a_o(sk17,sk10(sk17)) | def1(sk17) | def0(sk17) | ~app_a_o(X0,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl15), inference(resolution, [status(thm)], [c28, p83])).
fof(sdef20, definition, (spl20 <=> (app_a_o(sk17,sk10(sk17)))), introduced(definition, [new_symbols(naming, [spl20])], [avatar_definition])).
cnf(ssp17, plain, (~spl15 | spl5 | spl16 | spl20 | spl21), inference(avatar_split_clause, [status(thm)], [p84, sdef5, sdef16, sdef20, sdef21])).
cnf(p85, plain, (app_a_o(sk17,sk10(sk17)) | ~spl20), inference(avatar_component_clause, [status(thm)], [sdef20])).
cnf(c11, plain, def0(X2) | app_a_o(X2,sk1) | ~app_a_o(X2,sk10(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p90, plain, (app_a_o(sk17,sk1) | def0(sk17) | ~spl20), inference(resolution, [status(thm)], [p85, c11])).
cnf(p91, plain, (def0(sk17) | ~spl20), inference(resolution, [status(thm)], [c28, p90])).
cnf(ssp18, plain, (~spl20 | spl5), inference(avatar_split_clause, [status(thm)], [p91, sdef5])).
cnf(c12, plain, ~def0(X2) | thf_csk_1(sk0,sk3(X4)) | def3(X4) | app_a_o(X4,sk2(X2)) | thf_csk_2(sk0,sk6(X8)) | def4(X8) | app_a_o(X8,sk2(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c24, plain, app_a_o(sk17,X23) | ~thf_csk_1(sk0,X23), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p61, plain, ~def0(X0) | def3(X1) | app_a_o(X1,sk2(X0)) | thf_csk_2(sk0,sk6(X2)) | def4(X2) | app_a_o(X2,sk2(X0)) | app_a_o(sk17,sk3(X1)), inference(resolution, [status(thm)], [c12, c24])).
cnf(p100, plain, app_a_o(X0,sk2(X1)) | def3(X0) | ~def0(X1) | thf_csk_2(sk0,sk6(X0)) | def4(X0) | app_a_o(sk17,sk3(X0)), inference(factoring, [status(thm)], [p61])).
cnf(p110, plain, def3(X0) | ~def0(X0) | thf_csk_2(sk0,sk6(X0)) | def4(X0) | app_a_o(sk17,sk3(X0)), inference(resolution, [status(thm)], [p100, c22])).
cnf(c25, plain, app_a_o(sk17,X23) | ~thf_csk_2(sk0,X23), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p112, plain, ~def0(X0) | def3(X0) | def4(X0) | app_a_o(sk17,sk3(X0)) | app_a_o(sk17,sk6(X0)), inference(resolution, [status(thm)], [p110, c25])).
cnf(c14, plain, ~def0(X2) | ~app_a_o(X4,sk3(X4)) | def3(X4) | app_a_o(X4,sk2(X2)) | thf_csk_2(sk0,sk6(X8)) | def4(X8) | app_a_o(X8,sk2(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p125, plain, def3(sk17) | def4(sk17) | ~def0(sk17) | app_a_o(sk17,sk6(sk17)) | ~def0(X0) | app_a_o(sk17,sk2(X0)) | thf_csk_2(sk0,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0)), inference(resolution, [status(thm)], [p112, c14])).
fof(sdef31, definition, (spl31 <=> (app_a_o(sk17,sk6(sk17)))), introduced(definition, [new_symbols(naming, [spl31])], [avatar_definition])).
fof(sdef35, definition, (spl35 <=> (! [X0,X1] : (~def0(X0) | app_a_o(sk17,sk2(X0)) | thf_csk_2(sk0,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0))))), introduced(definition, [new_symbols(naming, [spl35])], [avatar_definition])).
cnf(ssp26, plain, (spl22 | spl28 | spl31 | spl33 | spl35), inference(avatar_split_clause, [status(thm)], [p125, sdef22, sdef28, sdef31, sdef33, sdef35])).
cnf(p126, plain, (~def0(X0) | app_a_o(sk17,sk2(X0)) | thf_csk_2(sk0,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0)) | ~spl35), inference(avatar_component_clause, [status(thm)], [sdef35])).
cnf(p131, plain, (app_a_o(sk17,sk2(X0)) | ~def0(X0) | thf_csk_2(sk0,sk6(sk17)) | def4(sk17) | ~spl35), inference(factoring, [status(thm)], [p126])).
fof(sdef27, definition, (spl27 <=> (thf_csk_2(sk0,sk6(sk17)))), introduced(definition, [new_symbols(naming, [spl27])], [avatar_definition])).
cnf(ssp28, plain, (~spl35 | spl27 | spl28 | spl37), inference(avatar_split_clause, [status(thm)], [p131, sdef27, sdef28, sdef37])).
cnf(p67, plain, (~app_a_o(X0,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl16), inference(avatar_component_clause, [status(thm)], [sdef16])).
cnf(p77, plain, (app_a_o(sk17,sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl18), inference(avatar_component_clause, [status(thm)], [sdef18])).
cnf(p137, plain, (def2(sk17) | app_a_o(sk17,sk10(sk17)) | ~spl16 | ~spl18), inference(resolution, [status(thm)], [p67, p77])).
cnf(ssp29, plain, (~spl16 | ~spl18 | spl20 | spl38), inference(avatar_split_clause, [status(thm)], [p137, sdef20, sdef38])).
cnf(p78, plain, (~app_a_o(X0,sk11(sk17,X0)) | def1(X0) | app_a_o(X0,sk10(sk17)) | ~spl19), inference(avatar_component_clause, [status(thm)], [sdef19])).
cnf(p140, plain, (def1(sk17) | app_a_o(sk17,sk10(sk17)) | ~spl15 | ~spl19), inference(resolution, [status(thm)], [p78, p66])).
cnf(ssp31, plain, (~spl15 | ~spl19 | spl20 | spl21), inference(avatar_split_clause, [status(thm)], [p140, sdef20, sdef21])).
cnf(p70, plain, (thf_csk_2(sk9(sk17),sk14(sk17,X0)) | def2(X0) | app_a_o(X0,sk10(sk17)) | ~spl17), inference(avatar_component_clause, [status(thm)], [sdef17])).
cnf(p141, plain, (def2(X0) | app_a_o(X0,sk10(sk17)) | app_a_o(sk17,sk14(sk17,X0)) | ~spl12 | ~spl17), inference(resolution, [status(thm)], [p70, p56])).
cnf(p144, plain, (app_a_o(sk17,sk10(sk17)) | def2(sk17) | ~spl12 | ~spl16 | ~spl17), inference(resolution, [status(thm)], [p141, p67])).
cnf(ssp32, plain, (~spl12 | ~spl16 | ~spl17 | spl20 | spl38), inference(avatar_split_clause, [status(thm)], [p144, sdef20, sdef38])).
cnf(p105, plain, (thf_csk_2(sk0,sk6(sk17)) | ~spl27), inference(avatar_component_clause, [status(thm)], [sdef27])).
cnf(p145, plain, (app_a_o(sk17,sk6(sk17)) | ~spl27), inference(resolution, [status(thm)], [p105, c25])).
cnf(ssp33, plain, (~spl27 | spl31), inference(avatar_split_clause, [status(thm)], [p145, sdef31])).
cnf(p115, plain, (app_a_o(sk17,sk6(sk17)) | ~spl31), inference(avatar_component_clause, [status(thm)], [sdef31])).
fof(sdef34, definition, (spl34 <=> (! [X0,X1] : (~def0(X0) | app_a_o(sk17,sk2(X0)) | ~app_a_o(X1,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0))))), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
cnf(p123, plain, (~def0(X0) | app_a_o(sk17,sk2(X0)) | ~app_a_o(X1,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0)) | ~spl34), inference(avatar_component_clause, [status(thm)], [sdef34])).
cnf(p148, plain, (app_a_o(sk17,sk2(X0)) | ~def0(X0) | def4(sk17) | ~spl31 | ~spl34), inference(resolution, [status(thm)], [p115, p123])).
cnf(ssp34, plain, (~spl31 | ~spl34 | spl28 | spl37), inference(avatar_split_clause, [status(thm)], [p148, sdef28, sdef37])).
cnf(c13, plain, ~def0(X2) | thf_csk_1(sk0,sk3(X4)) | def3(X4) | app_a_o(X4,sk2(X2)) | ~app_a_o(X8,sk6(X8)) | def4(X8) | app_a_o(X8,sk2(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p149, plain, (thf_csk_1(sk0,sk3(X0)) | def3(X0) | app_a_o(X0,sk2(X1)) | ~def0(X1) | def4(sk17) | app_a_o(sk17,sk2(X1)) | ~spl31), inference(resolution, [status(thm)], [p115, c13])).
fof(sdef39, definition, (spl39 <=> (! [X0,X1] : (thf_csk_1(sk0,sk3(X0)) | def3(X0) | app_a_o(X0,sk2(X1)) | ~def0(X1) | app_a_o(sk17,sk2(X1))))), introduced(definition, [new_symbols(naming, [spl39])], [avatar_definition])).
cnf(ssp35, plain, (~spl31 | spl28 | spl39), inference(avatar_split_clause, [status(thm)], [p149, sdef28, sdef39])).
cnf(p150, plain, (thf_csk_1(sk0,sk3(X0)) | def3(X0) | app_a_o(X0,sk2(X1)) | ~def0(X1) | app_a_o(sk17,sk2(X1)) | ~spl39), inference(avatar_component_clause, [status(thm)], [sdef39])).
cnf(p154, plain, (def3(X0) | app_a_o(X0,sk2(X1)) | ~def0(X1) | app_a_o(sk17,sk2(X1)) | app_a_o(sk17,sk3(X0)) | ~spl39), inference(resolution, [status(thm)], [p150, c24])).
cnf(p165, plain, (app_a_o(sk17,sk2(X0)) | def3(sk17) | ~def0(X0) | app_a_o(sk17,sk3(sk17)) | ~spl39), inference(factoring, [status(thm)], [p154])).
fof(sdef24, definition, (spl24 <=> (app_a_o(sk17,sk3(sk17)))), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
cnf(ssp41, plain, (~spl39 | spl22 | spl24 | spl37), inference(avatar_split_clause, [status(thm)], [p165, sdef22, sdef24, sdef37])).
cnf(p95, plain, (app_a_o(sk17,sk3(sk17)) | ~spl24), inference(avatar_component_clause, [status(thm)], [sdef24])).
cnf(c15, plain, ~def0(X2) | ~app_a_o(X4,sk3(X4)) | def3(X4) | app_a_o(X4,sk2(X2)) | ~app_a_o(X8,sk6(X8)) | def4(X8) | app_a_o(X8,sk2(X2)), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p168, plain, (~def0(X0) | def3(sk17) | app_a_o(sk17,sk2(X0)) | ~app_a_o(X1,sk6(X1)) | def4(X1) | app_a_o(X1,sk2(X0)) | ~spl24), inference(resolution, [status(thm)], [p95, c15])).
cnf(ssp42, plain, (~spl24 | spl22 | spl34), inference(avatar_split_clause, [status(thm)], [p168, sdef22, sdef34])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp2, ssp3, ssp6, ssp7, ssp9, ssp10, ssp11, ssp12, ssp13, ssp14, ssp15, ssp16, ssp17, ssp18, ssp26, ssp28, ssp29, ssp31, ssp32, ssp33, ssp34, ssp35, ssp41, ssp42, sct0, sct1, sct2, sct3, sct4, sct5])).
% SZS output end Proof for input
