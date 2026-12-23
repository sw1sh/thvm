% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_guard_0,type,spl2:$o).
tff(proof_guard_2,type,spl0:$o).
tff(proof_guard_6,type,spl3:$o).
tff(proof_guard_10,type,spl4:$o).
tff(proof_guard_12,type,spl1:$o).
tff(sdef2, definition, (spl2 <=> says(peter,tt)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
tff(p4, plain, (says(peter,tt) | ~ (spl2)), inference(avatar_component_clause, [status(thm)], [sdef2])).
tff(sdef0, definition, (spl0 <=> ~ (says(peter,tt))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
tff(p1, plain, (~ (says(peter,tt)) | ~ (spl0)), inference(avatar_component_clause, [status(thm)], [sdef0])).
tff(p6, plain, (~ (spl0) | ~ (spl2)), inference(resolution, [status(thm)], [p4, p1])).
tff(sct0, plain, (~ (spl0) | ~ (spl2)), inference(avatar_contradiction_clause, [status(thm)], [p6])).
tff(sdef3, definition, (spl3 <=> says(peter,tt)), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
tff(p5, plain, (says(peter,tt) | ~ (spl3)), inference(avatar_component_clause, [status(thm)], [sdef3])).
tff(p7, plain, (~ (spl0) | ~ (spl3)), inference(resolution, [status(thm)], [p5, p1])).
tff(sct1, plain, (~ (spl0) | ~ (spl3)), inference(avatar_contradiction_clause, [status(thm)], [p7])).
tff(sdef4, definition, (spl4 <=> ~ (says(peter,ff))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
tff(p10, plain, (~ (says(peter,ff)) | ~ (spl4)), inference(avatar_component_clause, [status(thm)], [sdef4])).
tff(sdef1, definition, (spl1 <=> says(peter,ff)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
tff(p2, plain, (says(peter,ff) | ~ (spl1)), inference(avatar_component_clause, [status(thm)], [sdef1])).
tff(p11, plain, (~ (spl1) | ~ (spl4)), inference(resolution, [status(thm)], [p10, p2])).
tff(sct2, plain, (~ (spl1) | ~ (spl4)), inference(avatar_contradiction_clause, [status(thm)], [p11])).
tff(f0, axiom, ((~ (says(peter,tt)) & says(peter,tt)) | (says(peter,tt) & says(peter,ff))), file('input', ax1)).
tff(c1, plain, (~ (says(peter,tt)) | says(peter,ff)), inference(cnf_transformation, [status(thm)], [f0])).
tff(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c1, sdef0, sdef1])).
tff(c2, plain, (says(peter,tt) | says(peter,tt)), inference(cnf_transformation, [status(thm)], [f0])).
tff(ssp1, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [c2, sdef2, sdef3])).
tff(f1, conjecture, (says(peter,ff) & says(peter,tt)), file('input', thm)).
tff(f1_neg, negated_conjecture, ~ ((says(peter,ff) & says(peter,tt))), inference(negated_conjecture, [status(cth)], [f1])).
tff(f1_nnf, plain, (~ (says(peter,ff)) | ~ (says(peter,tt))), inference(nnf_transformation, [status(thm)], [f1_neg])).
tff(f1_sk, plain, (~ (says(peter,ff)) | ~ (says(peter,tt))), inference(skolemisation, [status(esa)], [f1_nnf])).
tff(c4, plain, (~ (says(peter,ff)) | ~ (says(peter,tt))), inference(cnf_transformation, [status(esa)], [f1_sk])).
tff(ssp3, plain, (spl0 | spl4), inference(avatar_split_clause, [status(thm)], [c4, sdef0, sdef4])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp3, sct0, sct1, sct2])).
% SZS output end Proof for input
% SZS output end Proof for input
