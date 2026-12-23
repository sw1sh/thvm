% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(sdef2, definition, (spl2 <=> (~cA)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p4, plain, (~cA | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
fof(sdef1, definition, (spl1 <=> (cA)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p2, plain, (cA | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p5, plain, ($false | ~spl1 | ~spl2), inference(resolution, [status(thm)], [p4, p2])).
cnf(sct0, plain, (~spl1 | ~spl2), inference(avatar_contradiction_clause, [status(thm)], [p5])).
fof(sdef5, definition, (spl5 <=> (~bG0)), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p10, plain, (~bG0 | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
fof(sdef0, definition, (spl0 <=> (bG0)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p1, plain, (bG0 | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p11, plain, ($false | ~spl0 | ~spl5), inference(resolution, [status(thm)], [p10, p1])).
cnf(sct1, plain, (~spl0 | ~spl5), inference(avatar_contradiction_clause, [status(thm)], [p11])).
fof(f1, conjecture, (((bG0 & cP(tt)) | (~ (bG0) & cP(ff))) => cP(tt)), file('input', cTRIVEXT4)).
fof(f1_neg, negated_conjecture, ~((((bG0 & cP(tt)) | (~ (bG0) & cP(ff))) => cP(tt))), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, (((bG0 & cP(tt)) | (~(bG0) & cP(ff))) & ~(cP(tt))), inference(nnf_transformation, [status(thm)], [f1_neg])).
fof(f1_sk, plain, (((bG0 & cP(tt)) | (~(bG0) & cP(ff))) & ~(cP(tt))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c7, plain, ~cP(tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
fof(sdef4, definition, (spl4 <=> (cP(tt))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p9, plain, (cP(tt) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p14, plain, ($false | ~spl4), inference(resolution, [status(thm)], [c7, p9])).
cnf(sct2, plain, (~spl4), inference(avatar_contradiction_clause, [status(thm)], [p14])).
fof(f0, axiom, (bG0 <=> (cA => cA)), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f0_nnf, plain, ((~(bG0) | (~(cA) | cA)) & (bG0 | (cA & ~(cA)))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ((~(bG0) | (~(cA) | cA)) & (bG0 | (cA & ~(cA)))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c1, plain, bG0 | cA, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c1, sdef0, sdef1])).
cnf(c2, plain, bG0 | ~cA, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp1, plain, (spl0 | spl2), inference(avatar_split_clause, [status(thm)], [c2, sdef0, sdef2])).
cnf(c5, plain, cP(tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp3, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [c5, sdef4, sdef5])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp3, sct0, sct1, sct2])).
% SZS output end Proof for input
% SZS output end Proof for input
