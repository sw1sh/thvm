% SZS output start Proof for input
fof(sdef12, definition, (spl12 <=> (paid(mactual))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p27, plain, (paid(mactual) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef0, definition, (spl0 <=> (~paid(mactual))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p5, plain, (~paid(mactual) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p29, plain, ($false | ~spl0 | ~spl12), inference(resolution, [status(thm)], [p27, p5])).
cnf(sct1, plain, (~spl0 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p29])).
fof(sdef13, definition, (spl13 <=> (~charge(sk2))), introduced(definition, [new_symbols(naming, [spl13])], [avatar_definition])).
cnf(p32, plain, (~charge(sk2) | ~spl13), inference(avatar_component_clause, [status(thm)], [sdef13])).
fof(f10, conjecture, (~ ((charge(mactual) => (called(mactual) & ~ (paid(mactual))))) => (! [V14] : (mrel('#u',mactual,V14) => ~ ((charge(V14) => (called(V14) & ~ (paid(V14)))))))), file('input', requirement_1), [definition_unfolding([mlocal_def, mimplies_def, mnot_def, mand_def, mbox_def])]).
fof(f10_neg, negated_conjecture, ~((~ ((charge(mactual) => (called(mactual) & ~ (paid(mactual))))) => (! [V14] : (mrel('#u',mactual,V14) => ~ ((charge(V14) => (called(V14) & ~ (paid(V14))))))))), inference(negated_conjecture, [status(cth)], [f10])).
fof(f10_nnf, plain, ((charge(mactual) & (~(called(mactual)) | paid(mactual))) & ? [V14] : ((mrel('#u',mactual,V14) & (~(charge(V14)) | (called(V14) & ~(paid(V14))))))), inference(nnf_transformation, [status(thm)], [f10_neg])).
fof(f10_sk, plain, ((charge(mactual) & (~(called(mactual)) | paid(mactual))) & (mrel('#u',mactual,sk2) & (~(charge(sk2)) | (called(sk2) & ~(paid(sk2)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk2])], [f10_nnf])).
cnf(c15, plain, mrel('#u',mactual,sk2), inference(cnf_transformation, [status(esa)], [f10_sk])).
fof(f5, axiom, (charge(mactual) => ((! [V2] : (mrel('#u',mactual,V2) => charge(V2))) & (! [V3] : (mrel('#c',mactual,V3) => charge(V3))))), file('input', axiom_charge_u), [definition_unfolding([mlocal_def, mimplies_def, mand_def, mbox_def])]).
fof(f5_nnf, plain, (~(charge(mactual)) | (! [V2] : ((~(mrel('#u',mactual,V2)) | charge(V2))) & ! [V3] : ((~(mrel('#c',mactual,V3)) | charge(V3))))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ! [V2,V3] : ((~(charge(mactual)) | ((~(mrel('#u',mactual,V2)) | charge(V2)) & (~(mrel('#c',mactual,V3)) | charge(V3))))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c5, plain, ~charge(mactual) | ~mrel('#u',mactual,X0) | charge(X0), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(c13, plain, charge(mactual), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p36, plain, ~mrel('#u',mactual,X0) | charge(X0), inference(resolution, [status(thm)], [c5, c13])).
cnf(p40, plain, charge(sk2), inference(resolution, [status(thm)], [c15, p36])).
cnf(p41, plain, ($false | ~spl13), inference(resolution, [status(thm)], [p32, p40])).
cnf(sct3, plain, (~spl13), inference(avatar_contradiction_clause, [status(thm)], [p41])).
fof(sdef15, definition, (spl15 <=> (~paid(sk2))), introduced(definition, [new_symbols(naming, [spl15])], [avatar_definition])).
cnf(p35, plain, (~paid(sk2) | ~spl15), inference(avatar_component_clause, [status(thm)], [sdef15])).
fof(sdef8, definition, (spl8 <=> (! [X0] : (~mrel('#u',mactual,X0) | paid(X0)))), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p20, plain, (~mrel('#u',mactual,X0) | paid(X0) | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p44, plain, (paid(sk2) | ~spl8), inference(resolution, [status(thm)], [p20, c15])).
cnf(p46, plain, ($false | ~spl8 | ~spl15), inference(resolution, [status(thm)], [p35, p44])).
cnf(sct4, plain, (~spl8 | ~spl15), inference(avatar_contradiction_clause, [status(thm)], [p46])).
fof(sdef16, definition, (spl16 <=> (~called(sk2))), introduced(definition, [new_symbols(naming, [spl16])], [avatar_definition])).
cnf(p58, plain, (~called(sk2) | ~spl16), inference(avatar_component_clause, [status(thm)], [sdef16])).
fof(sdef14, definition, (spl14 <=> (called(sk2))), introduced(definition, [new_symbols(naming, [spl14])], [avatar_definition])).
cnf(p33, plain, (called(sk2) | ~spl14), inference(avatar_component_clause, [status(thm)], [sdef14])).
cnf(p60, plain, ($false | ~spl14 | ~spl16), inference(resolution, [status(thm)], [p58, p33])).
cnf(sct5, plain, (~spl14 | ~spl16), inference(avatar_contradiction_clause, [status(thm)], [p60])).
fof(sdef11, definition, (spl11 <=> (~called(mactual))), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p26, plain, (~called(mactual) | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
fof(sdef5, definition, (spl5 <=> (! [X0] : (~mrel('#c',mactual,X0) | called(X0)))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p15, plain, (~mrel('#c',mactual,X0) | called(X0) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
fof(f0, axiom, (! [W] : mrel('#c',W,W)), file('input', 'mrel_#c_reflexive')).
fof(f0_nnf, plain, ! [W] : (mrel('#c',W,W)), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [W] : (mrel('#c',W,W)), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, mrel('#c',X0,X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p43, plain, (called(mactual) | ~spl5), inference(resolution, [status(thm)], [p15, c0])).
cnf(p74, plain, ($false | ~spl5 | ~spl11), inference(resolution, [status(thm)], [p26, p43])).
cnf(sct6, plain, (~spl5 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p74])).
fof(sdef7, definition, (spl7 <=> (! [X0] : (~mrel('#u',mactual,X0) | ~called(sk0(X0))))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p18, plain, (~mrel('#u',mactual,X0) | ~called(sk0(X0)) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(p75, plain, (~called(sk0(sk2)) | ~spl7), inference(resolution, [status(thm)], [p18, c15])).
fof(sdef6, definition, (spl6 <=> (! [X0] : (~mrel('#u',mactual,X0) | mrel('#c',X0,sk0(X0))))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p16, plain, (~mrel('#u',mactual,X0) | mrel('#c',X0,sk0(X0)) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
fof(sdef17, definition, (spl17 <=> (! [X0] : (~mrel('#c',sk2,X0) | called(X0)))), introduced(definition, [new_symbols(naming, [spl17])], [avatar_definition])).
cnf(p59, plain, (~mrel('#c',sk2,X0) | called(X0) | ~spl17), inference(avatar_component_clause, [status(thm)], [sdef17])).
cnf(p90, plain, (~mrel('#u',mactual,sk2) | called(sk0(sk2)) | ~spl6 | ~spl17), inference(resolution, [status(thm)], [p16, p59])).
cnf(p91, plain, (called(sk0(sk2)) | ~spl6 | ~spl17), inference(resolution, [status(thm)], [c15, p90])).
cnf(p93, plain, ($false | ~spl6 | ~spl7 | ~spl17), inference(resolution, [status(thm)], [p75, p91])).
cnf(sct7, plain, (~spl6 | ~spl7 | ~spl17), inference(avatar_contradiction_clause, [status(thm)], [p93])).
fof(f8, axiom, (~ ((! [V8] : (mrel('#c',mactual,V8) => called(V8)))) => (! [V9] : (mrel('#u',mactual,V9) => ~ ((! [V10] : (mrel('#c',V9,V10) => called(V10))))))), file('input', axiom_3), [definition_unfolding([mlocal_def, mimplies_def, mnot_def, mbox_def])]).
fof(f8_nnf, plain, (! [V8] : ((~(mrel('#c',mactual,V8)) | called(V8))) | ! [V9] : ((~(mrel('#u',mactual,V9)) | ? [V10] : ((mrel('#c',V9,V10) & ~(called(V10))))))), inference(nnf_transformation, [status(thm)], [f8])).
fof(f8_sk, plain, ! [V8,V9] : (((~(mrel('#c',mactual,V8)) | called(V8)) | (~(mrel('#u',mactual,V9)) | (mrel('#c',V9,sk0(V9)) & ~(called(sk0(V9))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f8_nnf])).
cnf(c9, plain, ~mrel('#c',mactual,X0) | called(X0) | ~mrel('#u',mactual,X1) | mrel('#c',X1,sk0(X1)), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp3, plain, (spl5 | spl6), inference(avatar_split_clause, [status(thm)], [c9, sdef5, sdef6])).
cnf(c10, plain, ~mrel('#c',mactual,X0) | called(X0) | ~mrel('#u',mactual,X1) | ~called(sk0(X1)), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp4, plain, (spl5 | spl7), inference(avatar_split_clause, [status(thm)], [c10, sdef5, sdef7])).
cnf(c14, plain, ~called(mactual) | paid(mactual), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp7, plain, (spl11 | spl12), inference(avatar_split_clause, [status(thm)], [c14, sdef11, sdef12])).
cnf(c16, plain, ~charge(sk2) | called(sk2), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp8, plain, (spl13 | spl14), inference(avatar_split_clause, [status(thm)], [c16, sdef13, sdef14])).
cnf(c17, plain, ~charge(sk2) | ~paid(sk2), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp9, plain, (spl13 | spl15), inference(avatar_split_clause, [status(thm)], [c17, sdef13, sdef15])).
fof(f6, axiom, (! [V4] : (mrel('#u',mactual,V4) => (called(V4) => (! [V5] : (mrel('#c',V4,V5) => called(V5)))))), file('input', axiom_1), [definition_unfolding([mlocal_def, mbox_def, mimplies_def])]).
fof(f6_nnf, plain, ! [V4] : ((~(mrel('#u',mactual,V4)) | (~(called(V4)) | ! [V5] : ((~(mrel('#c',V4,V5)) | called(V5)))))), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ! [V4,V5] : ((~(mrel('#u',mactual,V4)) | (~(called(V4)) | (~(mrel('#c',V4,V5)) | called(V5))))), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c7, plain, ~mrel('#u',mactual,X0) | ~called(X0) | ~mrel('#c',X0,X1) | called(X1), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p57, plain, ~called(sk2) | ~mrel('#c',sk2,X0) | called(X0), inference(resolution, [status(thm)], [c7, c15])).
cnf(ssp10, plain, (spl16 | spl17), inference(avatar_split_clause, [status(thm)], [p57, sdef16, sdef17])).
fof(f7, axiom, (! [V6] : (mrel('#c',mactual,V6) => (paid(V6) => (! [V7] : (mrel('#u',V6,V7) => paid(V7)))))), file('input', axiom_2), [definition_unfolding([mlocal_def, mbox_def, mimplies_def])]).
fof(f7_nnf, plain, ! [V6] : ((~(mrel('#c',mactual,V6)) | (~(paid(V6)) | ! [V7] : ((~(mrel('#u',V6,V7)) | paid(V7)))))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ! [V6,V7] : ((~(mrel('#c',mactual,V6)) | (~(paid(V6)) | (~(mrel('#u',V6,V7)) | paid(V7))))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c8, plain, ~mrel('#c',mactual,X0) | ~paid(X0) | ~mrel('#u',X0,X1) | paid(X1), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p67, plain, ~paid(mactual) | ~mrel('#u',mactual,X0) | paid(X0), inference(resolution, [status(thm)], [c8, c0])).
cnf(ssp13, plain, (spl0 | spl8), inference(avatar_split_clause, [status(thm)], [p67, sdef0, sdef8])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp3, ssp4, ssp7, ssp8, ssp9, ssp10, ssp13, sct1, sct3, sct4, sct5, sct6, sct7])).
% SZS output end Proof for input
