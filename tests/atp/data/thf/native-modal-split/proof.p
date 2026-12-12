% SZS output start Proof for input
fof(sdef4, definition, (spl4 <=> (~def0)), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p11, plain, (~def0 | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
fof(sdef0, definition, (spl0 <=> (def0)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p4, plain, (def0 | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p13, plain, ($false | ~spl0 | ~spl4), inference(resolution, [status(thm)], [p11, p4])).
cnf(sct0, plain, (~spl0 | ~spl4), inference(avatar_contradiction_clause, [status(thm)], [p13])).
fof(sdef7, definition, (spl7 <=> (~q(sk2))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p17, plain, (~q(sk2) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
fof(sdef5, definition, (spl5 <=> (! [X0] : (~rel_d(sk1,X0) | p(X0)))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p12, plain, (~rel_d(sk1,X0) | p(X0) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
fof(f1, conjecture, (! [W] : (~ ((! [V] : (~ (rel_d(W,V)) | ~ ((~ ((~ (p(V)) | q(V))) | ~ ((~ (q(V)) | p(V)))))))) | ~ ((~ ((~ ((! [V1] : (~ (rel_d(W,V1)) | p(V1)))) | (! [V2] : (~ (rel_d(W,V2)) | q(V2))))) | ~ ((~ ((! [V3] : (~ (rel_d(W,V3)) | q(V3)))) | (! [V4] : (~ (rel_d(W,V4)) | p(V4))))))))), file('input', prove), [definition_unfolding([mvalid, mimplies, mor, mnot, mbox_d, mequiv, mand])]).
fof(f1_neg, negated_conjecture, ~((! [W] : (~ ((! [V] : (~ (rel_d(W,V)) | ~ ((~ ((~ (p(V)) | q(V))) | ~ ((~ (q(V)) | p(V)))))))) | ~ ((~ ((~ ((! [V1] : (~ (rel_d(W,V1)) | p(V1)))) | (! [V2] : (~ (rel_d(W,V2)) | q(V2))))) | ~ ((~ ((! [V3] : (~ (rel_d(W,V3)) | q(V3)))) | (! [V4] : (~ (rel_d(W,V4)) | p(V4)))))))))), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, ? [W] : ((! [V] : ((~(rel_d(W,V)) | ((~(p(V)) | q(V)) & (~(q(V)) | p(V))))) & ((! [V1] : ((~(rel_d(W,V1)) | p(V1))) & ? [V2] : ((rel_d(W,V2) & ~(q(V2))))) | (! [V3] : ((~(rel_d(W,V3)) | q(V3))) & ? [V4] : ((rel_d(W,V4) & ~(p(V4)))))))), inference(nnf_transformation, [status(thm)], [f1_neg])).
fof(f1_sk, plain, ! [V,V1,V3] : (((~(rel_d(sk1,V)) | ((~(p(V)) | q(V)) & (~(q(V)) | p(V)))) & (((~(rel_d(sk1,V1)) | p(V1)) & (rel_d(sk1,sk2) & ~(q(sk2)))) | ((~(rel_d(sk1,V3)) | q(V3)) & (rel_d(sk1,sk3) & ~(p(sk3))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1,sk2,sk3])], [f1_nnf])).
cnf(c1, plain, ~rel_d(sk1,X1) | ~p(X1) | q(X1), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p19, plain, (~rel_d(sk1,X0) | q(X0) | ~spl5), inference(resolution, [status(thm)], [p12, c1])).
fof(sdef6, definition, (spl6 <=> (rel_d(sk1,sk2))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p15, plain, (rel_d(sk1,sk2) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
cnf(p20, plain, (q(sk2) | ~spl5 | ~spl6), inference(resolution, [status(thm)], [p19, p15])).
cnf(p23, plain, ($false | ~spl5 | ~spl6 | ~spl7), inference(resolution, [status(thm)], [p17, p20])).
cnf(sct1, plain, (~spl5 | ~spl6 | ~spl7), inference(avatar_contradiction_clause, [status(thm)], [p23])).
fof(sdef3, definition, (spl3 <=> (~p(sk3))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p9, plain, (~p(sk3) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
fof(sdef1, definition, (spl1 <=> (! [X0] : (~rel_d(sk1,X0) | q(X0)))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p5, plain, (~rel_d(sk1,X0) | q(X0) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(c2, plain, ~rel_d(sk1,X1) | ~q(X1) | p(X1), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p31, plain, (~rel_d(sk1,X0) | p(X0) | ~spl1), inference(resolution, [status(thm)], [p5, c2])).
fof(sdef2, definition, (spl2 <=> (rel_d(sk1,sk3))), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p7, plain, (rel_d(sk1,sk3) | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
cnf(p33, plain, (p(sk3) | ~spl1 | ~spl2), inference(resolution, [status(thm)], [p31, p7])).
cnf(p35, plain, ($false | ~spl1 | ~spl2 | ~spl3), inference(resolution, [status(thm)], [p9, p33])).
cnf(sct4, plain, (~spl1 | ~spl2 | ~spl3), inference(avatar_contradiction_clause, [status(thm)], [p35])).
cnf(c3, plain, def0 | ~rel_d(sk1,X4) | q(X4), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f1_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c3, sdef0, sdef1])).
cnf(c4, plain, def0 | rel_d(sk1,sk3), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp1, plain, (spl0 | spl2), inference(avatar_split_clause, [status(thm)], [c4, sdef0, sdef2])).
cnf(c5, plain, def0 | ~p(sk3), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp2, plain, (spl0 | spl3), inference(avatar_split_clause, [status(thm)], [c5, sdef0, sdef3])).
cnf(c6, plain, ~def0 | ~rel_d(sk1,X2) | p(X2), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp3, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [c6, sdef4, sdef5])).
cnf(c7, plain, ~def0 | rel_d(sk1,sk2), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp4, plain, (spl4 | spl6), inference(avatar_split_clause, [status(thm)], [c7, sdef4, sdef6])).
cnf(c8, plain, ~def0 | ~q(sk2), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp5, plain, (spl4 | spl7), inference(avatar_split_clause, [status(thm)], [c8, sdef4, sdef7])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, ssp3, ssp4, ssp5, sct0, sct1, sct4])).
% SZS output end Proof for input
