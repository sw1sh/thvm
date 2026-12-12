% SZS output start Proof for input
fof(sdef2, definition, (spl2 <=> (a)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p4, plain, (a | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
fof(sdef0, definition, (spl0 <=> (~a)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p1, plain, (~a | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p6, plain, ($false | ~spl0 | ~spl2), inference(resolution, [status(thm)], [p4, p1])).
cnf(sct0, plain, (~spl0 | ~spl2), inference(avatar_contradiction_clause, [status(thm)], [p6])).
fof(sdef3, definition, (spl3 <=> (~b)), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p5, plain, (~b | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
fof(sdef1, definition, (spl1 <=> (b)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p2, plain, (b | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p7, plain, ($false | ~spl1 | ~spl3), inference(resolution, [status(thm)], [p5, p2])).
cnf(sct1, plain, (~spl1 | ~spl3), inference(avatar_contradiction_clause, [status(thm)], [p7])).
fof(sdef6, definition, (spl6 <=> (~cP(tt))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p14, plain, (~cP(tt) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
fof(sdef5, definition, (spl5 <=> (cP(tt))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p11, plain, (cP(tt) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p15, plain, ($false | ~spl5 | ~spl6), inference(resolution, [status(thm)], [p14, p11])).
cnf(sct2, plain, (~spl5 | ~spl6), inference(avatar_contradiction_clause, [status(thm)], [p15])).
fof(sdef7, definition, (spl7 <=> (~cP(ff))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p17, plain, (~cP(ff) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
fof(sdef4, definition, (spl4 <=> (cP(ff))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p9, plain, (cP(ff) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p18, plain, ($false | ~spl4 | ~spl7), inference(resolution, [status(thm)], [p17, p9])).
cnf(sct3, plain, (~spl4 | ~spl7), inference(avatar_contradiction_clause, [status(thm)], [p18])).
fof(f0, conjecture, (((a <=> b) & ((a & cP(tt)) | (~ (a) & cP(ff)))) => ((b & cP(tt)) | (~ (b) & cP(ff)))), file('input', cTRIVEXT1)).
fof(f0_neg, negated_conjecture, ~((((a <=> b) & ((a & cP(tt)) | (~ (a) & cP(ff)))) => ((b & cP(tt)) | (~ (b) & cP(ff))))), inference(negated_conjecture, [status(cth)], [f0])).
fof(f0_nnf, plain, ((((~(a) | b) & (a | ~(b))) & ((a & cP(tt)) | (~(a) & cP(ff)))) & ((~(b) | ~(cP(tt))) & (b | ~(cP(ff))))), inference(nnf_transformation, [status(thm)], [f0_neg])).
fof(f0_sk, plain, ((((~(a) | b) & (a | ~(b))) & ((a & cP(tt)) | (~(a) & cP(ff)))) & ((~(b) | ~(cP(tt))) & (b | ~(cP(ff))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, ~a | b, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c0, sdef0, sdef1])).
cnf(c1, plain, a | ~b, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp1, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [c1, sdef2, sdef3])).
cnf(c3, plain, a | cP(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp2, plain, (spl2 | spl4), inference(avatar_split_clause, [status(thm)], [c3, sdef2, sdef4])).
cnf(c4, plain, cP(tt) | ~a, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp3, plain, (spl0 | spl5), inference(avatar_split_clause, [status(thm)], [c4, sdef0, sdef5])).
cnf(c6, plain, ~b | ~cP(tt), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp5, plain, (spl3 | spl6), inference(avatar_split_clause, [status(thm)], [c6, sdef3, sdef6])).
cnf(c7, plain, b | ~cP(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp6, plain, (spl1 | spl7), inference(avatar_split_clause, [status(thm)], [c7, sdef1, sdef7])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, ssp3, ssp5, ssp6, sct0, sct1, sct2, sct3])).
% SZS output end Proof for input
