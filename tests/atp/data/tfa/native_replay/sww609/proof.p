% SZS output start Proof for input
fof(sdef0, definition, (spl0 <=> (~int_less(sk0,int_0))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p25, plain, (~int_less(sk0,int_0) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
fof(sdef1, definition, (spl1 <=> (int_less(sk0,int_0))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p24, plain, (int_less(sk0,int_0) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p26, plain, ($false | ~spl0 | ~spl1), inference(resolution, [status(thm)], [p25, p24])).
cnf(sct0, plain, (~spl0 | ~spl1), inference(avatar_contradiction_clause, [status(thm)], [p26])).
fof(sdef8, definition, (spl8 <=> (int_less(int_0,sk2))), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p41, plain, (int_less(int_0,sk2) | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
fof(sdef9, definition, (spl9 <=> (~int_less(int_0,sk2))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p40, plain, (~int_less(int_0,sk2) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
cnf(p42, plain, ($false | ~spl8 | ~spl9), inference(resolution, [status(thm)], [p41, p40])).
cnf(sct4, plain, (~spl8 | ~spl9), inference(avatar_contradiction_clause, [status(thm)], [p42])).
cnf(p259, plain, ~int_less(sk2,int_0) | ~int_less(int_0,sk2), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(sdef97, definition, (spl97 <=> (int_less(sk2,int_0))), introduced(definition, [new_symbols(naming, [spl97])], [avatar_definition])).
cnf(p242, plain, (int_less(sk2,int_0) | ~spl97), inference(avatar_component_clause, [status(thm)], [sdef97])).
cnf(p260, plain, (~int_less(int_0,sk2) | ~spl97), inference(resolution, [status(thm)], [p259, p242])).
cnf(p261, plain, ($false | ~spl8 | ~spl97), inference(resolution, [status(thm)], [p260, p41])).
cnf(sct48, plain, (~spl8 | ~spl97), inference(avatar_contradiction_clause, [status(thm)], [p261])).
cnf(p265, plain, int_sum(sF0,sk2) != sF1 | ~int_less(int_0,sk2) | ~int_less(sF1,int_0) | int_less(sF0,int_0), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(sdef26, definition, (spl26 <=> (int_sum(sF0,sk2) = sF1)), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
cnf(p77, plain, (int_sum(sF0,sk2) = sF1 | ~spl26), inference(avatar_component_clause, [status(thm)], [sdef26])).
cnf(p266, plain, (~int_less(int_0,sk2) | ~int_less(sF1,int_0) | int_less(sF0,int_0) | ~spl26), inference(resolution, [status(thm)], [p265, p77])).
fof(f18, conjecture, (! [X] : (~ (int_less(X,int_0)) => (X != int_0 => (~ (~ (int_less(int_3,X))) => (! [Z,Y] : ((int_less(int_0,Z) & (int_less(int_0,Y) & (Z = div1(int_sum(div1(X,Y),Y),int_2) & (int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1))) & int_less(X,int_sum(int_product(int_2,Z),int_sum(int_product(Z,Z),int_1))))))) => (~ (int_less(Z,Y)) => (~ (int_less(X,int_product(Y,Y))) & int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1))))))))))), inference(theory_normalization, [status(thm)], [file('input', wP_parameter_sqrt)])).
fof(f18_neg, negated_conjecture, ~((! [X] : (~ (int_less(X,int_0)) => (X != int_0 => (~ (~ (int_less(int_3,X))) => (! [Z,Y] : ((int_less(int_0,Z) & (int_less(int_0,Y) & (Z = div1(int_sum(div1(X,Y),Y),int_2) & (int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1))) & int_less(X,int_sum(int_product(int_2,Z),int_sum(int_product(Z,Z),int_1))))))) => (~ (int_less(Z,Y)) => (~ (int_less(X,int_product(Y,Y))) & int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1)))))))))))), inference(negated_conjecture, [status(cth)], [f18])).
fof(f18_nnf, plain, ? [X] : ((~(int_less(X,int_0)) & (X != int_0 & (int_less(int_3,X) & ? [Z,Y] : (((int_less(int_0,Z) & (int_less(int_0,Y) & (Z = div1(int_sum(div1(X,Y),Y),int_2) & (int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1))) & int_less(X,int_sum(int_product(int_2,Z),int_sum(int_product(Z,Z),int_1))))))) & (~(int_less(Z,Y)) & (int_less(X,int_product(Y,Y)) | ~(int_less(X,int_sum(int_product(int_2,Y),int_sum(int_product(Y,Y),int_1)))))))))))), inference(nnf_transformation, [status(thm)], [f18_neg])).
fof(f18_sk, plain, (~(int_less(sk0,int_0)) & (sk0 != int_0 & (int_less(int_3,sk0) & ((int_less(int_0,sk1) & (int_less(int_0,sk2) & (sk1 = div1(int_sum(div1(sk0,sk2),sk2),int_2) & (int_less(sk0,int_sum(int_product(int_2,sk2),int_sum(int_product(sk2,sk2),int_1))) & int_less(sk0,int_sum(int_product(int_2,sk1),int_sum(int_product(sk1,sk1),int_1))))))) & (~(int_less(sk1,sk2)) & (int_less(sk0,int_product(sk2,sk2)) | ~(int_less(sk0,int_sum(int_product(int_2,sk2),int_sum(int_product(sk2,sk2),int_1)))))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0,sk1,sk2])], [f18_nnf])).
cnf(c27, plain, int_less(int_0,sk2), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(p267, plain, (~int_less(sF1,int_0) | int_less(sF0,int_0) | ~spl26), inference(resolution, [status(thm)], [p266, c27])).
fof(sdef60, definition, (spl60 <=> (int_less(sF1,int_0))), introduced(definition, [new_symbols(naming, [spl60])], [avatar_definition])).
cnf(p155, plain, (int_less(sF1,int_0) | ~spl60), inference(avatar_component_clause, [status(thm)], [sdef60])).
cnf(p268, plain, (int_less(sF0,int_0) | ~spl26 | ~spl60), inference(resolution, [status(thm)], [p267, p155])).
fof(sdef58, definition, (spl58 <=> (~int_less(sF0,int_0))), introduced(definition, [new_symbols(naming, [spl58])], [avatar_definition])).
cnf(p148, plain, (~int_less(sF0,int_0) | ~spl58), inference(avatar_component_clause, [status(thm)], [sdef58])).
cnf(p269, plain, ($false | ~spl26 | ~spl58 | ~spl60), inference(resolution, [status(thm)], [p268, p148])).
cnf(sct50, plain, (~spl26 | ~spl58 | ~spl60), inference(avatar_contradiction_clause, [status(thm)], [p269])).
cnf(p285, plain, sk2 != int_0 | ~int_less(int_0,sk2), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(sdef74, definition, (spl74 <=> (sk2 = int_0)), introduced(definition, [new_symbols(naming, [spl74])], [avatar_definition])).
cnf(p187, plain, (sk2 = int_0 | ~spl74), inference(avatar_component_clause, [status(thm)], [sdef74])).
cnf(p286, plain, (~int_less(int_0,sk2) | ~spl74), inference(resolution, [status(thm)], [p285, p187])).
cnf(p287, plain, ($false | ~spl74), inference(resolution, [status(thm)], [p286, c27])).
cnf(sct53, plain, (~spl74), inference(avatar_contradiction_clause, [status(thm)], [p287])).
cnf(p312, plain, int_less(sk1,sk2) | ~int_less(int_0,sk2) | ~int_less(int_product(sk1,int_2),int_0), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
cnf(c31, plain, ~int_less(sk1,sk2), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(p313, plain, ~int_less(int_0,sk2) | ~int_less(int_product(sk1,int_2),int_0), inference(resolution, [status(thm)], [p312, c31])).
cnf(p314, plain, ~int_less(int_product(sk1,int_2),int_0), inference(resolution, [status(thm)], [p313, c27])).
fof(sdef82, definition, (spl82 <=> (int_less(int_product(sk1,int_2),int_0))), introduced(definition, [new_symbols(naming, [spl82])], [avatar_definition])).
cnf(p205, plain, (int_less(int_product(sk1,int_2),int_0) | ~spl82), inference(avatar_component_clause, [status(thm)], [sdef82])).
cnf(p315, plain, ($false | ~spl82), inference(resolution, [status(thm)], [p314, p205])).
cnf(sct54, plain, (~spl82), inference(avatar_contradiction_clause, [status(thm)], [p315])).
cnf(p439, plain, int_less(sk2,int_0) | int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | ~int_less(sk0,sF4) | int_less(sk0,int_product(sF0,sk2)) | int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1, inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(sdef98, definition, (spl98 <=> (~int_less(sk2,int_0))), introduced(definition, [new_symbols(naming, [spl98])], [avatar_definition])).
cnf(p241, plain, (~int_less(sk2,int_0) | ~spl98), inference(avatar_component_clause, [status(thm)], [sdef98])).
cnf(p440, plain, (int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | ~int_less(sk0,sF4) | int_less(sk0,int_product(sF0,sk2)) | int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1 | ~spl98), inference(resolution, [status(thm)], [p439, p241])).
fof(sdef10, definition, (spl10 <=> (~int_less(sk1,sk2))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p45, plain, (~int_less(sk1,sk2) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
cnf(p441, plain, (int_less(sF1,int_product(sk1,int_2)) | ~int_less(sk0,sF4) | int_less(sk0,int_product(sF0,sk2)) | int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1 | ~spl10 | ~spl98), inference(resolution, [status(thm)], [p440, p45])).
fof(sdef94, definition, (spl94 <=> (~int_less(sF1,int_product(sk1,int_2)))), introduced(definition, [new_symbols(naming, [spl94])], [avatar_definition])).
cnf(p232, plain, (~int_less(sF1,int_product(sk1,int_2)) | ~spl94), inference(avatar_component_clause, [status(thm)], [sdef94])).
cnf(p442, plain, (~int_less(sk0,sF4) | int_less(sk0,int_product(sF0,sk2)) | int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1 | ~spl10 | ~spl94 | ~spl98), inference(resolution, [status(thm)], [p441, p232])).
cnf(c32, plain, int_less(sk0,int_product(sk2,sk2)) | ~int_less(sk0,int_sum(int_product(int_2,sk2),int_sum(int_product(sk2,sk2),int_1))), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(vppi4, plain, int_product(sk2,sk2) = sF4, introduced(definition, [new_symbols(definition, [sF4])])).
cnf(vppi3, plain, int_product(int_2,sk2) = sF3, introduced(definition, [new_symbols(definition, [sF3])])).
cnf(vppi5, plain, int_sum(sF4,int_1) = sF5, introduced(definition, [new_symbols(definition, [sF5])])).
cnf(vppi6, plain, int_sum(sF3,sF5) = sF6, introduced(definition, [new_symbols(definition, [sF6])])).
cnf(p127, plain, int_less(sk0,sF4) | ~int_less(sk0,sF6), inference(definition_folding, [status(thm)], [c32, vppi4, vppi3, vppi5, vppi6])).
cnf(c29, plain, int_less(sk0,int_sum(int_product(int_2,sk2),int_sum(int_product(sk2,sk2),int_1))), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(p103, plain, int_less(sk0,sF6), inference(definition_folding, [status(thm)], [c29, vppi3, vppi4, vppi5, vppi6])).
cnf(p131, plain, int_less(sk0,sF4), inference(resolution, [status(thm)], [p127, p103])).
cnf(p443, plain, (int_less(sk0,int_product(sF0,sk2)) | int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1 | ~spl10 | ~spl94 | ~spl98), inference(resolution, [status(thm)], [p442, p131])).
fof(sdef162, definition, (spl162 <=> (~int_less(sk0,int_product(sF0,sk2)))), introduced(definition, [new_symbols(naming, [spl162])], [avatar_definition])).
cnf(p433, plain, (~int_less(sk0,int_product(sF0,sk2)) | ~spl162), inference(avatar_component_clause, [status(thm)], [sdef162])).
cnf(p444, plain, (int_product(sk2,sk2) != sF4 | int_sum(sF0,sk2) != sF1 | ~spl10 | ~spl94 | ~spl98 | ~spl162), inference(resolution, [status(thm)], [p443, p433])).
fof(sdef34, definition, (spl34 <=> (int_product(sk2,sk2) = sF4)), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
cnf(p93, plain, (int_product(sk2,sk2) = sF4 | ~spl34), inference(avatar_component_clause, [status(thm)], [sdef34])).
cnf(p445, plain, (int_sum(sF0,sk2) != sF1 | ~spl10 | ~spl34 | ~spl94 | ~spl98 | ~spl162), inference(resolution, [status(thm)], [p444, p93])).
cnf(p446, plain, ($false | ~spl10 | ~spl26 | ~spl34 | ~spl94 | ~spl98 | ~spl162), inference(resolution, [status(thm)], [p445, p77])).
cnf(sct79, plain, (~spl10 | ~spl26 | ~spl34 | ~spl94 | ~spl98 | ~spl162), inference(avatar_contradiction_clause, [status(thm)], [p446])).
cnf(p451, plain, ~int_less(sk0,int_product(sF0,sk2)) | ~int_less(int_product(sF0,sk2),int_0) | int_less(sk0,sF0) | int_sum(sF0,sk2) != sF1 | int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
fof(sdef163, definition, (spl163 <=> (int_less(sk0,int_product(sF0,sk2)))), introduced(definition, [new_symbols(naming, [spl163])], [avatar_definition])).
cnf(p432, plain, (int_less(sk0,int_product(sF0,sk2)) | ~spl163), inference(avatar_component_clause, [status(thm)], [sdef163])).
cnf(p452, plain, (~int_less(int_product(sF0,sk2),int_0) | int_less(sk0,sF0) | int_sum(sF0,sk2) != sF1 | int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0) | ~spl163), inference(resolution, [status(thm)], [p451, p432])).
fof(sdef122, definition, (spl122 <=> (int_less(int_product(sF0,sk2),int_0))), introduced(definition, [new_symbols(naming, [spl122])], [avatar_definition])).
cnf(p347, plain, (int_less(int_product(sF0,sk2),int_0) | ~spl122), inference(avatar_component_clause, [status(thm)], [sdef122])).
cnf(p453, plain, (int_less(sk0,sF0) | int_sum(sF0,sk2) != sF1 | int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0) | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p452, p347])).
fof(sdef64, definition, (spl64 <=> (~int_less(sk0,sF0))), introduced(definition, [new_symbols(naming, [spl64])], [avatar_definition])).
cnf(p162, plain, (~int_less(sk0,sF0) | ~spl64), inference(avatar_component_clause, [status(thm)], [sdef64])).
cnf(p454, plain, (int_sum(sF0,sk2) != sF1 | int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0) | ~spl64 | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p453, p162])).
cnf(p455, plain, (int_less(sk1,sk2) | int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0) | ~spl26 | ~spl64 | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p454, p77])).
cnf(p456, plain, (int_less(sF1,int_product(sk1,int_2)) | int_less(int_product(sk1,int_2),int_0) | ~spl26 | ~spl64 | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p455, c31])).
cnf(p457, plain, (int_less(int_product(sk1,int_2),int_0) | ~spl26 | ~spl64 | ~spl94 | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p456, p232])).
cnf(p458, plain, ($false | ~spl26 | ~spl64 | ~spl94 | ~spl122 | ~spl163), inference(resolution, [status(thm)], [p457, p314])).
cnf(sct81, plain, (~spl26 | ~spl64 | ~spl94 | ~spl122 | ~spl163), inference(avatar_contradiction_clause, [status(thm)], [p458])).
cnf(c23, plain, ~int_less(sk0,int_0), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(ssp0, plain, (spl0), inference(avatar_split_clause, [status(thm)], [c23, sdef0])).
cnf(ssp8, plain, (spl8), inference(avatar_split_clause, [status(thm)], [c27, sdef8])).
cnf(ssp10, plain, (spl10), inference(avatar_split_clause, [status(thm)], [c31, sdef10])).
cnf(vppi0, plain, div1(sk0,sk2) = sF0, introduced(definition, [new_symbols(definition, [sF0])])).
cnf(p71, plain, div1(sk0,sk2) = sF0, inference(function_definition, [status(thm)], [vppi0])).
fof(sdef24, definition, (spl24 <=> (div1(sk0,sk2) = sF0)), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
cnf(ssp24, plain, (spl24), inference(avatar_split_clause, [status(thm)], [p71, sdef24])).
cnf(vppi1, plain, int_sum(sF0,sk2) = sF1, introduced(definition, [new_symbols(definition, [sF1])])).
cnf(p75, plain, int_sum(sF0,sk2) = sF1, inference(function_definition, [status(thm)], [vppi1])).
cnf(ssp26, plain, (spl26), inference(avatar_split_clause, [status(thm)], [p75, sdef26])).
cnf(vppi2, plain, div1(sF1,int_2) = sF2, introduced(definition, [new_symbols(definition, [sF2])])).
cnf(p79, plain, div1(sF1,int_2) = sF2, inference(function_definition, [status(thm)], [vppi2])).
fof(sdef28, definition, (spl28 <=> (div1(sF1,int_2) = sF2)), introduced(definition, [new_symbols(naming, [spl28])], [avatar_definition])).
cnf(ssp28, plain, (spl28), inference(avatar_split_clause, [status(thm)], [p79, sdef28])).
cnf(c28, plain, sk1 = div1(int_sum(div1(sk0,sk2),sk2),int_2), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(p83, plain, sk1 = sF2, inference(definition_folding, [status(thm)], [c28, vppi0, vppi1, vppi2])).
fof(sdef30, definition, (spl30 <=> (sk1 = sF2)), introduced(definition, [new_symbols(naming, [spl30])], [avatar_definition])).
cnf(ssp30, plain, (spl30), inference(avatar_split_clause, [status(thm)], [p83, sdef30])).
cnf(p91, plain, int_product(sk2,sk2) = sF4, inference(function_definition, [status(thm)], [vppi4])).
cnf(ssp34, plain, (spl34), inference(avatar_split_clause, [status(thm)], [p91, sdef34])).
cnf(p73, plain, (div1(sk0,sk2) = sF0 | ~spl24), inference(avatar_component_clause, [status(thm)], [sdef24])).
fof(f5, axiom, (! [X,Y] : ((~ (int_less(X,int_0)) & int_less(int_0,Y)) => (~ (int_less(div1(X,Y),int_0)) & ~ (int_less(X,div1(X,Y)))))), file('input', div_bound)).
fof(f5_nnf, plain, ! [X,Y] : (((int_less(X,int_0) | ~(int_less(int_0,Y))) | (~(int_less(div1(X,Y),int_0)) & ~(int_less(X,div1(X,Y)))))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ! [X,Y] : (((int_less(X,int_0) | ~(int_less(int_0,Y))) | (~(int_less(div1(X,Y),int_0)) & ~(int_less(X,div1(X,Y)))))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c8, plain, int_less(X0,int_0) | ~int_less(int_0,X1) | ~int_less(div1(X0,X1),int_0), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p146, plain, (int_less(sk0,int_0) | ~int_less(int_0,sk2) | ~int_less(sF0,int_0) | ~spl24), inference(superposition, [status(thm)], [p73, c8])).
cnf(ssp58, plain, (~spl24 | spl1 | spl9 | spl58), inference(avatar_split_clause, [status(thm)], [p146, sdef1, sdef9, sdef58])).
cnf(c9, plain, int_less(X0,int_0) | ~int_less(int_0,X1) | ~int_less(X0,div1(X0,X1)), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p160, plain, (int_less(sk0,int_0) | ~int_less(int_0,sk2) | ~int_less(sk0,sF0) | ~spl24), inference(superposition, [status(thm)], [p73, c9])).
cnf(ssp63, plain, (~spl24 | spl1 | spl9 | spl64), inference(avatar_split_clause, [status(thm)], [p160, sdef1, sdef9, sdef64])).
fof(f11, axiom, (! [X,Y] : (Y != int_0 => ~ (int_less(abs1(X),abs1(int_product(div1(X,Y),Y)))))), file('input', rounds_toward_zero)).
fof(f11_nnf, plain, ! [X,Y] : ((Y = int_0 | ~(int_less(abs1(X),abs1(int_product(div1(X,Y),Y)))))), inference(nnf_transformation, [status(thm)], [f11])).
fof(f11_sk, plain, ! [Y,X] : ((Y = int_0 | ~(int_less(abs1(X),abs1(int_product(div1(X,Y),Y)))))), inference(skolemisation, [status(esa)], [f11_nnf])).
cnf(c16, plain, X1 = int_0 | ~int_less(abs1(X0),abs1(int_product(div1(X0,X1),X1))), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(p183, plain, (sk2 = int_0 | ~int_less(abs1(sk0),abs1(int_product(sF0,sk2))) | ~spl24), inference(superposition, [status(thm)], [p73, c16])).
fof(sdef76, definition, (spl76 <=> (~int_less(abs1(sk0),abs1(int_product(sF0,sk2))))), introduced(definition, [new_symbols(naming, [spl76])], [avatar_definition])).
cnf(ssp72, plain, (~spl24 | spl74 | spl76), inference(avatar_split_clause, [status(thm)], [p183, sdef74, sdef76])).
cnf(p85, plain, (sk1 = sF2 | ~spl30), inference(avatar_component_clause, [status(thm)], [sdef30])).
cnf(p81, plain, (div1(sF1,int_2) = sF2 | ~spl28), inference(avatar_component_clause, [status(thm)], [sdef28])).
cnf(p132, plain, (div1(sF1,int_2) = sk1 | ~spl28 | ~spl30), inference(demodulation, [status(thm)], [p85, p81])).
cnf(p190, plain, (int_2 = int_0 | ~int_less(abs1(sF1),abs1(int_product(sk1,int_2))) | ~spl28 | ~spl30), inference(superposition, [status(thm)], [p132, c16])).
cnf(p191, plain, (~int_less(abs1(sF1),abs1(int_product(sk1,int_2))) | ~spl28 | ~spl30), inference(evaluation, [status(thm)], [p190, theory(arithmetic)])).
fof(sdef78, definition, (spl78 <=> (~int_less(abs1(sF1),abs1(int_product(sk1,int_2))))), introduced(definition, [new_symbols(naming, [spl78])], [avatar_definition])).
cnf(ssp75, plain, (~spl28 | ~spl30 | spl78), inference(avatar_split_clause, [status(thm)], [p191, sdef78])).
fof(f1, axiom, (! [X] : ((~ (int_less(X,int_0)) => abs1(X) = X) & (~ (~ (int_less(X,int_0))) => abs1(X) = int_neg(X)))), file('input', abs_def)).
fof(f1_nnf, plain, ! [X] : (((int_less(X,int_0) | abs1(X) = X) & (~(int_less(X,int_0)) | abs1(X) = int_neg(X)))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ! [X] : (((int_less(X,int_0) | abs1(X) = X) & (~(int_less(X,int_0)) | abs1(X) = int_neg(X)))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c1, plain, int_less(X0,int_0) | abs1(X0) = X0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p193, plain, (~int_less(abs1(sF1),abs1(int_product(sk1,int_2))) | ~spl78), inference(avatar_component_clause, [status(thm)], [sdef78])).
cnf(p197, plain, (int_less(sF1,int_0) | ~int_less(sF1,abs1(int_product(sk1,int_2))) | ~spl78), inference(superposition, [status(thm)], [c1, p193])).
fof(sdef80, definition, (spl80 <=> (~int_less(sF1,abs1(int_product(sk1,int_2))))), introduced(definition, [new_symbols(naming, [spl80])], [avatar_definition])).
cnf(ssp77, plain, (~spl78 | spl60 | spl80), inference(avatar_split_clause, [status(thm)], [p197, sdef60, sdef80])).
cnf(p199, plain, (~int_less(sF1,abs1(int_product(sk1,int_2))) | ~spl80), inference(avatar_component_clause, [status(thm)], [sdef80])).
cnf(p230, plain, (int_less(int_product(sk1,int_2),int_0) | ~int_less(sF1,int_product(sk1,int_2)) | ~spl80), inference(superposition, [status(thm)], [c1, p199])).
cnf(ssp88, plain, (~spl80 | spl82 | spl94), inference(avatar_split_clause, [status(thm)], [p230, sdef82, sdef94])).
cnf(ssp91, plain, (spl97 | spl98), inference(avatar_split_clause, [status(thm)], [p242, sdef97, sdef98])).
cnf(p185, plain, (~int_less(abs1(sk0),abs1(int_product(sF0,sk2))) | ~spl76), inference(avatar_component_clause, [status(thm)], [sdef76])).
cnf(p339, plain, (int_less(sk0,int_0) | ~int_less(sk0,abs1(int_product(sF0,sk2))) | ~spl76), inference(superposition, [status(thm)], [c1, p185])).
fof(sdef120, definition, (spl120 <=> (~int_less(sk0,abs1(int_product(sF0,sk2))))), introduced(definition, [new_symbols(naming, [spl120])], [avatar_definition])).
cnf(ssp114, plain, (~spl76 | spl1 | spl120), inference(avatar_split_clause, [status(thm)], [p339, sdef1, sdef120])).
cnf(p341, plain, (~int_less(sk0,abs1(int_product(sF0,sk2))) | ~spl120), inference(avatar_component_clause, [status(thm)], [sdef120])).
cnf(p431, plain, (int_less(int_product(sF0,sk2),int_0) | ~int_less(sk0,int_product(sF0,sk2)) | ~spl120), inference(superposition, [status(thm)], [c1, p341])).
cnf(ssp157, plain, (~spl120 | spl122 | spl162), inference(avatar_split_clause, [status(thm)], [p431, sdef122, sdef162])).
cnf(ssp158, plain, (spl162 | spl163), inference(avatar_split_clause, [status(thm)], [p433, sdef162, sdef163])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp8, ssp10, ssp24, ssp26, ssp28, ssp30, ssp34, ssp58, ssp63, ssp72, ssp75, ssp77, ssp88, ssp91, ssp114, ssp157, ssp158, sct0, sct4, sct48, sct50, sct53, sct54, sct79, sct81])).
% SZS output end Proof for input
