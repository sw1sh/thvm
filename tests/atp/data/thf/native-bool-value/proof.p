% SZS output start Proof for input
fof(sdef3, definition, (spl3 <=> (bG0)), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p41, plain, (bG0 | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
fof(sdef0, definition, (spl0 <=> (~bG0)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p36, plain, (~bG0 | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p44, plain, ($false | ~spl0 | ~spl3), inference(resolution, [status(thm)], [p41, p36])).
cnf(sct0, plain, (~spl0 | ~spl3), inference(avatar_contradiction_clause, [status(thm)], [p44])).
fof(sdef11, definition, (spl11 <=> (~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt))), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p197, plain, (~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt) | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
fof(sdef7, definition, (spl7 <=> (app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p50, plain, (app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(p198, plain, ($false | ~spl7 | ~spl11), inference(resolution, [status(thm)], [p197, p50])).
cnf(sct4, plain, (~spl7 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p198])).
fof(sdef13, definition, (spl13 <=> (~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))), introduced(definition, [new_symbols(naming, [spl13])], [avatar_definition])).
cnf(p201, plain, (~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff) | ~spl13), inference(avatar_component_clause, [status(thm)], [sdef13])).
fof(sdef6, definition, (spl6 <=> (app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p48, plain, (app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
cnf(p202, plain, ($false | ~spl6 | ~spl13), inference(resolution, [status(thm)], [p201, p48])).
cnf(sct5, plain, (~spl6 | ~spl13), inference(avatar_contradiction_clause, [status(thm)], [p202])).
fof(sdef12, definition, (spl12 <=> (! [X0] : (likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i)))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p200, plain, (likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef4, definition, (spl4 <=> (~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p42, plain, (~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p313, plain, ($false | ~spl4 | ~spl12), inference(resolution, [status(thm)], [p200, p42])).
cnf(sct7, plain, (~spl4 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p313])).
fof(sdef5, definition, (spl5 <=> (~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p43, plain, (~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p314, plain, ($false | ~spl5 | ~spl12), inference(resolution, [status(thm)], [p200, p43])).
cnf(sct8, plain, (~spl5 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p314])).
fof(sdef10, definition, (spl10 <=> (! [X0] : (~likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i)))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p196, plain, (~likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
fof(sdef1, definition, (spl1 <=> (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p37, plain, (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p315, plain, ($false | ~spl1 | ~spl10), inference(resolution, [status(thm)], [p196, p37])).
cnf(sct9, plain, (~spl1 | ~spl10), inference(avatar_contradiction_clause, [status(thm)], [p315])).
fof(f25, axiom, (bG0 <=> (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f25_nnf, plain, ((~(bG0) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))) & (bG0 | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))))), inference(nnf_transformation, [status(thm)], [f25])).
fof(f25_sk, plain, ((~(bG0) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))) & (bG0 | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))))), inference(skolemisation, [status(esa)], [f25_nnf])).
cnf(c35, plain, ~bG0 | likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c35, sdef0, sdef1])).
cnf(c37, plain, bG0 | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp2, plain, (spl3 | spl4 | spl5), inference(avatar_split_clause, [status(thm)], [c37, sdef3, sdef4, sdef5])).
fof(f26, axiom, ((bG0 & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt)) | (~ (bG0) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))), file('input', ax26)).
fof(f26_nnf, plain, ((bG0 & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt)) | (~(bG0) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))), inference(nnf_transformation, [status(thm)], [f26])).
fof(f26_sk, plain, ((bG0 & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt)) | (~(bG0) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))), inference(skolemisation, [status(esa)], [f26_nnf])).
cnf(c39, plain, bG0 | app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff), inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp3, plain, (spl3 | spl6), inference(avatar_split_clause, [status(thm)], [c39, sdef3, sdef6])).
cnf(c40, plain, app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp4, plain, (spl0 | spl7), inference(avatar_split_clause, [status(thm)], [c40, sdef0, sdef7])).
fof(f191, conjecture, (? [Y2] : ((likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt)) | (~ (likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i)) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff)))), file('input', con)).
fof(f191_neg, negated_conjecture, ~((? [Y2] : ((likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt)) | (~ (likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i)) & app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))))), inference(negated_conjecture, [status(cth)], [f191])).
fof(f191_nnf, plain, ! [Y2] : (((~(likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i)) | ~(app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt))) & (likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i) | ~(app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))))), inference(nnf_transformation, [status(thm)], [f191_neg])).
fof(f191_sk, plain, ! [Y2] : (((~(likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i)) | ~(app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt))) & (likes_THFTYPE_IiioI(Y2,lBill_THFTYPE_i) | ~(app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff))))), inference(skolemisation, [status(esa)], [f191_nnf])).
cnf(c219, plain, ~likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i) | ~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),tt), inference(cnf_transformation, [status(esa)], [f191_sk])).
cnf(ssp11, plain, (spl10 | spl11), inference(avatar_split_clause, [status(thm)], [c219, sdef10, sdef11])).
cnf(c220, plain, likes_THFTYPE_IiioI(X0,lBill_THFTYPE_i) | ~app_o_o(app_i_o_o(holdsDuring_THFTYPE_IiooI,app_i_i(lYearFn_THFTYPE_IiiI,n2009_THFTYPE_i)),ff), inference(cnf_transformation, [status(esa)], [f191_sk])).
cnf(ssp12, plain, (spl12 | spl13), inference(avatar_split_clause, [status(thm)], [c220, sdef12, sdef13])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp2, ssp3, ssp4, ssp11, ssp12, sct0, sct4, sct5, sct7, sct8, sct9])).
% SZS output end Proof for input
