% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(sdef4, definition, (spl4 <=> (~x)), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p6, plain, (~x | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
fof(sdef1, definition, (spl1 <=> (x)), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p2, plain, (x | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p7, plain, ($false | ~spl1 | ~spl4), inference(resolution, [status(thm)], [p6, p2])).
cnf(sct0, plain, (~spl1 | ~spl4), inference(avatar_contradiction_clause, [status(thm)], [p7])).
fof(sdef5, definition, (spl5 <=> (bG0)), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p10, plain, (bG0 | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
fof(sdef0, definition, (spl0 <=> (~bG0)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p1, plain, (~bG0 | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p12, plain, ($false | ~spl0 | ~spl5), inference(resolution, [status(thm)], [p10, p1])).
cnf(sct1, plain, (~spl0 | ~spl5), inference(avatar_contradiction_clause, [status(thm)], [p12])).
fof(sdef6, definition, (spl6 <=> (~f3(tt))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p11, plain, (~f3(tt) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
fof(sdef3, definition, (spl3 <=> (f3(tt))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p5, plain, (f3(tt) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
cnf(p13, plain, ($false | ~spl3 | ~spl6), inference(resolution, [status(thm)], [p11, p5])).
cnf(sct2, plain, (~spl3 | ~spl6), inference(avatar_contradiction_clause, [status(thm)], [p13])).
fof(sdef7, definition, (spl7 <=> (~f3(ff))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p15, plain, (~f3(ff) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
fof(sdef2, definition, (spl2 <=> (f3(ff))), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p3, plain, (f3(ff) | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
cnf(p16, plain, ($false | ~spl2 | ~spl7), inference(resolution, [status(thm)], [p15, p3])).
cnf(sct3, plain, (~spl2 | ~spl7), inference(avatar_contradiction_clause, [status(thm)], [p16])).
fof(sdef11, definition, (spl11 <=> (bG1)), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p24, plain, (bG1 | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
fof(sdef8, definition, (spl8 <=> (~bG1)), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p18, plain, (~bG1 | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p26, plain, ($false | ~spl8 | ~spl11), inference(resolution, [status(thm)], [p24, p18])).
cnf(sct4, plain, (~spl8 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p26])).
fof(sdef12, definition, (spl12 <=> (~f2(tt))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p25, plain, (~f2(tt) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef10, definition, (spl10 <=> (f2(tt))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p21, plain, (f2(tt) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
cnf(p27, plain, ($false | ~spl10 | ~spl12), inference(resolution, [status(thm)], [p25, p21])).
cnf(sct5, plain, (~spl10 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p27])).
fof(sdef13, definition, (spl13 <=> (~f2(ff))), introduced(definition, [new_symbols(naming, [spl13])], [avatar_definition])).
cnf(p29, plain, (~f2(ff) | ~spl13), inference(avatar_component_clause, [status(thm)], [sdef13])).
fof(sdef9, definition, (spl9 <=> (f2(ff))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p19, plain, (f2(ff) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
cnf(p30, plain, ($false | ~spl9 | ~spl13), inference(resolution, [status(thm)], [p29, p19])).
cnf(sct6, plain, (~spl9 | ~spl13), inference(avatar_contradiction_clause, [status(thm)], [p30])).
fof(sdef15, definition, (spl15 <=> (bG2)), introduced(definition, [new_symbols(naming, [spl15])], [avatar_definition])).
cnf(p36, plain, (bG2 | ~spl15), inference(avatar_component_clause, [status(thm)], [sdef15])).
fof(sdef14, definition, (spl14 <=> (~bG2)), introduced(definition, [new_symbols(naming, [spl14])], [avatar_definition])).
cnf(p32, plain, (~bG2 | ~spl14), inference(avatar_component_clause, [status(thm)], [sdef14])).
cnf(p37, plain, ($false | ~spl14 | ~spl15), inference(resolution, [status(thm)], [p36, p32])).
cnf(sct7, plain, (~spl14 | ~spl15), inference(avatar_contradiction_clause, [status(thm)], [p37])).
fof(sdef17, definition, (spl17 <=> (bG3)), introduced(definition, [new_symbols(naming, [spl17])], [avatar_definition])).
cnf(p44, plain, (bG3 | ~spl17), inference(avatar_component_clause, [status(thm)], [sdef17])).
fof(sdef16, definition, (spl16 <=> (~bG3)), introduced(definition, [new_symbols(naming, [spl16])], [avatar_definition])).
cnf(p40, plain, (~bG3 | ~spl16), inference(avatar_component_clause, [status(thm)], [sdef16])).
cnf(p45, plain, ($false | ~spl16 | ~spl17), inference(resolution, [status(thm)], [p44, p40])).
cnf(sct8, plain, (~spl16 | ~spl17), inference(avatar_contradiction_clause, [status(thm)], [p45])).
fof(sdef21, definition, (spl21 <=> (bG4)), introduced(definition, [new_symbols(naming, [spl21])], [avatar_definition])).
cnf(p54, plain, (bG4 | ~spl21), inference(avatar_component_clause, [status(thm)], [sdef21])).
fof(sdef18, definition, (spl18 <=> (~bG4)), introduced(definition, [new_symbols(naming, [spl18])], [avatar_definition])).
cnf(p48, plain, (~bG4 | ~spl18), inference(avatar_component_clause, [status(thm)], [sdef18])).
cnf(p56, plain, ($false | ~spl18 | ~spl21), inference(resolution, [status(thm)], [p54, p48])).
cnf(sct9, plain, (~spl18 | ~spl21), inference(avatar_contradiction_clause, [status(thm)], [p56])).
fof(sdef22, definition, (spl22 <=> (~f1(tt))), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
cnf(p55, plain, (~f1(tt) | ~spl22), inference(avatar_component_clause, [status(thm)], [sdef22])).
fof(sdef20, definition, (spl20 <=> (f1(tt))), introduced(definition, [new_symbols(naming, [spl20])], [avatar_definition])).
cnf(p51, plain, (f1(tt) | ~spl20), inference(avatar_component_clause, [status(thm)], [sdef20])).
cnf(p57, plain, ($false | ~spl20 | ~spl22), inference(resolution, [status(thm)], [p55, p51])).
cnf(sct10, plain, (~spl20 | ~spl22), inference(avatar_contradiction_clause, [status(thm)], [p57])).
fof(sdef23, definition, (spl23 <=> (~f1(ff))), introduced(definition, [new_symbols(naming, [spl23])], [avatar_definition])).
cnf(p59, plain, (~f1(ff) | ~spl23), inference(avatar_component_clause, [status(thm)], [sdef23])).
fof(sdef19, definition, (spl19 <=> (f1(ff))), introduced(definition, [new_symbols(naming, [spl19])], [avatar_definition])).
cnf(p49, plain, (f1(ff) | ~spl19), inference(avatar_component_clause, [status(thm)], [sdef19])).
cnf(p60, plain, ($false | ~spl19 | ~spl23), inference(resolution, [status(thm)], [p59, p49])).
cnf(sct11, plain, (~spl19 | ~spl23), inference(avatar_contradiction_clause, [status(thm)], [p60])).
fof(sdef27, definition, (spl27 <=> (bG5)), introduced(definition, [new_symbols(naming, [spl27])], [avatar_definition])).
cnf(p68, plain, (bG5 | ~spl27), inference(avatar_component_clause, [status(thm)], [sdef27])).
fof(sdef24, definition, (spl24 <=> (~bG5)), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
cnf(p62, plain, (~bG5 | ~spl24), inference(avatar_component_clause, [status(thm)], [sdef24])).
cnf(p70, plain, ($false | ~spl24 | ~spl27), inference(resolution, [status(thm)], [p68, p62])).
cnf(sct12, plain, (~spl24 | ~spl27), inference(avatar_contradiction_clause, [status(thm)], [p70])).
fof(sdef28, definition, (spl28 <=> (~f0(tt))), introduced(definition, [new_symbols(naming, [spl28])], [avatar_definition])).
cnf(p69, plain, (~f0(tt) | ~spl28), inference(avatar_component_clause, [status(thm)], [sdef28])).
fof(sdef26, definition, (spl26 <=> (f0(tt))), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
cnf(p65, plain, (f0(tt) | ~spl26), inference(avatar_component_clause, [status(thm)], [sdef26])).
cnf(p71, plain, ($false | ~spl26 | ~spl28), inference(resolution, [status(thm)], [p69, p65])).
cnf(sct13, plain, (~spl26 | ~spl28), inference(avatar_contradiction_clause, [status(thm)], [p71])).
fof(sdef29, definition, (spl29 <=> (~f0(ff))), introduced(definition, [new_symbols(naming, [spl29])], [avatar_definition])).
cnf(p73, plain, (~f0(ff) | ~spl29), inference(avatar_component_clause, [status(thm)], [sdef29])).
fof(sdef25, definition, (spl25 <=> (f0(ff))), introduced(definition, [new_symbols(naming, [spl25])], [avatar_definition])).
cnf(p63, plain, (f0(ff) | ~spl25), inference(avatar_component_clause, [status(thm)], [sdef25])).
cnf(p74, plain, ($false | ~spl25 | ~spl29), inference(resolution, [status(thm)], [p73, p63])).
cnf(sct14, plain, (~spl25 | ~spl29), inference(avatar_contradiction_clause, [status(thm)], [p74])).
fof(sdef31, definition, (spl31 <=> (bG6)), introduced(definition, [new_symbols(naming, [spl31])], [avatar_definition])).
cnf(p80, plain, (bG6 | ~spl31), inference(avatar_component_clause, [status(thm)], [sdef31])).
fof(sdef30, definition, (spl30 <=> (~bG6)), introduced(definition, [new_symbols(naming, [spl30])], [avatar_definition])).
cnf(p76, plain, (~bG6 | ~spl30), inference(avatar_component_clause, [status(thm)], [sdef30])).
cnf(p81, plain, ($false | ~spl30 | ~spl31), inference(resolution, [status(thm)], [p80, p76])).
cnf(sct15, plain, (~spl30 | ~spl31), inference(avatar_contradiction_clause, [status(thm)], [p81])).
fof(sdef33, definition, (spl33 <=> (bG7)), introduced(definition, [new_symbols(naming, [spl33])], [avatar_definition])).
cnf(p88, plain, (bG7 | ~spl33), inference(avatar_component_clause, [status(thm)], [sdef33])).
fof(sdef32, definition, (spl32 <=> (~bG7)), introduced(definition, [new_symbols(naming, [spl32])], [avatar_definition])).
cnf(p84, plain, (~bG7 | ~spl32), inference(avatar_component_clause, [status(thm)], [sdef32])).
cnf(p89, plain, ($false | ~spl32 | ~spl33), inference(resolution, [status(thm)], [p88, p84])).
cnf(sct16, plain, (~spl32 | ~spl33), inference(avatar_contradiction_clause, [status(thm)], [p89])).
fof(sdef35, definition, (spl35 <=> (bG8)), introduced(definition, [new_symbols(naming, [spl35])], [avatar_definition])).
cnf(p96, plain, (bG8 | ~spl35), inference(avatar_component_clause, [status(thm)], [sdef35])).
fof(sdef34, definition, (spl34 <=> (~bG8)), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
cnf(p92, plain, (~bG8 | ~spl34), inference(avatar_component_clause, [status(thm)], [sdef34])).
cnf(p97, plain, ($false | ~spl34 | ~spl35), inference(resolution, [status(thm)], [p96, p92])).
cnf(sct17, plain, (~spl34 | ~spl35), inference(avatar_contradiction_clause, [status(thm)], [p97])).
fof(sdef37, definition, (spl37 <=> (bG9)), introduced(definition, [new_symbols(naming, [spl37])], [avatar_definition])).
cnf(p104, plain, (bG9 | ~spl37), inference(avatar_component_clause, [status(thm)], [sdef37])).
fof(sdef36, definition, (spl36 <=> (~bG9)), introduced(definition, [new_symbols(naming, [spl36])], [avatar_definition])).
cnf(p100, plain, (~bG9 | ~spl36), inference(avatar_component_clause, [status(thm)], [sdef36])).
cnf(p105, plain, ($false | ~spl36 | ~spl37), inference(resolution, [status(thm)], [p104, p100])).
cnf(sct18, plain, (~spl36 | ~spl37), inference(avatar_contradiction_clause, [status(thm)], [p105])).
fof(sdef39, definition, (spl39 <=> (bG10)), introduced(definition, [new_symbols(naming, [spl39])], [avatar_definition])).
cnf(p112, plain, (bG10 | ~spl39), inference(avatar_component_clause, [status(thm)], [sdef39])).
fof(sdef38, definition, (spl38 <=> (~bG10)), introduced(definition, [new_symbols(naming, [spl38])], [avatar_definition])).
cnf(p108, plain, (~bG10 | ~spl38), inference(avatar_component_clause, [status(thm)], [sdef38])).
cnf(p113, plain, ($false | ~spl38 | ~spl39), inference(resolution, [status(thm)], [p112, p108])).
cnf(sct19, plain, (~spl38 | ~spl39), inference(avatar_contradiction_clause, [status(thm)], [p113])).
fof(sdef41, definition, (spl41 <=> (bG11)), introduced(definition, [new_symbols(naming, [spl41])], [avatar_definition])).
cnf(p120, plain, (bG11 | ~spl41), inference(avatar_component_clause, [status(thm)], [sdef41])).
fof(sdef40, definition, (spl40 <=> (~bG11)), introduced(definition, [new_symbols(naming, [spl40])], [avatar_definition])).
cnf(p116, plain, (~bG11 | ~spl40), inference(avatar_component_clause, [status(thm)], [sdef40])).
cnf(p121, plain, ($false | ~spl40 | ~spl41), inference(resolution, [status(thm)], [p120, p116])).
cnf(sct20, plain, (~spl40 | ~spl41), inference(avatar_contradiction_clause, [status(thm)], [p121])).
fof(sdef43, definition, (spl43 <=> (bG12)), introduced(definition, [new_symbols(naming, [spl43])], [avatar_definition])).
cnf(p128, plain, (bG12 | ~spl43), inference(avatar_component_clause, [status(thm)], [sdef43])).
fof(sdef42, definition, (spl42 <=> (~bG12)), introduced(definition, [new_symbols(naming, [spl42])], [avatar_definition])).
cnf(p124, plain, (~bG12 | ~spl42), inference(avatar_component_clause, [status(thm)], [sdef42])).
cnf(p129, plain, ($false | ~spl42 | ~spl43), inference(resolution, [status(thm)], [p128, p124])).
cnf(sct21, plain, (~spl42 | ~spl43), inference(avatar_contradiction_clause, [status(thm)], [p129])).
fof(sdef45, definition, (spl45 <=> (bG13)), introduced(definition, [new_symbols(naming, [spl45])], [avatar_definition])).
cnf(p136, plain, (bG13 | ~spl45), inference(avatar_component_clause, [status(thm)], [sdef45])).
fof(sdef44, definition, (spl44 <=> (~bG13)), introduced(definition, [new_symbols(naming, [spl44])], [avatar_definition])).
cnf(p132, plain, (~bG13 | ~spl44), inference(avatar_component_clause, [status(thm)], [sdef44])).
cnf(p137, plain, ($false | ~spl44 | ~spl45), inference(resolution, [status(thm)], [p136, p132])).
cnf(sct22, plain, (~spl44 | ~spl45), inference(avatar_contradiction_clause, [status(thm)], [p137])).
fof(sdef47, definition, (spl47 <=> (~def0)), introduced(definition, [new_symbols(naming, [spl47])], [avatar_definition])).
cnf(p146, plain, (~def0 | ~spl47), inference(avatar_component_clause, [status(thm)], [sdef47])).
fof(sdef46, definition, (spl46 <=> (def0)), introduced(definition, [new_symbols(naming, [spl46])], [avatar_definition])).
cnf(p140, plain, (def0 | ~spl46), inference(avatar_component_clause, [status(thm)], [sdef46])).
cnf(p147, plain, ($false | ~spl46 | ~spl47), inference(resolution, [status(thm)], [p146, p140])).
cnf(sct23, plain, (~spl46 | ~spl47), inference(avatar_contradiction_clause, [status(thm)], [p147])).
fof(f0, axiom, (bG0 <=> ((x & f3(tt)) | (~ (x) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f0_nnf, plain, ((~(bG0) | ((x & f3(tt)) | (~(x) & f3(ff)))) & (bG0 | ((~(x) | ~(f3(tt))) & (x | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ((~(bG0) | ((x & f3(tt)) | (~(x) & f3(ff)))) & (bG0 | ((~(x) | ~(f3(tt))) & (x | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c1, plain, ~bG0 | x | f3(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1 | spl2), inference(avatar_split_clause, [status(thm)], [c1, sdef0, sdef1, sdef2])).
cnf(c2, plain, ~bG0 | f3(tt) | ~x, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp1, plain, (spl0 | spl3 | spl4), inference(avatar_split_clause, [status(thm)], [c2, sdef0, sdef3, sdef4])).
cnf(c4, plain, bG0 | ~x | ~f3(tt), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp3, plain, (spl4 | spl5 | spl6), inference(avatar_split_clause, [status(thm)], [c4, sdef4, sdef5, sdef6])).
cnf(c5, plain, bG0 | x | ~f3(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp4, plain, (spl1 | spl5 | spl7), inference(avatar_split_clause, [status(thm)], [c5, sdef1, sdef5, sdef7])).
fof(f1, axiom, (bG1 <=> ((bG0 & f2(tt)) | (~ (bG0) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG1])])).
fof(f1_nnf, plain, ((~(bG1) | ((bG0 & f2(tt)) | (~(bG0) & f2(ff)))) & (bG1 | ((~(bG0) | ~(f2(tt))) & (bG0 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ((~(bG1) | ((bG0 & f2(tt)) | (~(bG0) & f2(ff)))) & (bG1 | ((~(bG0) | ~(f2(tt))) & (bG0 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c7, plain, ~bG1 | bG0 | f2(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp5, plain, (spl5 | spl8 | spl9), inference(avatar_split_clause, [status(thm)], [c7, sdef5, sdef8, sdef9])).
cnf(c8, plain, ~bG1 | f2(tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp6, plain, (spl0 | spl8 | spl10), inference(avatar_split_clause, [status(thm)], [c8, sdef0, sdef8, sdef10])).
cnf(c10, plain, bG1 | ~bG0 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp8, plain, (spl0 | spl11 | spl12), inference(avatar_split_clause, [status(thm)], [c10, sdef0, sdef11, sdef12])).
cnf(c11, plain, bG1 | bG0 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp9, plain, (spl5 | spl11 | spl13), inference(avatar_split_clause, [status(thm)], [c11, sdef5, sdef11, sdef13])).
fof(f2, axiom, (bG2 <=> ((bG1 & f2(tt)) | (~ (bG1) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG2])])).
fof(f2_nnf, plain, ((~(bG2) | ((bG1 & f2(tt)) | (~(bG1) & f2(ff)))) & (bG2 | ((~(bG1) | ~(f2(tt))) & (bG1 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ((~(bG2) | ((bG1 & f2(tt)) | (~(bG1) & f2(ff)))) & (bG2 | ((~(bG1) | ~(f2(tt))) & (bG1 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c13, plain, ~bG2 | bG1 | f2(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp10, plain, (spl9 | spl11 | spl14), inference(avatar_split_clause, [status(thm)], [c13, sdef9, sdef11, sdef14])).
cnf(c14, plain, ~bG2 | f2(tt) | ~bG1, inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp11, plain, (spl8 | spl10 | spl14), inference(avatar_split_clause, [status(thm)], [c14, sdef8, sdef10, sdef14])).
cnf(c16, plain, bG2 | ~bG1 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp13, plain, (spl8 | spl12 | spl15), inference(avatar_split_clause, [status(thm)], [c16, sdef8, sdef12, sdef15])).
cnf(c17, plain, bG2 | bG1 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp14, plain, (spl11 | spl13 | spl15), inference(avatar_split_clause, [status(thm)], [c17, sdef11, sdef13, sdef15])).
fof(f3, axiom, (bG3 <=> ((bG2 & f2(tt)) | (~ (bG2) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG3])])).
fof(f3_nnf, plain, ((~(bG3) | ((bG2 & f2(tt)) | (~(bG2) & f2(ff)))) & (bG3 | ((~(bG2) | ~(f2(tt))) & (bG2 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f3])).
fof(f3_sk, plain, ((~(bG3) | ((bG2 & f2(tt)) | (~(bG2) & f2(ff)))) & (bG3 | ((~(bG2) | ~(f2(tt))) & (bG2 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c19, plain, ~bG3 | bG2 | f2(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp15, plain, (spl9 | spl15 | spl16), inference(avatar_split_clause, [status(thm)], [c19, sdef9, sdef15, sdef16])).
cnf(c20, plain, ~bG3 | f2(tt) | ~bG2, inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp16, plain, (spl10 | spl14 | spl16), inference(avatar_split_clause, [status(thm)], [c20, sdef10, sdef14, sdef16])).
cnf(c22, plain, bG3 | ~bG2 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp18, plain, (spl12 | spl14 | spl17), inference(avatar_split_clause, [status(thm)], [c22, sdef12, sdef14, sdef17])).
cnf(c23, plain, bG3 | bG2 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp19, plain, (spl13 | spl15 | spl17), inference(avatar_split_clause, [status(thm)], [c23, sdef13, sdef15, sdef17])).
fof(f4, axiom, (bG4 <=> ((bG3 & f1(tt)) | (~ (bG3) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG4])])).
fof(f4_nnf, plain, ((~(bG4) | ((bG3 & f1(tt)) | (~(bG3) & f1(ff)))) & (bG4 | ((~(bG3) | ~(f1(tt))) & (bG3 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ((~(bG4) | ((bG3 & f1(tt)) | (~(bG3) & f1(ff)))) & (bG4 | ((~(bG3) | ~(f1(tt))) & (bG3 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f4_nnf])).
cnf(c25, plain, ~bG4 | bG3 | f1(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp20, plain, (spl17 | spl18 | spl19), inference(avatar_split_clause, [status(thm)], [c25, sdef17, sdef18, sdef19])).
cnf(c26, plain, ~bG4 | f1(tt) | ~bG3, inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp21, plain, (spl16 | spl18 | spl20), inference(avatar_split_clause, [status(thm)], [c26, sdef16, sdef18, sdef20])).
cnf(c28, plain, bG4 | ~bG3 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp23, plain, (spl16 | spl21 | spl22), inference(avatar_split_clause, [status(thm)], [c28, sdef16, sdef21, sdef22])).
cnf(c29, plain, bG4 | bG3 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp24, plain, (spl17 | spl21 | spl23), inference(avatar_split_clause, [status(thm)], [c29, sdef17, sdef21, sdef23])).
fof(f5, axiom, (bG5 <=> ((bG4 & f0(tt)) | (~ (bG4) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG5])])).
fof(f5_nnf, plain, ((~(bG5) | ((bG4 & f0(tt)) | (~(bG4) & f0(ff)))) & (bG5 | ((~(bG4) | ~(f0(tt))) & (bG4 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ((~(bG5) | ((bG4 & f0(tt)) | (~(bG4) & f0(ff)))) & (bG5 | ((~(bG4) | ~(f0(tt))) & (bG4 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c31, plain, ~bG5 | bG4 | f0(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp25, plain, (spl21 | spl24 | spl25), inference(avatar_split_clause, [status(thm)], [c31, sdef21, sdef24, sdef25])).
cnf(c32, plain, ~bG5 | f0(tt) | ~bG4, inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp26, plain, (spl18 | spl24 | spl26), inference(avatar_split_clause, [status(thm)], [c32, sdef18, sdef24, sdef26])).
cnf(c34, plain, bG5 | ~bG4 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp28, plain, (spl18 | spl27 | spl28), inference(avatar_split_clause, [status(thm)], [c34, sdef18, sdef27, sdef28])).
cnf(c35, plain, bG5 | bG4 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp29, plain, (spl21 | spl27 | spl29), inference(avatar_split_clause, [status(thm)], [c35, sdef21, sdef27, sdef29])).
fof(f6, axiom, (bG6 <=> ((bG5 & f0(tt)) | (~ (bG5) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG6])])).
fof(f6_nnf, plain, ((~(bG6) | ((bG5 & f0(tt)) | (~(bG5) & f0(ff)))) & (bG6 | ((~(bG5) | ~(f0(tt))) & (bG5 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ((~(bG6) | ((bG5 & f0(tt)) | (~(bG5) & f0(ff)))) & (bG6 | ((~(bG5) | ~(f0(tt))) & (bG5 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c37, plain, ~bG6 | bG5 | f0(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp30, plain, (spl25 | spl27 | spl30), inference(avatar_split_clause, [status(thm)], [c37, sdef25, sdef27, sdef30])).
cnf(c38, plain, ~bG6 | f0(tt) | ~bG5, inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp31, plain, (spl24 | spl26 | spl30), inference(avatar_split_clause, [status(thm)], [c38, sdef24, sdef26, sdef30])).
cnf(c40, plain, bG6 | ~bG5 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp33, plain, (spl24 | spl28 | spl31), inference(avatar_split_clause, [status(thm)], [c40, sdef24, sdef28, sdef31])).
cnf(c41, plain, bG6 | bG5 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp34, plain, (spl27 | spl29 | spl31), inference(avatar_split_clause, [status(thm)], [c41, sdef27, sdef29, sdef31])).
fof(f7, axiom, (bG7 <=> ((x & f3(tt)) | (~ (x) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG7])])).
fof(f7_nnf, plain, ((~(bG7) | ((x & f3(tt)) | (~(x) & f3(ff)))) & (bG7 | ((~(x) | ~(f3(tt))) & (x | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ((~(bG7) | ((x & f3(tt)) | (~(x) & f3(ff)))) & (bG7 | ((~(x) | ~(f3(tt))) & (x | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c43, plain, ~bG7 | x | f3(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp35, plain, (spl1 | spl2 | spl32), inference(avatar_split_clause, [status(thm)], [c43, sdef1, sdef2, sdef32])).
cnf(c44, plain, ~bG7 | f3(tt) | ~x, inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp36, plain, (spl3 | spl4 | spl32), inference(avatar_split_clause, [status(thm)], [c44, sdef3, sdef4, sdef32])).
cnf(c46, plain, bG7 | ~x | ~f3(tt), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp38, plain, (spl4 | spl6 | spl33), inference(avatar_split_clause, [status(thm)], [c46, sdef4, sdef6, sdef33])).
cnf(c47, plain, bG7 | x | ~f3(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp39, plain, (spl1 | spl7 | spl33), inference(avatar_split_clause, [status(thm)], [c47, sdef1, sdef7, sdef33])).
fof(f8, axiom, (bG8 <=> ((bG7 & f3(tt)) | (~ (bG7) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG8])])).
fof(f8_nnf, plain, ((~(bG8) | ((bG7 & f3(tt)) | (~(bG7) & f3(ff)))) & (bG8 | ((~(bG7) | ~(f3(tt))) & (bG7 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f8])).
fof(f8_sk, plain, ((~(bG8) | ((bG7 & f3(tt)) | (~(bG7) & f3(ff)))) & (bG8 | ((~(bG7) | ~(f3(tt))) & (bG7 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f8_nnf])).
cnf(c49, plain, ~bG8 | bG7 | f3(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp40, plain, (spl2 | spl33 | spl34), inference(avatar_split_clause, [status(thm)], [c49, sdef2, sdef33, sdef34])).
cnf(c50, plain, ~bG8 | f3(tt) | ~bG7, inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp41, plain, (spl3 | spl32 | spl34), inference(avatar_split_clause, [status(thm)], [c50, sdef3, sdef32, sdef34])).
cnf(c52, plain, bG8 | ~bG7 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp43, plain, (spl6 | spl32 | spl35), inference(avatar_split_clause, [status(thm)], [c52, sdef6, sdef32, sdef35])).
cnf(c53, plain, bG8 | bG7 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp44, plain, (spl7 | spl33 | spl35), inference(avatar_split_clause, [status(thm)], [c53, sdef7, sdef33, sdef35])).
fof(f9, axiom, (bG9 <=> ((bG8 & f3(tt)) | (~ (bG8) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG9])])).
fof(f9_nnf, plain, ((~(bG9) | ((bG8 & f3(tt)) | (~(bG8) & f3(ff)))) & (bG9 | ((~(bG8) | ~(f3(tt))) & (bG8 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f9])).
fof(f9_sk, plain, ((~(bG9) | ((bG8 & f3(tt)) | (~(bG8) & f3(ff)))) & (bG9 | ((~(bG8) | ~(f3(tt))) & (bG8 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f9_nnf])).
cnf(c55, plain, ~bG9 | bG8 | f3(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp45, plain, (spl2 | spl35 | spl36), inference(avatar_split_clause, [status(thm)], [c55, sdef2, sdef35, sdef36])).
cnf(c56, plain, ~bG9 | f3(tt) | ~bG8, inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp46, plain, (spl3 | spl34 | spl36), inference(avatar_split_clause, [status(thm)], [c56, sdef3, sdef34, sdef36])).
cnf(c58, plain, bG9 | ~bG8 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp48, plain, (spl6 | spl34 | spl37), inference(avatar_split_clause, [status(thm)], [c58, sdef6, sdef34, sdef37])).
cnf(c59, plain, bG9 | bG8 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp49, plain, (spl7 | spl35 | spl37), inference(avatar_split_clause, [status(thm)], [c59, sdef7, sdef35, sdef37])).
fof(f10, axiom, (bG10 <=> ((bG9 & f2(tt)) | (~ (bG9) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG10])])).
fof(f10_nnf, plain, ((~(bG10) | ((bG9 & f2(tt)) | (~(bG9) & f2(ff)))) & (bG10 | ((~(bG9) | ~(f2(tt))) & (bG9 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f10])).
fof(f10_sk, plain, ((~(bG10) | ((bG9 & f2(tt)) | (~(bG9) & f2(ff)))) & (bG10 | ((~(bG9) | ~(f2(tt))) & (bG9 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f10_nnf])).
cnf(c61, plain, ~bG10 | bG9 | f2(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp50, plain, (spl9 | spl37 | spl38), inference(avatar_split_clause, [status(thm)], [c61, sdef9, sdef37, sdef38])).
cnf(c62, plain, ~bG10 | f2(tt) | ~bG9, inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp51, plain, (spl10 | spl36 | spl38), inference(avatar_split_clause, [status(thm)], [c62, sdef10, sdef36, sdef38])).
cnf(c64, plain, bG10 | ~bG9 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp53, plain, (spl12 | spl36 | spl39), inference(avatar_split_clause, [status(thm)], [c64, sdef12, sdef36, sdef39])).
cnf(c65, plain, bG10 | bG9 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp54, plain, (spl13 | spl37 | spl39), inference(avatar_split_clause, [status(thm)], [c65, sdef13, sdef37, sdef39])).
fof(f11, axiom, (bG11 <=> ((bG10 & f1(tt)) | (~ (bG10) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG11])])).
fof(f11_nnf, plain, ((~(bG11) | ((bG10 & f1(tt)) | (~(bG10) & f1(ff)))) & (bG11 | ((~(bG10) | ~(f1(tt))) & (bG10 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f11])).
fof(f11_sk, plain, ((~(bG11) | ((bG10 & f1(tt)) | (~(bG10) & f1(ff)))) & (bG11 | ((~(bG10) | ~(f1(tt))) & (bG10 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f11_nnf])).
cnf(c67, plain, ~bG11 | bG10 | f1(ff), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp55, plain, (spl19 | spl39 | spl40), inference(avatar_split_clause, [status(thm)], [c67, sdef19, sdef39, sdef40])).
cnf(c68, plain, ~bG11 | f1(tt) | ~bG10, inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp56, plain, (spl20 | spl38 | spl40), inference(avatar_split_clause, [status(thm)], [c68, sdef20, sdef38, sdef40])).
cnf(c70, plain, bG11 | ~bG10 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp58, plain, (spl22 | spl38 | spl41), inference(avatar_split_clause, [status(thm)], [c70, sdef22, sdef38, sdef41])).
cnf(c71, plain, bG11 | bG10 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp59, plain, (spl23 | spl39 | spl41), inference(avatar_split_clause, [status(thm)], [c71, sdef23, sdef39, sdef41])).
fof(f12, axiom, (bG12 <=> ((bG11 & f1(tt)) | (~ (bG11) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG12])])).
fof(f12_nnf, plain, ((~(bG12) | ((bG11 & f1(tt)) | (~(bG11) & f1(ff)))) & (bG12 | ((~(bG11) | ~(f1(tt))) & (bG11 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f12])).
fof(f12_sk, plain, ((~(bG12) | ((bG11 & f1(tt)) | (~(bG11) & f1(ff)))) & (bG12 | ((~(bG11) | ~(f1(tt))) & (bG11 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f12_nnf])).
cnf(c73, plain, ~bG12 | bG11 | f1(ff), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp60, plain, (spl19 | spl41 | spl42), inference(avatar_split_clause, [status(thm)], [c73, sdef19, sdef41, sdef42])).
cnf(c74, plain, ~bG12 | f1(tt) | ~bG11, inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp61, plain, (spl20 | spl40 | spl42), inference(avatar_split_clause, [status(thm)], [c74, sdef20, sdef40, sdef42])).
cnf(c76, plain, bG12 | ~bG11 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp63, plain, (spl22 | spl40 | spl43), inference(avatar_split_clause, [status(thm)], [c76, sdef22, sdef40, sdef43])).
cnf(c77, plain, bG12 | bG11 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp64, plain, (spl23 | spl41 | spl43), inference(avatar_split_clause, [status(thm)], [c77, sdef23, sdef41, sdef43])).
fof(f13, axiom, (bG13 <=> ((bG12 & f1(tt)) | (~ (bG12) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG13])])).
fof(f13_nnf, plain, ((~(bG13) | ((bG12 & f1(tt)) | (~(bG12) & f1(ff)))) & (bG13 | ((~(bG12) | ~(f1(tt))) & (bG12 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f13])).
fof(f13_sk, plain, ((~(bG13) | ((bG12 & f1(tt)) | (~(bG12) & f1(ff)))) & (bG13 | ((~(bG12) | ~(f1(tt))) & (bG12 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f13_nnf])).
cnf(c79, plain, ~bG13 | bG12 | f1(ff), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp65, plain, (spl19 | spl43 | spl44), inference(avatar_split_clause, [status(thm)], [c79, sdef19, sdef43, sdef44])).
cnf(c80, plain, ~bG13 | f1(tt) | ~bG12, inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp66, plain, (spl20 | spl42 | spl44), inference(avatar_split_clause, [status(thm)], [c80, sdef20, sdef42, sdef44])).
cnf(c82, plain, bG13 | ~bG12 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp68, plain, (spl22 | spl42 | spl45), inference(avatar_split_clause, [status(thm)], [c82, sdef22, sdef42, sdef45])).
cnf(c83, plain, bG13 | bG12 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp69, plain, (spl23 | spl43 | spl45), inference(avatar_split_clause, [status(thm)], [c83, sdef23, sdef43, sdef45])).
fof(f14, conjecture, (((bG6 & f0(tt)) | (~ (bG6) & f0(ff))) <=> ((bG13 & f0(tt)) | (~ (bG13) & f0(ff)))), file('input', kaminski4)).
fof(f14_neg, negated_conjecture, ~((((bG6 & f0(tt)) | (~ (bG6) & f0(ff))) <=> ((bG13 & f0(tt)) | (~ (bG13) & f0(ff))))), inference(negated_conjecture, [status(cth)], [f14])).
fof(f14_nnf, plain, ((((bG6 & f0(tt)) | (~(bG6) & f0(ff))) & ((~(bG13) | ~(f0(tt))) & (bG13 | ~(f0(ff))))) | (((~(bG6) | ~(f0(tt))) & (bG6 | ~(f0(ff)))) & ((bG13 & f0(tt)) | (~(bG13) & f0(ff))))), inference(nnf_transformation, [status(thm)], [f14_neg])).
fof(f14_sk, plain, ((((bG6 & f0(tt)) | (~(bG6) & f0(ff))) & ((~(bG13) | ~(f0(tt))) & (bG13 | ~(f0(ff))))) | (((~(bG6) | ~(f0(tt))) & (bG6 | ~(f0(ff)))) & ((bG13 & f0(tt)) | (~(bG13) & f0(ff))))), inference(skolemisation, [status(esa)], [f14_nnf])).
cnf(c84, plain, def0 | ~bG6 | ~f0(tt), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f14_sk])).
cnf(ssp70, plain, (spl28 | spl30 | spl46), inference(avatar_split_clause, [status(thm)], [c84, sdef28, sdef30, sdef46])).
cnf(c85, plain, def0 | bG6 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp71, plain, (spl29 | spl31 | spl46), inference(avatar_split_clause, [status(thm)], [c85, sdef29, sdef31, sdef46])).
cnf(c87, plain, def0 | bG13 | f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp72, plain, (spl25 | spl45 | spl46), inference(avatar_split_clause, [status(thm)], [c87, sdef25, sdef45, sdef46])).
cnf(c88, plain, def0 | f0(tt) | ~bG13, inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp73, plain, (spl26 | spl44 | spl46), inference(avatar_split_clause, [status(thm)], [c88, sdef26, sdef44, sdef46])).
cnf(c91, plain, ~def0 | bG6 | f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp75, plain, (spl25 | spl31 | spl47), inference(avatar_split_clause, [status(thm)], [c91, sdef25, sdef31, sdef47])).
cnf(c92, plain, ~def0 | f0(tt) | ~bG6, inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp76, plain, (spl26 | spl30 | spl47), inference(avatar_split_clause, [status(thm)], [c92, sdef26, sdef30, sdef47])).
cnf(c94, plain, ~def0 | ~bG13 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp78, plain, (spl28 | spl44 | spl47), inference(avatar_split_clause, [status(thm)], [c94, sdef28, sdef44, sdef47])).
cnf(c95, plain, ~def0 | bG13 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp79, plain, (spl29 | spl45 | spl47), inference(avatar_split_clause, [status(thm)], [c95, sdef29, sdef45, sdef47])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp3, ssp4, ssp5, ssp6, ssp8, ssp9, ssp10, ssp11, ssp13, ssp14, ssp15, ssp16, ssp18, ssp19, ssp20, ssp21, ssp23, ssp24, ssp25, ssp26, ssp28, ssp29, ssp30, ssp31, ssp33, ssp34, ssp35, ssp36, ssp38, ssp39, ssp40, ssp41, ssp43, ssp44, ssp45, ssp46, ssp48, ssp49, ssp50, ssp51, ssp53, ssp54, ssp55, ssp56, ssp58, ssp59, ssp60, ssp61, ssp63, ssp64, ssp65, ssp66, ssp68, ssp69, ssp70, ssp71, ssp72, ssp73, ssp75, ssp76, ssp78, ssp79, sct0, sct1, sct2, sct3, sct4, sct5, sct6, sct7, sct8, sct9, sct10, sct11, sct12, sct13, sct14, sct15, sct16, sct17, sct18, sct19, sct20, sct21, sct22, sct23])).
% SZS output end Proof for input
% SZS output end Proof for input
