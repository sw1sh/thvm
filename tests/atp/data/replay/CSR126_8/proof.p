% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(sdef3, definition, (spl3 <=> (~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p5, plain, (~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
fof(sdef0, definition, (spl0 <=> (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p1, plain, (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p6, plain, ($false | ~spl0 | ~spl3), inference(resolution, [status(thm)], [p5, p1])).
cnf(sct0, plain, (~spl0 | ~spl3), inference(avatar_contradiction_clause, [status(thm)], [p6])).
fof(sdef9, definition, (spl9 <=> (~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p20, plain, (~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
fof(sdef6, definition, (spl6 <=> (holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p15, plain, (holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
cnf(p21, plain, ($false | ~spl6 | ~spl9), inference(resolution, [status(thm)], [p20, p15])).
cnf(sct1, plain, (~spl6 | ~spl9), inference(avatar_contradiction_clause, [status(thm)], [p21])).
fof(sdef10, definition, (spl10 <=> (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p23, plain, (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
fof(sdef8, definition, (spl8 <=> (~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p19, plain, (~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p25, plain, ($false | ~spl8 | ~spl10), inference(resolution, [status(thm)], [p23, p19])).
cnf(sct2, plain, (~spl8 | ~spl10), inference(avatar_contradiction_clause, [status(thm)], [p25])).
fof(sdef11, definition, (spl11 <=> (~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p24, plain, (~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff) | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
fof(sdef5, definition, (spl5 <=> (holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p13, plain, (holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p26, plain, ($false | ~spl5 | ~spl11), inference(resolution, [status(thm)], [p24, p13])).
cnf(sct3, plain, (~spl5 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p26])).
fof(sdef12, definition, (spl12 <=> (~bG0(lBill_THFTYPE_i))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p28, plain, (~bG0(lBill_THFTYPE_i) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef4, definition, (spl4 <=> (! [X0] : (bG0(X0)))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p12, plain, (bG0(X0) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p29, plain, ($false | ~spl4 | ~spl12), inference(resolution, [status(thm)], [p28, p12])).
cnf(sct4, plain, (~spl4 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p29])).
fof(sdef1, definition, (spl1 <=> (! [X0] : (holdsDuring_THFTYPE_IiooI(X0,ff)))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p2, plain, (holdsDuring_THFTYPE_IiooI(X0,ff) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p32, plain, ($false | ~spl1 | ~spl11), inference(resolution, [status(thm)], [p2, p24])).
cnf(sct7, plain, (~spl1 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p32])).
fof(f1, axiom, (! [X] : (bG0(X) <=> (likes_THFTYPE_IiioI(lMary_THFTYPE_i,X) => likes_THFTYPE_IiioI(lSue_THFTYPE_i,X)))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f1_nnf, plain, ! [X] : (((~(bG0(X)) | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,X)) | likes_THFTYPE_IiioI(lSue_THFTYPE_i,X))) & (bG0(X) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,X) & ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,X)))))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ! [X] : (((~(bG0(X)) | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,X)) | likes_THFTYPE_IiioI(lSue_THFTYPE_i,X))) & (bG0(X) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,X) & ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,X)))))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c6, plain, bG0(X0) | ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,X0), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p33, plain, (bG0(lBill_THFTYPE_i) | ~spl10), inference(resolution, [status(thm)], [c6, p23])).
fof(sdef7, definition, (spl7 <=> (! [X0] : (~bG0(X0)))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p16, plain, (~bG0(X0) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(p35, plain, ($false | ~spl7 | ~spl10), inference(resolution, [status(thm)], [p33, p16])).
cnf(sct9, plain, (~spl7 | ~spl10), inference(avatar_contradiction_clause, [status(thm)], [p35])).
fof(f0, axiom, (! [T] : ((likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & holdsDuring_THFTYPE_IiooI(T,tt)) | (~ (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) & holdsDuring_THFTYPE_IiooI(T,ff)))), file('input', ax)).
fof(f0_nnf, plain, ! [T] : (((likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & holdsDuring_THFTYPE_IiooI(T,tt)) | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) & holdsDuring_THFTYPE_IiooI(T,ff)))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [T] : (((likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & holdsDuring_THFTYPE_IiooI(T,tt)) | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) & holdsDuring_THFTYPE_IiooI(T,ff)))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c1, plain, likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | holdsDuring_THFTYPE_IiooI(X0,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c1, sdef0, sdef1])).
fof(f2, axiom, (! [X] : ((bG0(X) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (bG0(X)) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), file('input', ax_001)).
fof(f2_nnf, plain, ! [X] : (((bG0(X) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~(bG0(X)) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ! [X] : (((bG0(X) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~(bG0(X)) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c8, plain, bG0(X0) | holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp2, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [c8, sdef4, sdef5])).
cnf(c9, plain, holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt) | ~bG0(X0), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp3, plain, (spl6 | spl7), inference(avatar_split_clause, [status(thm)], [c9, sdef6, sdef7])).
cnf(c10, plain, holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt) | holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp4, plain, (spl5 | spl6), inference(avatar_split_clause, [status(thm)], [c10, sdef5, sdef6])).
fof(f3, conjecture, ((likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), file('input', con)).
fof(f3_neg, negated_conjecture, ~(((likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(negated_conjecture, [status(cth)], [f3])).
fof(f3_nnf, plain, ((~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))) & (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(nnf_transformation, [status(thm)], [f3_neg])).
fof(f3_sk, plain, ((~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))) & (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c11, plain, ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp5, plain, (spl8 | spl9), inference(avatar_split_clause, [status(thm)], [c11, sdef8, sdef9])).
cnf(c12, plain, likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp6, plain, (spl10 | spl11), inference(avatar_split_clause, [status(thm)], [c12, sdef10, sdef11])).
cnf(c4, plain, ~bG0(X0) | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,X0) | likes_THFTYPE_IiioI(lSue_THFTYPE_i,X0), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p27, plain, (~bG0(lBill_THFTYPE_i) | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~spl8), inference(resolution, [status(thm)], [c4, p19])).
cnf(ssp7, plain, (~spl8 | spl3 | spl12), inference(avatar_split_clause, [status(thm)], [p27, sdef3, sdef12])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp2, ssp3, ssp4, ssp5, ssp6, ssp7, sct0, sct1, sct2, sct3, sct4, sct7, sct9])).
% SZS output end Proof for input
% SZS output end Proof for input
