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
fof(sdef6, definition, (spl6 <=> (~f7(tt))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p11, plain, (~f7(tt) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
fof(sdef3, definition, (spl3 <=> (f7(tt))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p5, plain, (f7(tt) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
cnf(p13, plain, ($false | ~spl3 | ~spl6), inference(resolution, [status(thm)], [p11, p5])).
cnf(sct2, plain, (~spl3 | ~spl6), inference(avatar_contradiction_clause, [status(thm)], [p13])).
fof(sdef7, definition, (spl7 <=> (~f7(ff))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p15, plain, (~f7(ff) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
fof(sdef2, definition, (spl2 <=> (f7(ff))), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p3, plain, (f7(ff) | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
cnf(p16, plain, ($false | ~spl2 | ~spl7), inference(resolution, [status(thm)], [p15, p3])).
cnf(sct3, plain, (~spl2 | ~spl7), inference(avatar_contradiction_clause, [status(thm)], [p16])).
fof(sdef11, definition, (spl11 <=> (bG1)), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p24, plain, (bG1 | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
fof(sdef8, definition, (spl8 <=> (~bG1)), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p18, plain, (~bG1 | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p26, plain, ($false | ~spl8 | ~spl11), inference(resolution, [status(thm)], [p24, p18])).
cnf(sct4, plain, (~spl8 | ~spl11), inference(avatar_contradiction_clause, [status(thm)], [p26])).
fof(sdef12, definition, (spl12 <=> (~f6(tt))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p25, plain, (~f6(tt) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef10, definition, (spl10 <=> (f6(tt))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p21, plain, (f6(tt) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
cnf(p27, plain, ($false | ~spl10 | ~spl12), inference(resolution, [status(thm)], [p25, p21])).
cnf(sct5, plain, (~spl10 | ~spl12), inference(avatar_contradiction_clause, [status(thm)], [p27])).
fof(sdef13, definition, (spl13 <=> (~f6(ff))), introduced(definition, [new_symbols(naming, [spl13])], [avatar_definition])).
cnf(p29, plain, (~f6(ff) | ~spl13), inference(avatar_component_clause, [status(thm)], [sdef13])).
fof(sdef9, definition, (spl9 <=> (f6(ff))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p19, plain, (f6(ff) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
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
fof(sdef22, definition, (spl22 <=> (~f5(tt))), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
cnf(p55, plain, (~f5(tt) | ~spl22), inference(avatar_component_clause, [status(thm)], [sdef22])).
fof(sdef20, definition, (spl20 <=> (f5(tt))), introduced(definition, [new_symbols(naming, [spl20])], [avatar_definition])).
cnf(p51, plain, (f5(tt) | ~spl20), inference(avatar_component_clause, [status(thm)], [sdef20])).
cnf(p57, plain, ($false | ~spl20 | ~spl22), inference(resolution, [status(thm)], [p55, p51])).
cnf(sct10, plain, (~spl20 | ~spl22), inference(avatar_contradiction_clause, [status(thm)], [p57])).
fof(sdef23, definition, (spl23 <=> (~f5(ff))), introduced(definition, [new_symbols(naming, [spl23])], [avatar_definition])).
cnf(p59, plain, (~f5(ff) | ~spl23), inference(avatar_component_clause, [status(thm)], [sdef23])).
fof(sdef19, definition, (spl19 <=> (f5(ff))), introduced(definition, [new_symbols(naming, [spl19])], [avatar_definition])).
cnf(p49, plain, (f5(ff) | ~spl19), inference(avatar_component_clause, [status(thm)], [sdef19])).
cnf(p60, plain, ($false | ~spl19 | ~spl23), inference(resolution, [status(thm)], [p59, p49])).
cnf(sct11, plain, (~spl19 | ~spl23), inference(avatar_contradiction_clause, [status(thm)], [p60])).
fof(sdef27, definition, (spl27 <=> (bG5)), introduced(definition, [new_symbols(naming, [spl27])], [avatar_definition])).
cnf(p68, plain, (bG5 | ~spl27), inference(avatar_component_clause, [status(thm)], [sdef27])).
fof(sdef24, definition, (spl24 <=> (~bG5)), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
cnf(p62, plain, (~bG5 | ~spl24), inference(avatar_component_clause, [status(thm)], [sdef24])).
cnf(p70, plain, ($false | ~spl24 | ~spl27), inference(resolution, [status(thm)], [p68, p62])).
cnf(sct12, plain, (~spl24 | ~spl27), inference(avatar_contradiction_clause, [status(thm)], [p70])).
fof(sdef28, definition, (spl28 <=> (~f4(tt))), introduced(definition, [new_symbols(naming, [spl28])], [avatar_definition])).
cnf(p69, plain, (~f4(tt) | ~spl28), inference(avatar_component_clause, [status(thm)], [sdef28])).
fof(sdef26, definition, (spl26 <=> (f4(tt))), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
cnf(p65, plain, (f4(tt) | ~spl26), inference(avatar_component_clause, [status(thm)], [sdef26])).
cnf(p71, plain, ($false | ~spl26 | ~spl28), inference(resolution, [status(thm)], [p69, p65])).
cnf(sct13, plain, (~spl26 | ~spl28), inference(avatar_contradiction_clause, [status(thm)], [p71])).
fof(sdef29, definition, (spl29 <=> (~f4(ff))), introduced(definition, [new_symbols(naming, [spl29])], [avatar_definition])).
cnf(p73, plain, (~f4(ff) | ~spl29), inference(avatar_component_clause, [status(thm)], [sdef29])).
fof(sdef25, definition, (spl25 <=> (f4(ff))), introduced(definition, [new_symbols(naming, [spl25])], [avatar_definition])).
cnf(p63, plain, (f4(ff) | ~spl25), inference(avatar_component_clause, [status(thm)], [sdef25])).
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
fof(sdef37, definition, (spl37 <=> (bG8)), introduced(definition, [new_symbols(naming, [spl37])], [avatar_definition])).
cnf(p98, plain, (bG8 | ~spl37), inference(avatar_component_clause, [status(thm)], [sdef37])).
fof(sdef34, definition, (spl34 <=> (~bG8)), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
cnf(p92, plain, (~bG8 | ~spl34), inference(avatar_component_clause, [status(thm)], [sdef34])).
cnf(p100, plain, ($false | ~spl34 | ~spl37), inference(resolution, [status(thm)], [p98, p92])).
cnf(sct17, plain, (~spl34 | ~spl37), inference(avatar_contradiction_clause, [status(thm)], [p100])).
fof(sdef38, definition, (spl38 <=> (~f3(tt))), introduced(definition, [new_symbols(naming, [spl38])], [avatar_definition])).
cnf(p99, plain, (~f3(tt) | ~spl38), inference(avatar_component_clause, [status(thm)], [sdef38])).
fof(sdef36, definition, (spl36 <=> (f3(tt))), introduced(definition, [new_symbols(naming, [spl36])], [avatar_definition])).
cnf(p95, plain, (f3(tt) | ~spl36), inference(avatar_component_clause, [status(thm)], [sdef36])).
cnf(p101, plain, ($false | ~spl36 | ~spl38), inference(resolution, [status(thm)], [p99, p95])).
cnf(sct18, plain, (~spl36 | ~spl38), inference(avatar_contradiction_clause, [status(thm)], [p101])).
fof(sdef39, definition, (spl39 <=> (~f3(ff))), introduced(definition, [new_symbols(naming, [spl39])], [avatar_definition])).
cnf(p103, plain, (~f3(ff) | ~spl39), inference(avatar_component_clause, [status(thm)], [sdef39])).
fof(sdef35, definition, (spl35 <=> (f3(ff))), introduced(definition, [new_symbols(naming, [spl35])], [avatar_definition])).
cnf(p93, plain, (f3(ff) | ~spl35), inference(avatar_component_clause, [status(thm)], [sdef35])).
cnf(p104, plain, ($false | ~spl35 | ~spl39), inference(resolution, [status(thm)], [p103, p93])).
cnf(sct19, plain, (~spl35 | ~spl39), inference(avatar_contradiction_clause, [status(thm)], [p104])).
fof(sdef43, definition, (spl43 <=> (bG9)), introduced(definition, [new_symbols(naming, [spl43])], [avatar_definition])).
cnf(p112, plain, (bG9 | ~spl43), inference(avatar_component_clause, [status(thm)], [sdef43])).
fof(sdef40, definition, (spl40 <=> (~bG9)), introduced(definition, [new_symbols(naming, [spl40])], [avatar_definition])).
cnf(p106, plain, (~bG9 | ~spl40), inference(avatar_component_clause, [status(thm)], [sdef40])).
cnf(p114, plain, ($false | ~spl40 | ~spl43), inference(resolution, [status(thm)], [p112, p106])).
cnf(sct20, plain, (~spl40 | ~spl43), inference(avatar_contradiction_clause, [status(thm)], [p114])).
fof(sdef44, definition, (spl44 <=> (~f2(tt))), introduced(definition, [new_symbols(naming, [spl44])], [avatar_definition])).
cnf(p113, plain, (~f2(tt) | ~spl44), inference(avatar_component_clause, [status(thm)], [sdef44])).
fof(sdef42, definition, (spl42 <=> (f2(tt))), introduced(definition, [new_symbols(naming, [spl42])], [avatar_definition])).
cnf(p109, plain, (f2(tt) | ~spl42), inference(avatar_component_clause, [status(thm)], [sdef42])).
cnf(p115, plain, ($false | ~spl42 | ~spl44), inference(resolution, [status(thm)], [p113, p109])).
cnf(sct21, plain, (~spl42 | ~spl44), inference(avatar_contradiction_clause, [status(thm)], [p115])).
fof(sdef45, definition, (spl45 <=> (~f2(ff))), introduced(definition, [new_symbols(naming, [spl45])], [avatar_definition])).
cnf(p117, plain, (~f2(ff) | ~spl45), inference(avatar_component_clause, [status(thm)], [sdef45])).
fof(sdef41, definition, (spl41 <=> (f2(ff))), introduced(definition, [new_symbols(naming, [spl41])], [avatar_definition])).
cnf(p107, plain, (f2(ff) | ~spl41), inference(avatar_component_clause, [status(thm)], [sdef41])).
cnf(p118, plain, ($false | ~spl41 | ~spl45), inference(resolution, [status(thm)], [p117, p107])).
cnf(sct22, plain, (~spl41 | ~spl45), inference(avatar_contradiction_clause, [status(thm)], [p118])).
fof(sdef47, definition, (spl47 <=> (bG10)), introduced(definition, [new_symbols(naming, [spl47])], [avatar_definition])).
cnf(p124, plain, (bG10 | ~spl47), inference(avatar_component_clause, [status(thm)], [sdef47])).
fof(sdef46, definition, (spl46 <=> (~bG10)), introduced(definition, [new_symbols(naming, [spl46])], [avatar_definition])).
cnf(p120, plain, (~bG10 | ~spl46), inference(avatar_component_clause, [status(thm)], [sdef46])).
cnf(p125, plain, ($false | ~spl46 | ~spl47), inference(resolution, [status(thm)], [p124, p120])).
cnf(sct23, plain, (~spl46 | ~spl47), inference(avatar_contradiction_clause, [status(thm)], [p125])).
fof(sdef49, definition, (spl49 <=> (bG11)), introduced(definition, [new_symbols(naming, [spl49])], [avatar_definition])).
cnf(p132, plain, (bG11 | ~spl49), inference(avatar_component_clause, [status(thm)], [sdef49])).
fof(sdef48, definition, (spl48 <=> (~bG11)), introduced(definition, [new_symbols(naming, [spl48])], [avatar_definition])).
cnf(p128, plain, (~bG11 | ~spl48), inference(avatar_component_clause, [status(thm)], [sdef48])).
cnf(p133, plain, ($false | ~spl48 | ~spl49), inference(resolution, [status(thm)], [p132, p128])).
cnf(sct24, plain, (~spl48 | ~spl49), inference(avatar_contradiction_clause, [status(thm)], [p133])).
fof(sdef53, definition, (spl53 <=> (bG12)), introduced(definition, [new_symbols(naming, [spl53])], [avatar_definition])).
cnf(p142, plain, (bG12 | ~spl53), inference(avatar_component_clause, [status(thm)], [sdef53])).
fof(sdef50, definition, (spl50 <=> (~bG12)), introduced(definition, [new_symbols(naming, [spl50])], [avatar_definition])).
cnf(p136, plain, (~bG12 | ~spl50), inference(avatar_component_clause, [status(thm)], [sdef50])).
cnf(p144, plain, ($false | ~spl50 | ~spl53), inference(resolution, [status(thm)], [p142, p136])).
cnf(sct25, plain, (~spl50 | ~spl53), inference(avatar_contradiction_clause, [status(thm)], [p144])).
fof(sdef54, definition, (spl54 <=> (~f1(tt))), introduced(definition, [new_symbols(naming, [spl54])], [avatar_definition])).
cnf(p143, plain, (~f1(tt) | ~spl54), inference(avatar_component_clause, [status(thm)], [sdef54])).
fof(sdef52, definition, (spl52 <=> (f1(tt))), introduced(definition, [new_symbols(naming, [spl52])], [avatar_definition])).
cnf(p139, plain, (f1(tt) | ~spl52), inference(avatar_component_clause, [status(thm)], [sdef52])).
cnf(p145, plain, ($false | ~spl52 | ~spl54), inference(resolution, [status(thm)], [p143, p139])).
cnf(sct26, plain, (~spl52 | ~spl54), inference(avatar_contradiction_clause, [status(thm)], [p145])).
fof(sdef55, definition, (spl55 <=> (~f1(ff))), introduced(definition, [new_symbols(naming, [spl55])], [avatar_definition])).
cnf(p147, plain, (~f1(ff) | ~spl55), inference(avatar_component_clause, [status(thm)], [sdef55])).
fof(sdef51, definition, (spl51 <=> (f1(ff))), introduced(definition, [new_symbols(naming, [spl51])], [avatar_definition])).
cnf(p137, plain, (f1(ff) | ~spl51), inference(avatar_component_clause, [status(thm)], [sdef51])).
cnf(p148, plain, ($false | ~spl51 | ~spl55), inference(resolution, [status(thm)], [p147, p137])).
cnf(sct27, plain, (~spl51 | ~spl55), inference(avatar_contradiction_clause, [status(thm)], [p148])).
fof(sdef59, definition, (spl59 <=> (bG13)), introduced(definition, [new_symbols(naming, [spl59])], [avatar_definition])).
cnf(p156, plain, (bG13 | ~spl59), inference(avatar_component_clause, [status(thm)], [sdef59])).
fof(sdef56, definition, (spl56 <=> (~bG13)), introduced(definition, [new_symbols(naming, [spl56])], [avatar_definition])).
cnf(p150, plain, (~bG13 | ~spl56), inference(avatar_component_clause, [status(thm)], [sdef56])).
cnf(p158, plain, ($false | ~spl56 | ~spl59), inference(resolution, [status(thm)], [p156, p150])).
cnf(sct28, plain, (~spl56 | ~spl59), inference(avatar_contradiction_clause, [status(thm)], [p158])).
fof(sdef60, definition, (spl60 <=> (~f0(tt))), introduced(definition, [new_symbols(naming, [spl60])], [avatar_definition])).
cnf(p157, plain, (~f0(tt) | ~spl60), inference(avatar_component_clause, [status(thm)], [sdef60])).
fof(sdef58, definition, (spl58 <=> (f0(tt))), introduced(definition, [new_symbols(naming, [spl58])], [avatar_definition])).
cnf(p153, plain, (f0(tt) | ~spl58), inference(avatar_component_clause, [status(thm)], [sdef58])).
cnf(p159, plain, ($false | ~spl58 | ~spl60), inference(resolution, [status(thm)], [p157, p153])).
cnf(sct29, plain, (~spl58 | ~spl60), inference(avatar_contradiction_clause, [status(thm)], [p159])).
fof(sdef61, definition, (spl61 <=> (~f0(ff))), introduced(definition, [new_symbols(naming, [spl61])], [avatar_definition])).
cnf(p161, plain, (~f0(ff) | ~spl61), inference(avatar_component_clause, [status(thm)], [sdef61])).
fof(sdef57, definition, (spl57 <=> (f0(ff))), introduced(definition, [new_symbols(naming, [spl57])], [avatar_definition])).
cnf(p151, plain, (f0(ff) | ~spl57), inference(avatar_component_clause, [status(thm)], [sdef57])).
cnf(p162, plain, ($false | ~spl57 | ~spl61), inference(resolution, [status(thm)], [p161, p151])).
cnf(sct30, plain, (~spl57 | ~spl61), inference(avatar_contradiction_clause, [status(thm)], [p162])).
fof(sdef63, definition, (spl63 <=> (bG14)), introduced(definition, [new_symbols(naming, [spl63])], [avatar_definition])).
cnf(p168, plain, (bG14 | ~spl63), inference(avatar_component_clause, [status(thm)], [sdef63])).
fof(sdef62, definition, (spl62 <=> (~bG14)), introduced(definition, [new_symbols(naming, [spl62])], [avatar_definition])).
cnf(p164, plain, (~bG14 | ~spl62), inference(avatar_component_clause, [status(thm)], [sdef62])).
cnf(p169, plain, ($false | ~spl62 | ~spl63), inference(resolution, [status(thm)], [p168, p164])).
cnf(sct31, plain, (~spl62 | ~spl63), inference(avatar_contradiction_clause, [status(thm)], [p169])).
fof(sdef65, definition, (spl65 <=> (bG15)), introduced(definition, [new_symbols(naming, [spl65])], [avatar_definition])).
cnf(p176, plain, (bG15 | ~spl65), inference(avatar_component_clause, [status(thm)], [sdef65])).
fof(sdef64, definition, (spl64 <=> (~bG15)), introduced(definition, [new_symbols(naming, [spl64])], [avatar_definition])).
cnf(p172, plain, (~bG15 | ~spl64), inference(avatar_component_clause, [status(thm)], [sdef64])).
cnf(p177, plain, ($false | ~spl64 | ~spl65), inference(resolution, [status(thm)], [p176, p172])).
cnf(sct32, plain, (~spl64 | ~spl65), inference(avatar_contradiction_clause, [status(thm)], [p177])).
fof(sdef67, definition, (spl67 <=> (bG16)), introduced(definition, [new_symbols(naming, [spl67])], [avatar_definition])).
cnf(p184, plain, (bG16 | ~spl67), inference(avatar_component_clause, [status(thm)], [sdef67])).
fof(sdef66, definition, (spl66 <=> (~bG16)), introduced(definition, [new_symbols(naming, [spl66])], [avatar_definition])).
cnf(p180, plain, (~bG16 | ~spl66), inference(avatar_component_clause, [status(thm)], [sdef66])).
cnf(p185, plain, ($false | ~spl66 | ~spl67), inference(resolution, [status(thm)], [p184, p180])).
cnf(sct33, plain, (~spl66 | ~spl67), inference(avatar_contradiction_clause, [status(thm)], [p185])).
fof(sdef69, definition, (spl69 <=> (bG17)), introduced(definition, [new_symbols(naming, [spl69])], [avatar_definition])).
cnf(p192, plain, (bG17 | ~spl69), inference(avatar_component_clause, [status(thm)], [sdef69])).
fof(sdef68, definition, (spl68 <=> (~bG17)), introduced(definition, [new_symbols(naming, [spl68])], [avatar_definition])).
cnf(p188, plain, (~bG17 | ~spl68), inference(avatar_component_clause, [status(thm)], [sdef68])).
cnf(p193, plain, ($false | ~spl68 | ~spl69), inference(resolution, [status(thm)], [p192, p188])).
cnf(sct34, plain, (~spl68 | ~spl69), inference(avatar_contradiction_clause, [status(thm)], [p193])).
fof(sdef71, definition, (spl71 <=> (bG18)), introduced(definition, [new_symbols(naming, [spl71])], [avatar_definition])).
cnf(p200, plain, (bG18 | ~spl71), inference(avatar_component_clause, [status(thm)], [sdef71])).
fof(sdef70, definition, (spl70 <=> (~bG18)), introduced(definition, [new_symbols(naming, [spl70])], [avatar_definition])).
cnf(p196, plain, (~bG18 | ~spl70), inference(avatar_component_clause, [status(thm)], [sdef70])).
cnf(p201, plain, ($false | ~spl70 | ~spl71), inference(resolution, [status(thm)], [p200, p196])).
cnf(sct35, plain, (~spl70 | ~spl71), inference(avatar_contradiction_clause, [status(thm)], [p201])).
fof(sdef73, definition, (spl73 <=> (bG19)), introduced(definition, [new_symbols(naming, [spl73])], [avatar_definition])).
cnf(p208, plain, (bG19 | ~spl73), inference(avatar_component_clause, [status(thm)], [sdef73])).
fof(sdef72, definition, (spl72 <=> (~bG19)), introduced(definition, [new_symbols(naming, [spl72])], [avatar_definition])).
cnf(p204, plain, (~bG19 | ~spl72), inference(avatar_component_clause, [status(thm)], [sdef72])).
cnf(p209, plain, ($false | ~spl72 | ~spl73), inference(resolution, [status(thm)], [p208, p204])).
cnf(sct36, plain, (~spl72 | ~spl73), inference(avatar_contradiction_clause, [status(thm)], [p209])).
fof(sdef75, definition, (spl75 <=> (bG20)), introduced(definition, [new_symbols(naming, [spl75])], [avatar_definition])).
cnf(p216, plain, (bG20 | ~spl75), inference(avatar_component_clause, [status(thm)], [sdef75])).
fof(sdef74, definition, (spl74 <=> (~bG20)), introduced(definition, [new_symbols(naming, [spl74])], [avatar_definition])).
cnf(p212, plain, (~bG20 | ~spl74), inference(avatar_component_clause, [status(thm)], [sdef74])).
cnf(p217, plain, ($false | ~spl74 | ~spl75), inference(resolution, [status(thm)], [p216, p212])).
cnf(sct37, plain, (~spl74 | ~spl75), inference(avatar_contradiction_clause, [status(thm)], [p217])).
fof(sdef77, definition, (spl77 <=> (bG21)), introduced(definition, [new_symbols(naming, [spl77])], [avatar_definition])).
cnf(p224, plain, (bG21 | ~spl77), inference(avatar_component_clause, [status(thm)], [sdef77])).
fof(sdef76, definition, (spl76 <=> (~bG21)), introduced(definition, [new_symbols(naming, [spl76])], [avatar_definition])).
cnf(p220, plain, (~bG21 | ~spl76), inference(avatar_component_clause, [status(thm)], [sdef76])).
cnf(p225, plain, ($false | ~spl76 | ~spl77), inference(resolution, [status(thm)], [p224, p220])).
cnf(sct38, plain, (~spl76 | ~spl77), inference(avatar_contradiction_clause, [status(thm)], [p225])).
fof(sdef79, definition, (spl79 <=> (bG22)), introduced(definition, [new_symbols(naming, [spl79])], [avatar_definition])).
cnf(p232, plain, (bG22 | ~spl79), inference(avatar_component_clause, [status(thm)], [sdef79])).
fof(sdef78, definition, (spl78 <=> (~bG22)), introduced(definition, [new_symbols(naming, [spl78])], [avatar_definition])).
cnf(p228, plain, (~bG22 | ~spl78), inference(avatar_component_clause, [status(thm)], [sdef78])).
cnf(p233, plain, ($false | ~spl78 | ~spl79), inference(resolution, [status(thm)], [p232, p228])).
cnf(sct39, plain, (~spl78 | ~spl79), inference(avatar_contradiction_clause, [status(thm)], [p233])).
fof(sdef81, definition, (spl81 <=> (bG23)), introduced(definition, [new_symbols(naming, [spl81])], [avatar_definition])).
cnf(p240, plain, (bG23 | ~spl81), inference(avatar_component_clause, [status(thm)], [sdef81])).
fof(sdef80, definition, (spl80 <=> (~bG23)), introduced(definition, [new_symbols(naming, [spl80])], [avatar_definition])).
cnf(p236, plain, (~bG23 | ~spl80), inference(avatar_component_clause, [status(thm)], [sdef80])).
cnf(p241, plain, ($false | ~spl80 | ~spl81), inference(resolution, [status(thm)], [p240, p236])).
cnf(sct40, plain, (~spl80 | ~spl81), inference(avatar_contradiction_clause, [status(thm)], [p241])).
fof(sdef83, definition, (spl83 <=> (bG24)), introduced(definition, [new_symbols(naming, [spl83])], [avatar_definition])).
cnf(p248, plain, (bG24 | ~spl83), inference(avatar_component_clause, [status(thm)], [sdef83])).
fof(sdef82, definition, (spl82 <=> (~bG24)), introduced(definition, [new_symbols(naming, [spl82])], [avatar_definition])).
cnf(p244, plain, (~bG24 | ~spl82), inference(avatar_component_clause, [status(thm)], [sdef82])).
cnf(p249, plain, ($false | ~spl82 | ~spl83), inference(resolution, [status(thm)], [p248, p244])).
cnf(sct41, plain, (~spl82 | ~spl83), inference(avatar_contradiction_clause, [status(thm)], [p249])).
fof(sdef85, definition, (spl85 <=> (bG25)), introduced(definition, [new_symbols(naming, [spl85])], [avatar_definition])).
cnf(p256, plain, (bG25 | ~spl85), inference(avatar_component_clause, [status(thm)], [sdef85])).
fof(sdef84, definition, (spl84 <=> (~bG25)), introduced(definition, [new_symbols(naming, [spl84])], [avatar_definition])).
cnf(p252, plain, (~bG25 | ~spl84), inference(avatar_component_clause, [status(thm)], [sdef84])).
cnf(p257, plain, ($false | ~spl84 | ~spl85), inference(resolution, [status(thm)], [p256, p252])).
cnf(sct42, plain, (~spl84 | ~spl85), inference(avatar_contradiction_clause, [status(thm)], [p257])).
fof(sdef87, definition, (spl87 <=> (bG26)), introduced(definition, [new_symbols(naming, [spl87])], [avatar_definition])).
cnf(p264, plain, (bG26 | ~spl87), inference(avatar_component_clause, [status(thm)], [sdef87])).
fof(sdef86, definition, (spl86 <=> (~bG26)), introduced(definition, [new_symbols(naming, [spl86])], [avatar_definition])).
cnf(p260, plain, (~bG26 | ~spl86), inference(avatar_component_clause, [status(thm)], [sdef86])).
cnf(p265, plain, ($false | ~spl86 | ~spl87), inference(resolution, [status(thm)], [p264, p260])).
cnf(sct43, plain, (~spl86 | ~spl87), inference(avatar_contradiction_clause, [status(thm)], [p265])).
fof(sdef89, definition, (spl89 <=> (bG27)), introduced(definition, [new_symbols(naming, [spl89])], [avatar_definition])).
cnf(p272, plain, (bG27 | ~spl89), inference(avatar_component_clause, [status(thm)], [sdef89])).
fof(sdef88, definition, (spl88 <=> (~bG27)), introduced(definition, [new_symbols(naming, [spl88])], [avatar_definition])).
cnf(p268, plain, (~bG27 | ~spl88), inference(avatar_component_clause, [status(thm)], [sdef88])).
cnf(p273, plain, ($false | ~spl88 | ~spl89), inference(resolution, [status(thm)], [p272, p268])).
cnf(sct44, plain, (~spl88 | ~spl89), inference(avatar_contradiction_clause, [status(thm)], [p273])).
fof(sdef91, definition, (spl91 <=> (bG28)), introduced(definition, [new_symbols(naming, [spl91])], [avatar_definition])).
cnf(p280, plain, (bG28 | ~spl91), inference(avatar_component_clause, [status(thm)], [sdef91])).
fof(sdef90, definition, (spl90 <=> (~bG28)), introduced(definition, [new_symbols(naming, [spl90])], [avatar_definition])).
cnf(p276, plain, (~bG28 | ~spl90), inference(avatar_component_clause, [status(thm)], [sdef90])).
cnf(p281, plain, ($false | ~spl90 | ~spl91), inference(resolution, [status(thm)], [p280, p276])).
cnf(sct45, plain, (~spl90 | ~spl91), inference(avatar_contradiction_clause, [status(thm)], [p281])).
fof(sdef93, definition, (spl93 <=> (bG29)), introduced(definition, [new_symbols(naming, [spl93])], [avatar_definition])).
cnf(p288, plain, (bG29 | ~spl93), inference(avatar_component_clause, [status(thm)], [sdef93])).
fof(sdef92, definition, (spl92 <=> (~bG29)), introduced(definition, [new_symbols(naming, [spl92])], [avatar_definition])).
cnf(p284, plain, (~bG29 | ~spl92), inference(avatar_component_clause, [status(thm)], [sdef92])).
cnf(p289, plain, ($false | ~spl92 | ~spl93), inference(resolution, [status(thm)], [p288, p284])).
cnf(sct46, plain, (~spl92 | ~spl93), inference(avatar_contradiction_clause, [status(thm)], [p289])).
fof(sdef95, definition, (spl95 <=> (~def0)), introduced(definition, [new_symbols(naming, [spl95])], [avatar_definition])).
cnf(p298, plain, (~def0 | ~spl95), inference(avatar_component_clause, [status(thm)], [sdef95])).
fof(sdef94, definition, (spl94 <=> (def0)), introduced(definition, [new_symbols(naming, [spl94])], [avatar_definition])).
cnf(p292, plain, (def0 | ~spl94), inference(avatar_component_clause, [status(thm)], [sdef94])).
cnf(p299, plain, ($false | ~spl94 | ~spl95), inference(resolution, [status(thm)], [p298, p292])).
cnf(sct47, plain, (~spl94 | ~spl95), inference(avatar_contradiction_clause, [status(thm)], [p299])).
fof(f0, axiom, (bG0 <=> ((x & f7(tt)) | (~ (x) & f7(ff)))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f0_nnf, plain, ((~(bG0) | ((x & f7(tt)) | (~(x) & f7(ff)))) & (bG0 | ((~(x) | ~(f7(tt))) & (x | ~(f7(ff)))))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ((~(bG0) | ((x & f7(tt)) | (~(x) & f7(ff)))) & (bG0 | ((~(x) | ~(f7(tt))) & (x | ~(f7(ff)))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c1, plain, ~bG0 | x | f7(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1 | spl2), inference(avatar_split_clause, [status(thm)], [c1, sdef0, sdef1, sdef2])).
cnf(c2, plain, ~bG0 | f7(tt) | ~x, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp1, plain, (spl0 | spl3 | spl4), inference(avatar_split_clause, [status(thm)], [c2, sdef0, sdef3, sdef4])).
cnf(c4, plain, bG0 | ~x | ~f7(tt), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp3, plain, (spl4 | spl5 | spl6), inference(avatar_split_clause, [status(thm)], [c4, sdef4, sdef5, sdef6])).
cnf(c5, plain, bG0 | x | ~f7(ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp4, plain, (spl1 | spl5 | spl7), inference(avatar_split_clause, [status(thm)], [c5, sdef1, sdef5, sdef7])).
fof(f1, axiom, (bG1 <=> ((bG0 & f6(tt)) | (~ (bG0) & f6(ff)))), introduced(definition, [new_symbols(definition, [bG1])])).
fof(f1_nnf, plain, ((~(bG1) | ((bG0 & f6(tt)) | (~(bG0) & f6(ff)))) & (bG1 | ((~(bG0) | ~(f6(tt))) & (bG0 | ~(f6(ff)))))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ((~(bG1) | ((bG0 & f6(tt)) | (~(bG0) & f6(ff)))) & (bG1 | ((~(bG0) | ~(f6(tt))) & (bG0 | ~(f6(ff)))))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c7, plain, ~bG1 | bG0 | f6(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp5, plain, (spl5 | spl8 | spl9), inference(avatar_split_clause, [status(thm)], [c7, sdef5, sdef8, sdef9])).
cnf(c8, plain, ~bG1 | f6(tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp6, plain, (spl0 | spl8 | spl10), inference(avatar_split_clause, [status(thm)], [c8, sdef0, sdef8, sdef10])).
cnf(c10, plain, bG1 | ~bG0 | ~f6(tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp8, plain, (spl0 | spl11 | spl12), inference(avatar_split_clause, [status(thm)], [c10, sdef0, sdef11, sdef12])).
cnf(c11, plain, bG1 | bG0 | ~f6(ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp9, plain, (spl5 | spl11 | spl13), inference(avatar_split_clause, [status(thm)], [c11, sdef5, sdef11, sdef13])).
fof(f2, axiom, (bG2 <=> ((bG1 & f6(tt)) | (~ (bG1) & f6(ff)))), introduced(definition, [new_symbols(definition, [bG2])])).
fof(f2_nnf, plain, ((~(bG2) | ((bG1 & f6(tt)) | (~(bG1) & f6(ff)))) & (bG2 | ((~(bG1) | ~(f6(tt))) & (bG1 | ~(f6(ff)))))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ((~(bG2) | ((bG1 & f6(tt)) | (~(bG1) & f6(ff)))) & (bG2 | ((~(bG1) | ~(f6(tt))) & (bG1 | ~(f6(ff)))))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c13, plain, ~bG2 | bG1 | f6(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp10, plain, (spl9 | spl11 | spl14), inference(avatar_split_clause, [status(thm)], [c13, sdef9, sdef11, sdef14])).
cnf(c14, plain, ~bG2 | f6(tt) | ~bG1, inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp11, plain, (spl8 | spl10 | spl14), inference(avatar_split_clause, [status(thm)], [c14, sdef8, sdef10, sdef14])).
cnf(c16, plain, bG2 | ~bG1 | ~f6(tt), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp13, plain, (spl8 | spl12 | spl15), inference(avatar_split_clause, [status(thm)], [c16, sdef8, sdef12, sdef15])).
cnf(c17, plain, bG2 | bG1 | ~f6(ff), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(ssp14, plain, (spl11 | spl13 | spl15), inference(avatar_split_clause, [status(thm)], [c17, sdef11, sdef13, sdef15])).
fof(f3, axiom, (bG3 <=> ((bG2 & f6(tt)) | (~ (bG2) & f6(ff)))), introduced(definition, [new_symbols(definition, [bG3])])).
fof(f3_nnf, plain, ((~(bG3) | ((bG2 & f6(tt)) | (~(bG2) & f6(ff)))) & (bG3 | ((~(bG2) | ~(f6(tt))) & (bG2 | ~(f6(ff)))))), inference(nnf_transformation, [status(thm)], [f3])).
fof(f3_sk, plain, ((~(bG3) | ((bG2 & f6(tt)) | (~(bG2) & f6(ff)))) & (bG3 | ((~(bG2) | ~(f6(tt))) & (bG2 | ~(f6(ff)))))), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c19, plain, ~bG3 | bG2 | f6(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp15, plain, (spl9 | spl15 | spl16), inference(avatar_split_clause, [status(thm)], [c19, sdef9, sdef15, sdef16])).
cnf(c20, plain, ~bG3 | f6(tt) | ~bG2, inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp16, plain, (spl10 | spl14 | spl16), inference(avatar_split_clause, [status(thm)], [c20, sdef10, sdef14, sdef16])).
cnf(c22, plain, bG3 | ~bG2 | ~f6(tt), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp18, plain, (spl12 | spl14 | spl17), inference(avatar_split_clause, [status(thm)], [c22, sdef12, sdef14, sdef17])).
cnf(c23, plain, bG3 | bG2 | ~f6(ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(ssp19, plain, (spl13 | spl15 | spl17), inference(avatar_split_clause, [status(thm)], [c23, sdef13, sdef15, sdef17])).
fof(f4, axiom, (bG4 <=> ((bG3 & f5(tt)) | (~ (bG3) & f5(ff)))), introduced(definition, [new_symbols(definition, [bG4])])).
fof(f4_nnf, plain, ((~(bG4) | ((bG3 & f5(tt)) | (~(bG3) & f5(ff)))) & (bG4 | ((~(bG3) | ~(f5(tt))) & (bG3 | ~(f5(ff)))))), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ((~(bG4) | ((bG3 & f5(tt)) | (~(bG3) & f5(ff)))) & (bG4 | ((~(bG3) | ~(f5(tt))) & (bG3 | ~(f5(ff)))))), inference(skolemisation, [status(esa)], [f4_nnf])).
cnf(c25, plain, ~bG4 | bG3 | f5(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp20, plain, (spl17 | spl18 | spl19), inference(avatar_split_clause, [status(thm)], [c25, sdef17, sdef18, sdef19])).
cnf(c26, plain, ~bG4 | f5(tt) | ~bG3, inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp21, plain, (spl16 | spl18 | spl20), inference(avatar_split_clause, [status(thm)], [c26, sdef16, sdef18, sdef20])).
cnf(c28, plain, bG4 | ~bG3 | ~f5(tt), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp23, plain, (spl16 | spl21 | spl22), inference(avatar_split_clause, [status(thm)], [c28, sdef16, sdef21, sdef22])).
cnf(c29, plain, bG4 | bG3 | ~f5(ff), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(ssp24, plain, (spl17 | spl21 | spl23), inference(avatar_split_clause, [status(thm)], [c29, sdef17, sdef21, sdef23])).
fof(f5, axiom, (bG5 <=> ((bG4 & f4(tt)) | (~ (bG4) & f4(ff)))), introduced(definition, [new_symbols(definition, [bG5])])).
fof(f5_nnf, plain, ((~(bG5) | ((bG4 & f4(tt)) | (~(bG4) & f4(ff)))) & (bG5 | ((~(bG4) | ~(f4(tt))) & (bG4 | ~(f4(ff)))))), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ((~(bG5) | ((bG4 & f4(tt)) | (~(bG4) & f4(ff)))) & (bG5 | ((~(bG4) | ~(f4(tt))) & (bG4 | ~(f4(ff)))))), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c31, plain, ~bG5 | bG4 | f4(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp25, plain, (spl21 | spl24 | spl25), inference(avatar_split_clause, [status(thm)], [c31, sdef21, sdef24, sdef25])).
cnf(c32, plain, ~bG5 | f4(tt) | ~bG4, inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp26, plain, (spl18 | spl24 | spl26), inference(avatar_split_clause, [status(thm)], [c32, sdef18, sdef24, sdef26])).
cnf(c34, plain, bG5 | ~bG4 | ~f4(tt), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp28, plain, (spl18 | spl27 | spl28), inference(avatar_split_clause, [status(thm)], [c34, sdef18, sdef27, sdef28])).
cnf(c35, plain, bG5 | bG4 | ~f4(ff), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(ssp29, plain, (spl21 | spl27 | spl29), inference(avatar_split_clause, [status(thm)], [c35, sdef21, sdef27, sdef29])).
fof(f6, axiom, (bG6 <=> ((bG5 & f4(tt)) | (~ (bG5) & f4(ff)))), introduced(definition, [new_symbols(definition, [bG6])])).
fof(f6_nnf, plain, ((~(bG6) | ((bG5 & f4(tt)) | (~(bG5) & f4(ff)))) & (bG6 | ((~(bG5) | ~(f4(tt))) & (bG5 | ~(f4(ff)))))), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ((~(bG6) | ((bG5 & f4(tt)) | (~(bG5) & f4(ff)))) & (bG6 | ((~(bG5) | ~(f4(tt))) & (bG5 | ~(f4(ff)))))), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c37, plain, ~bG6 | bG5 | f4(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp30, plain, (spl25 | spl27 | spl30), inference(avatar_split_clause, [status(thm)], [c37, sdef25, sdef27, sdef30])).
cnf(c38, plain, ~bG6 | f4(tt) | ~bG5, inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp31, plain, (spl24 | spl26 | spl30), inference(avatar_split_clause, [status(thm)], [c38, sdef24, sdef26, sdef30])).
cnf(c40, plain, bG6 | ~bG5 | ~f4(tt), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp33, plain, (spl24 | spl28 | spl31), inference(avatar_split_clause, [status(thm)], [c40, sdef24, sdef28, sdef31])).
cnf(c41, plain, bG6 | bG5 | ~f4(ff), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(ssp34, plain, (spl27 | spl29 | spl31), inference(avatar_split_clause, [status(thm)], [c41, sdef27, sdef29, sdef31])).
fof(f7, axiom, (bG7 <=> ((bG6 & f4(tt)) | (~ (bG6) & f4(ff)))), introduced(definition, [new_symbols(definition, [bG7])])).
fof(f7_nnf, plain, ((~(bG7) | ((bG6 & f4(tt)) | (~(bG6) & f4(ff)))) & (bG7 | ((~(bG6) | ~(f4(tt))) & (bG6 | ~(f4(ff)))))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ((~(bG7) | ((bG6 & f4(tt)) | (~(bG6) & f4(ff)))) & (bG7 | ((~(bG6) | ~(f4(tt))) & (bG6 | ~(f4(ff)))))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c43, plain, ~bG7 | bG6 | f4(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp35, plain, (spl25 | spl31 | spl32), inference(avatar_split_clause, [status(thm)], [c43, sdef25, sdef31, sdef32])).
cnf(c44, plain, ~bG7 | f4(tt) | ~bG6, inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp36, plain, (spl26 | spl30 | spl32), inference(avatar_split_clause, [status(thm)], [c44, sdef26, sdef30, sdef32])).
cnf(c46, plain, bG7 | ~bG6 | ~f4(tt), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp38, plain, (spl28 | spl30 | spl33), inference(avatar_split_clause, [status(thm)], [c46, sdef28, sdef30, sdef33])).
cnf(c47, plain, bG7 | bG6 | ~f4(ff), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(ssp39, plain, (spl29 | spl31 | spl33), inference(avatar_split_clause, [status(thm)], [c47, sdef29, sdef31, sdef33])).
fof(f8, axiom, (bG8 <=> ((bG7 & f3(tt)) | (~ (bG7) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG8])])).
fof(f8_nnf, plain, ((~(bG8) | ((bG7 & f3(tt)) | (~(bG7) & f3(ff)))) & (bG8 | ((~(bG7) | ~(f3(tt))) & (bG7 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f8])).
fof(f8_sk, plain, ((~(bG8) | ((bG7 & f3(tt)) | (~(bG7) & f3(ff)))) & (bG8 | ((~(bG7) | ~(f3(tt))) & (bG7 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f8_nnf])).
cnf(c49, plain, ~bG8 | bG7 | f3(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp40, plain, (spl33 | spl34 | spl35), inference(avatar_split_clause, [status(thm)], [c49, sdef33, sdef34, sdef35])).
cnf(c50, plain, ~bG8 | f3(tt) | ~bG7, inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp41, plain, (spl32 | spl34 | spl36), inference(avatar_split_clause, [status(thm)], [c50, sdef32, sdef34, sdef36])).
cnf(c52, plain, bG8 | ~bG7 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp43, plain, (spl32 | spl37 | spl38), inference(avatar_split_clause, [status(thm)], [c52, sdef32, sdef37, sdef38])).
cnf(c53, plain, bG8 | bG7 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f8_sk])).
cnf(ssp44, plain, (spl33 | spl37 | spl39), inference(avatar_split_clause, [status(thm)], [c53, sdef33, sdef37, sdef39])).
fof(f9, axiom, (bG9 <=> ((bG8 & f2(tt)) | (~ (bG8) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG9])])).
fof(f9_nnf, plain, ((~(bG9) | ((bG8 & f2(tt)) | (~(bG8) & f2(ff)))) & (bG9 | ((~(bG8) | ~(f2(tt))) & (bG8 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f9])).
fof(f9_sk, plain, ((~(bG9) | ((bG8 & f2(tt)) | (~(bG8) & f2(ff)))) & (bG9 | ((~(bG8) | ~(f2(tt))) & (bG8 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f9_nnf])).
cnf(c55, plain, ~bG9 | bG8 | f2(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp45, plain, (spl37 | spl40 | spl41), inference(avatar_split_clause, [status(thm)], [c55, sdef37, sdef40, sdef41])).
cnf(c56, plain, ~bG9 | f2(tt) | ~bG8, inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp46, plain, (spl34 | spl40 | spl42), inference(avatar_split_clause, [status(thm)], [c56, sdef34, sdef40, sdef42])).
cnf(c58, plain, bG9 | ~bG8 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp48, plain, (spl34 | spl43 | spl44), inference(avatar_split_clause, [status(thm)], [c58, sdef34, sdef43, sdef44])).
cnf(c59, plain, bG9 | bG8 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f9_sk])).
cnf(ssp49, plain, (spl37 | spl43 | spl45), inference(avatar_split_clause, [status(thm)], [c59, sdef37, sdef43, sdef45])).
fof(f10, axiom, (bG10 <=> ((bG9 & f2(tt)) | (~ (bG9) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG10])])).
fof(f10_nnf, plain, ((~(bG10) | ((bG9 & f2(tt)) | (~(bG9) & f2(ff)))) & (bG10 | ((~(bG9) | ~(f2(tt))) & (bG9 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f10])).
fof(f10_sk, plain, ((~(bG10) | ((bG9 & f2(tt)) | (~(bG9) & f2(ff)))) & (bG10 | ((~(bG9) | ~(f2(tt))) & (bG9 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f10_nnf])).
cnf(c61, plain, ~bG10 | bG9 | f2(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp50, plain, (spl41 | spl43 | spl46), inference(avatar_split_clause, [status(thm)], [c61, sdef41, sdef43, sdef46])).
cnf(c62, plain, ~bG10 | f2(tt) | ~bG9, inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp51, plain, (spl40 | spl42 | spl46), inference(avatar_split_clause, [status(thm)], [c62, sdef40, sdef42, sdef46])).
cnf(c64, plain, bG10 | ~bG9 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp53, plain, (spl40 | spl44 | spl47), inference(avatar_split_clause, [status(thm)], [c64, sdef40, sdef44, sdef47])).
cnf(c65, plain, bG10 | bG9 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(ssp54, plain, (spl43 | spl45 | spl47), inference(avatar_split_clause, [status(thm)], [c65, sdef43, sdef45, sdef47])).
fof(f11, axiom, (bG11 <=> ((bG10 & f2(tt)) | (~ (bG10) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG11])])).
fof(f11_nnf, plain, ((~(bG11) | ((bG10 & f2(tt)) | (~(bG10) & f2(ff)))) & (bG11 | ((~(bG10) | ~(f2(tt))) & (bG10 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f11])).
fof(f11_sk, plain, ((~(bG11) | ((bG10 & f2(tt)) | (~(bG10) & f2(ff)))) & (bG11 | ((~(bG10) | ~(f2(tt))) & (bG10 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f11_nnf])).
cnf(c67, plain, ~bG11 | bG10 | f2(ff), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp55, plain, (spl41 | spl47 | spl48), inference(avatar_split_clause, [status(thm)], [c67, sdef41, sdef47, sdef48])).
cnf(c68, plain, ~bG11 | f2(tt) | ~bG10, inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp56, plain, (spl42 | spl46 | spl48), inference(avatar_split_clause, [status(thm)], [c68, sdef42, sdef46, sdef48])).
cnf(c70, plain, bG11 | ~bG10 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp58, plain, (spl44 | spl46 | spl49), inference(avatar_split_clause, [status(thm)], [c70, sdef44, sdef46, sdef49])).
cnf(c71, plain, bG11 | bG10 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f11_sk])).
cnf(ssp59, plain, (spl45 | spl47 | spl49), inference(avatar_split_clause, [status(thm)], [c71, sdef45, sdef47, sdef49])).
fof(f12, axiom, (bG12 <=> ((bG11 & f1(tt)) | (~ (bG11) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG12])])).
fof(f12_nnf, plain, ((~(bG12) | ((bG11 & f1(tt)) | (~(bG11) & f1(ff)))) & (bG12 | ((~(bG11) | ~(f1(tt))) & (bG11 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f12])).
fof(f12_sk, plain, ((~(bG12) | ((bG11 & f1(tt)) | (~(bG11) & f1(ff)))) & (bG12 | ((~(bG11) | ~(f1(tt))) & (bG11 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f12_nnf])).
cnf(c73, plain, ~bG12 | bG11 | f1(ff), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp60, plain, (spl49 | spl50 | spl51), inference(avatar_split_clause, [status(thm)], [c73, sdef49, sdef50, sdef51])).
cnf(c74, plain, ~bG12 | f1(tt) | ~bG11, inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp61, plain, (spl48 | spl50 | spl52), inference(avatar_split_clause, [status(thm)], [c74, sdef48, sdef50, sdef52])).
cnf(c76, plain, bG12 | ~bG11 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp63, plain, (spl48 | spl53 | spl54), inference(avatar_split_clause, [status(thm)], [c76, sdef48, sdef53, sdef54])).
cnf(c77, plain, bG12 | bG11 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f12_sk])).
cnf(ssp64, plain, (spl49 | spl53 | spl55), inference(avatar_split_clause, [status(thm)], [c77, sdef49, sdef53, sdef55])).
fof(f13, axiom, (bG13 <=> ((bG12 & f0(tt)) | (~ (bG12) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG13])])).
fof(f13_nnf, plain, ((~(bG13) | ((bG12 & f0(tt)) | (~(bG12) & f0(ff)))) & (bG13 | ((~(bG12) | ~(f0(tt))) & (bG12 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f13])).
fof(f13_sk, plain, ((~(bG13) | ((bG12 & f0(tt)) | (~(bG12) & f0(ff)))) & (bG13 | ((~(bG12) | ~(f0(tt))) & (bG12 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f13_nnf])).
cnf(c79, plain, ~bG13 | bG12 | f0(ff), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp65, plain, (spl53 | spl56 | spl57), inference(avatar_split_clause, [status(thm)], [c79, sdef53, sdef56, sdef57])).
cnf(c80, plain, ~bG13 | f0(tt) | ~bG12, inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp66, plain, (spl50 | spl56 | spl58), inference(avatar_split_clause, [status(thm)], [c80, sdef50, sdef56, sdef58])).
cnf(c82, plain, bG13 | ~bG12 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp68, plain, (spl50 | spl59 | spl60), inference(avatar_split_clause, [status(thm)], [c82, sdef50, sdef59, sdef60])).
cnf(c83, plain, bG13 | bG12 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f13_sk])).
cnf(ssp69, plain, (spl53 | spl59 | spl61), inference(avatar_split_clause, [status(thm)], [c83, sdef53, sdef59, sdef61])).
fof(f14, axiom, (bG14 <=> ((bG13 & f0(tt)) | (~ (bG13) & f0(ff)))), introduced(definition, [new_symbols(definition, [bG14])])).
fof(f14_nnf, plain, ((~(bG14) | ((bG13 & f0(tt)) | (~(bG13) & f0(ff)))) & (bG14 | ((~(bG13) | ~(f0(tt))) & (bG13 | ~(f0(ff)))))), inference(nnf_transformation, [status(thm)], [f14])).
fof(f14_sk, plain, ((~(bG14) | ((bG13 & f0(tt)) | (~(bG13) & f0(ff)))) & (bG14 | ((~(bG13) | ~(f0(tt))) & (bG13 | ~(f0(ff)))))), inference(skolemisation, [status(esa)], [f14_nnf])).
cnf(c85, plain, ~bG14 | bG13 | f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp70, plain, (spl57 | spl59 | spl62), inference(avatar_split_clause, [status(thm)], [c85, sdef57, sdef59, sdef62])).
cnf(c86, plain, ~bG14 | f0(tt) | ~bG13, inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp71, plain, (spl56 | spl58 | spl62), inference(avatar_split_clause, [status(thm)], [c86, sdef56, sdef58, sdef62])).
cnf(c88, plain, bG14 | ~bG13 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp73, plain, (spl56 | spl60 | spl63), inference(avatar_split_clause, [status(thm)], [c88, sdef56, sdef60, sdef63])).
cnf(c89, plain, bG14 | bG13 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(ssp74, plain, (spl59 | spl61 | spl63), inference(avatar_split_clause, [status(thm)], [c89, sdef59, sdef61, sdef63])).
fof(f15, axiom, (bG15 <=> ((x & f7(tt)) | (~ (x) & f7(ff)))), introduced(definition, [new_symbols(definition, [bG15])])).
fof(f15_nnf, plain, ((~(bG15) | ((x & f7(tt)) | (~(x) & f7(ff)))) & (bG15 | ((~(x) | ~(f7(tt))) & (x | ~(f7(ff)))))), inference(nnf_transformation, [status(thm)], [f15])).
fof(f15_sk, plain, ((~(bG15) | ((x & f7(tt)) | (~(x) & f7(ff)))) & (bG15 | ((~(x) | ~(f7(tt))) & (x | ~(f7(ff)))))), inference(skolemisation, [status(esa)], [f15_nnf])).
cnf(c91, plain, ~bG15 | x | f7(ff), inference(cnf_transformation, [status(esa)], [f15_sk])).
cnf(ssp75, plain, (spl1 | spl2 | spl64), inference(avatar_split_clause, [status(thm)], [c91, sdef1, sdef2, sdef64])).
cnf(c92, plain, ~bG15 | f7(tt) | ~x, inference(cnf_transformation, [status(esa)], [f15_sk])).
cnf(ssp76, plain, (spl3 | spl4 | spl64), inference(avatar_split_clause, [status(thm)], [c92, sdef3, sdef4, sdef64])).
cnf(c94, plain, bG15 | ~x | ~f7(tt), inference(cnf_transformation, [status(esa)], [f15_sk])).
cnf(ssp78, plain, (spl4 | spl6 | spl65), inference(avatar_split_clause, [status(thm)], [c94, sdef4, sdef6, sdef65])).
cnf(c95, plain, bG15 | x | ~f7(ff), inference(cnf_transformation, [status(esa)], [f15_sk])).
cnf(ssp79, plain, (spl1 | spl7 | spl65), inference(avatar_split_clause, [status(thm)], [c95, sdef1, sdef7, sdef65])).
fof(f16, axiom, (bG16 <=> ((bG15 & f7(tt)) | (~ (bG15) & f7(ff)))), introduced(definition, [new_symbols(definition, [bG16])])).
fof(f16_nnf, plain, ((~(bG16) | ((bG15 & f7(tt)) | (~(bG15) & f7(ff)))) & (bG16 | ((~(bG15) | ~(f7(tt))) & (bG15 | ~(f7(ff)))))), inference(nnf_transformation, [status(thm)], [f16])).
fof(f16_sk, plain, ((~(bG16) | ((bG15 & f7(tt)) | (~(bG15) & f7(ff)))) & (bG16 | ((~(bG15) | ~(f7(tt))) & (bG15 | ~(f7(ff)))))), inference(skolemisation, [status(esa)], [f16_nnf])).
cnf(c97, plain, ~bG16 | bG15 | f7(ff), inference(cnf_transformation, [status(esa)], [f16_sk])).
cnf(ssp80, plain, (spl2 | spl65 | spl66), inference(avatar_split_clause, [status(thm)], [c97, sdef2, sdef65, sdef66])).
cnf(c98, plain, ~bG16 | f7(tt) | ~bG15, inference(cnf_transformation, [status(esa)], [f16_sk])).
cnf(ssp81, plain, (spl3 | spl64 | spl66), inference(avatar_split_clause, [status(thm)], [c98, sdef3, sdef64, sdef66])).
cnf(c100, plain, bG16 | ~bG15 | ~f7(tt), inference(cnf_transformation, [status(esa)], [f16_sk])).
cnf(ssp83, plain, (spl6 | spl64 | spl67), inference(avatar_split_clause, [status(thm)], [c100, sdef6, sdef64, sdef67])).
cnf(c101, plain, bG16 | bG15 | ~f7(ff), inference(cnf_transformation, [status(esa)], [f16_sk])).
cnf(ssp84, plain, (spl7 | spl65 | spl67), inference(avatar_split_clause, [status(thm)], [c101, sdef7, sdef65, sdef67])).
fof(f17, axiom, (bG17 <=> ((bG16 & f7(tt)) | (~ (bG16) & f7(ff)))), introduced(definition, [new_symbols(definition, [bG17])])).
fof(f17_nnf, plain, ((~(bG17) | ((bG16 & f7(tt)) | (~(bG16) & f7(ff)))) & (bG17 | ((~(bG16) | ~(f7(tt))) & (bG16 | ~(f7(ff)))))), inference(nnf_transformation, [status(thm)], [f17])).
fof(f17_sk, plain, ((~(bG17) | ((bG16 & f7(tt)) | (~(bG16) & f7(ff)))) & (bG17 | ((~(bG16) | ~(f7(tt))) & (bG16 | ~(f7(ff)))))), inference(skolemisation, [status(esa)], [f17_nnf])).
cnf(c103, plain, ~bG17 | bG16 | f7(ff), inference(cnf_transformation, [status(esa)], [f17_sk])).
cnf(ssp85, plain, (spl2 | spl67 | spl68), inference(avatar_split_clause, [status(thm)], [c103, sdef2, sdef67, sdef68])).
cnf(c104, plain, ~bG17 | f7(tt) | ~bG16, inference(cnf_transformation, [status(esa)], [f17_sk])).
cnf(ssp86, plain, (spl3 | spl66 | spl68), inference(avatar_split_clause, [status(thm)], [c104, sdef3, sdef66, sdef68])).
cnf(c106, plain, bG17 | ~bG16 | ~f7(tt), inference(cnf_transformation, [status(esa)], [f17_sk])).
cnf(ssp88, plain, (spl6 | spl66 | spl69), inference(avatar_split_clause, [status(thm)], [c106, sdef6, sdef66, sdef69])).
cnf(c107, plain, bG17 | bG16 | ~f7(ff), inference(cnf_transformation, [status(esa)], [f17_sk])).
cnf(ssp89, plain, (spl7 | spl67 | spl69), inference(avatar_split_clause, [status(thm)], [c107, sdef7, sdef67, sdef69])).
fof(f18, axiom, (bG18 <=> ((bG17 & f6(tt)) | (~ (bG17) & f6(ff)))), introduced(definition, [new_symbols(definition, [bG18])])).
fof(f18_nnf, plain, ((~(bG18) | ((bG17 & f6(tt)) | (~(bG17) & f6(ff)))) & (bG18 | ((~(bG17) | ~(f6(tt))) & (bG17 | ~(f6(ff)))))), inference(nnf_transformation, [status(thm)], [f18])).
fof(f18_sk, plain, ((~(bG18) | ((bG17 & f6(tt)) | (~(bG17) & f6(ff)))) & (bG18 | ((~(bG17) | ~(f6(tt))) & (bG17 | ~(f6(ff)))))), inference(skolemisation, [status(esa)], [f18_nnf])).
cnf(c109, plain, ~bG18 | bG17 | f6(ff), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(ssp90, plain, (spl9 | spl69 | spl70), inference(avatar_split_clause, [status(thm)], [c109, sdef9, sdef69, sdef70])).
cnf(c110, plain, ~bG18 | f6(tt) | ~bG17, inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(ssp91, plain, (spl10 | spl68 | spl70), inference(avatar_split_clause, [status(thm)], [c110, sdef10, sdef68, sdef70])).
cnf(c112, plain, bG18 | ~bG17 | ~f6(tt), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(ssp93, plain, (spl12 | spl68 | spl71), inference(avatar_split_clause, [status(thm)], [c112, sdef12, sdef68, sdef71])).
cnf(c113, plain, bG18 | bG17 | ~f6(ff), inference(cnf_transformation, [status(esa)], [f18_sk])).
cnf(ssp94, plain, (spl13 | spl69 | spl71), inference(avatar_split_clause, [status(thm)], [c113, sdef13, sdef69, sdef71])).
fof(f19, axiom, (bG19 <=> ((bG18 & f5(tt)) | (~ (bG18) & f5(ff)))), introduced(definition, [new_symbols(definition, [bG19])])).
fof(f19_nnf, plain, ((~(bG19) | ((bG18 & f5(tt)) | (~(bG18) & f5(ff)))) & (bG19 | ((~(bG18) | ~(f5(tt))) & (bG18 | ~(f5(ff)))))), inference(nnf_transformation, [status(thm)], [f19])).
fof(f19_sk, plain, ((~(bG19) | ((bG18 & f5(tt)) | (~(bG18) & f5(ff)))) & (bG19 | ((~(bG18) | ~(f5(tt))) & (bG18 | ~(f5(ff)))))), inference(skolemisation, [status(esa)], [f19_nnf])).
cnf(c115, plain, ~bG19 | bG18 | f5(ff), inference(cnf_transformation, [status(esa)], [f19_sk])).
cnf(ssp95, plain, (spl19 | spl71 | spl72), inference(avatar_split_clause, [status(thm)], [c115, sdef19, sdef71, sdef72])).
cnf(c116, plain, ~bG19 | f5(tt) | ~bG18, inference(cnf_transformation, [status(esa)], [f19_sk])).
cnf(ssp96, plain, (spl20 | spl70 | spl72), inference(avatar_split_clause, [status(thm)], [c116, sdef20, sdef70, sdef72])).
cnf(c118, plain, bG19 | ~bG18 | ~f5(tt), inference(cnf_transformation, [status(esa)], [f19_sk])).
cnf(ssp98, plain, (spl22 | spl70 | spl73), inference(avatar_split_clause, [status(thm)], [c118, sdef22, sdef70, sdef73])).
cnf(c119, plain, bG19 | bG18 | ~f5(ff), inference(cnf_transformation, [status(esa)], [f19_sk])).
cnf(ssp99, plain, (spl23 | spl71 | spl73), inference(avatar_split_clause, [status(thm)], [c119, sdef23, sdef71, sdef73])).
fof(f20, axiom, (bG20 <=> ((bG19 & f5(tt)) | (~ (bG19) & f5(ff)))), introduced(definition, [new_symbols(definition, [bG20])])).
fof(f20_nnf, plain, ((~(bG20) | ((bG19 & f5(tt)) | (~(bG19) & f5(ff)))) & (bG20 | ((~(bG19) | ~(f5(tt))) & (bG19 | ~(f5(ff)))))), inference(nnf_transformation, [status(thm)], [f20])).
fof(f20_sk, plain, ((~(bG20) | ((bG19 & f5(tt)) | (~(bG19) & f5(ff)))) & (bG20 | ((~(bG19) | ~(f5(tt))) & (bG19 | ~(f5(ff)))))), inference(skolemisation, [status(esa)], [f20_nnf])).
cnf(c121, plain, ~bG20 | bG19 | f5(ff), inference(cnf_transformation, [status(esa)], [f20_sk])).
cnf(ssp100, plain, (spl19 | spl73 | spl74), inference(avatar_split_clause, [status(thm)], [c121, sdef19, sdef73, sdef74])).
cnf(c122, plain, ~bG20 | f5(tt) | ~bG19, inference(cnf_transformation, [status(esa)], [f20_sk])).
cnf(ssp101, plain, (spl20 | spl72 | spl74), inference(avatar_split_clause, [status(thm)], [c122, sdef20, sdef72, sdef74])).
cnf(c124, plain, bG20 | ~bG19 | ~f5(tt), inference(cnf_transformation, [status(esa)], [f20_sk])).
cnf(ssp103, plain, (spl22 | spl72 | spl75), inference(avatar_split_clause, [status(thm)], [c124, sdef22, sdef72, sdef75])).
cnf(c125, plain, bG20 | bG19 | ~f5(ff), inference(cnf_transformation, [status(esa)], [f20_sk])).
cnf(ssp104, plain, (spl23 | spl73 | spl75), inference(avatar_split_clause, [status(thm)], [c125, sdef23, sdef73, sdef75])).
fof(f21, axiom, (bG21 <=> ((bG20 & f5(tt)) | (~ (bG20) & f5(ff)))), introduced(definition, [new_symbols(definition, [bG21])])).
fof(f21_nnf, plain, ((~(bG21) | ((bG20 & f5(tt)) | (~(bG20) & f5(ff)))) & (bG21 | ((~(bG20) | ~(f5(tt))) & (bG20 | ~(f5(ff)))))), inference(nnf_transformation, [status(thm)], [f21])).
fof(f21_sk, plain, ((~(bG21) | ((bG20 & f5(tt)) | (~(bG20) & f5(ff)))) & (bG21 | ((~(bG20) | ~(f5(tt))) & (bG20 | ~(f5(ff)))))), inference(skolemisation, [status(esa)], [f21_nnf])).
cnf(c127, plain, ~bG21 | bG20 | f5(ff), inference(cnf_transformation, [status(esa)], [f21_sk])).
cnf(ssp105, plain, (spl19 | spl75 | spl76), inference(avatar_split_clause, [status(thm)], [c127, sdef19, sdef75, sdef76])).
cnf(c128, plain, ~bG21 | f5(tt) | ~bG20, inference(cnf_transformation, [status(esa)], [f21_sk])).
cnf(ssp106, plain, (spl20 | spl74 | spl76), inference(avatar_split_clause, [status(thm)], [c128, sdef20, sdef74, sdef76])).
cnf(c130, plain, bG21 | ~bG20 | ~f5(tt), inference(cnf_transformation, [status(esa)], [f21_sk])).
cnf(ssp108, plain, (spl22 | spl74 | spl77), inference(avatar_split_clause, [status(thm)], [c130, sdef22, sdef74, sdef77])).
cnf(c131, plain, bG21 | bG20 | ~f5(ff), inference(cnf_transformation, [status(esa)], [f21_sk])).
cnf(ssp109, plain, (spl23 | spl75 | spl77), inference(avatar_split_clause, [status(thm)], [c131, sdef23, sdef75, sdef77])).
fof(f22, axiom, (bG22 <=> ((bG21 & f4(tt)) | (~ (bG21) & f4(ff)))), introduced(definition, [new_symbols(definition, [bG22])])).
fof(f22_nnf, plain, ((~(bG22) | ((bG21 & f4(tt)) | (~(bG21) & f4(ff)))) & (bG22 | ((~(bG21) | ~(f4(tt))) & (bG21 | ~(f4(ff)))))), inference(nnf_transformation, [status(thm)], [f22])).
fof(f22_sk, plain, ((~(bG22) | ((bG21 & f4(tt)) | (~(bG21) & f4(ff)))) & (bG22 | ((~(bG21) | ~(f4(tt))) & (bG21 | ~(f4(ff)))))), inference(skolemisation, [status(esa)], [f22_nnf])).
cnf(c133, plain, ~bG22 | bG21 | f4(ff), inference(cnf_transformation, [status(esa)], [f22_sk])).
cnf(ssp110, plain, (spl25 | spl77 | spl78), inference(avatar_split_clause, [status(thm)], [c133, sdef25, sdef77, sdef78])).
cnf(c134, plain, ~bG22 | f4(tt) | ~bG21, inference(cnf_transformation, [status(esa)], [f22_sk])).
cnf(ssp111, plain, (spl26 | spl76 | spl78), inference(avatar_split_clause, [status(thm)], [c134, sdef26, sdef76, sdef78])).
cnf(c136, plain, bG22 | ~bG21 | ~f4(tt), inference(cnf_transformation, [status(esa)], [f22_sk])).
cnf(ssp113, plain, (spl28 | spl76 | spl79), inference(avatar_split_clause, [status(thm)], [c136, sdef28, sdef76, sdef79])).
cnf(c137, plain, bG22 | bG21 | ~f4(ff), inference(cnf_transformation, [status(esa)], [f22_sk])).
cnf(ssp114, plain, (spl29 | spl77 | spl79), inference(avatar_split_clause, [status(thm)], [c137, sdef29, sdef77, sdef79])).
fof(f23, axiom, (bG23 <=> ((bG22 & f3(tt)) | (~ (bG22) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG23])])).
fof(f23_nnf, plain, ((~(bG23) | ((bG22 & f3(tt)) | (~(bG22) & f3(ff)))) & (bG23 | ((~(bG22) | ~(f3(tt))) & (bG22 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f23])).
fof(f23_sk, plain, ((~(bG23) | ((bG22 & f3(tt)) | (~(bG22) & f3(ff)))) & (bG23 | ((~(bG22) | ~(f3(tt))) & (bG22 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f23_nnf])).
cnf(c139, plain, ~bG23 | bG22 | f3(ff), inference(cnf_transformation, [status(esa)], [f23_sk])).
cnf(ssp115, plain, (spl35 | spl79 | spl80), inference(avatar_split_clause, [status(thm)], [c139, sdef35, sdef79, sdef80])).
cnf(c140, plain, ~bG23 | f3(tt) | ~bG22, inference(cnf_transformation, [status(esa)], [f23_sk])).
cnf(ssp116, plain, (spl36 | spl78 | spl80), inference(avatar_split_clause, [status(thm)], [c140, sdef36, sdef78, sdef80])).
cnf(c142, plain, bG23 | ~bG22 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f23_sk])).
cnf(ssp118, plain, (spl38 | spl78 | spl81), inference(avatar_split_clause, [status(thm)], [c142, sdef38, sdef78, sdef81])).
cnf(c143, plain, bG23 | bG22 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f23_sk])).
cnf(ssp119, plain, (spl39 | spl79 | spl81), inference(avatar_split_clause, [status(thm)], [c143, sdef39, sdef79, sdef81])).
fof(f24, axiom, (bG24 <=> ((bG23 & f3(tt)) | (~ (bG23) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG24])])).
fof(f24_nnf, plain, ((~(bG24) | ((bG23 & f3(tt)) | (~(bG23) & f3(ff)))) & (bG24 | ((~(bG23) | ~(f3(tt))) & (bG23 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f24])).
fof(f24_sk, plain, ((~(bG24) | ((bG23 & f3(tt)) | (~(bG23) & f3(ff)))) & (bG24 | ((~(bG23) | ~(f3(tt))) & (bG23 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f24_nnf])).
cnf(c145, plain, ~bG24 | bG23 | f3(ff), inference(cnf_transformation, [status(esa)], [f24_sk])).
cnf(ssp120, plain, (spl35 | spl81 | spl82), inference(avatar_split_clause, [status(thm)], [c145, sdef35, sdef81, sdef82])).
cnf(c146, plain, ~bG24 | f3(tt) | ~bG23, inference(cnf_transformation, [status(esa)], [f24_sk])).
cnf(ssp121, plain, (spl36 | spl80 | spl82), inference(avatar_split_clause, [status(thm)], [c146, sdef36, sdef80, sdef82])).
cnf(c148, plain, bG24 | ~bG23 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f24_sk])).
cnf(ssp123, plain, (spl38 | spl80 | spl83), inference(avatar_split_clause, [status(thm)], [c148, sdef38, sdef80, sdef83])).
cnf(c149, plain, bG24 | bG23 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f24_sk])).
cnf(ssp124, plain, (spl39 | spl81 | spl83), inference(avatar_split_clause, [status(thm)], [c149, sdef39, sdef81, sdef83])).
fof(f25, axiom, (bG25 <=> ((bG24 & f3(tt)) | (~ (bG24) & f3(ff)))), introduced(definition, [new_symbols(definition, [bG25])])).
fof(f25_nnf, plain, ((~(bG25) | ((bG24 & f3(tt)) | (~(bG24) & f3(ff)))) & (bG25 | ((~(bG24) | ~(f3(tt))) & (bG24 | ~(f3(ff)))))), inference(nnf_transformation, [status(thm)], [f25])).
fof(f25_sk, plain, ((~(bG25) | ((bG24 & f3(tt)) | (~(bG24) & f3(ff)))) & (bG25 | ((~(bG24) | ~(f3(tt))) & (bG24 | ~(f3(ff)))))), inference(skolemisation, [status(esa)], [f25_nnf])).
cnf(c151, plain, ~bG25 | bG24 | f3(ff), inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp125, plain, (spl35 | spl83 | spl84), inference(avatar_split_clause, [status(thm)], [c151, sdef35, sdef83, sdef84])).
cnf(c152, plain, ~bG25 | f3(tt) | ~bG24, inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp126, plain, (spl36 | spl82 | spl84), inference(avatar_split_clause, [status(thm)], [c152, sdef36, sdef82, sdef84])).
cnf(c154, plain, bG25 | ~bG24 | ~f3(tt), inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp128, plain, (spl38 | spl82 | spl85), inference(avatar_split_clause, [status(thm)], [c154, sdef38, sdef82, sdef85])).
cnf(c155, plain, bG25 | bG24 | ~f3(ff), inference(cnf_transformation, [status(esa)], [f25_sk])).
cnf(ssp129, plain, (spl39 | spl83 | spl85), inference(avatar_split_clause, [status(thm)], [c155, sdef39, sdef83, sdef85])).
fof(f26, axiom, (bG26 <=> ((bG25 & f2(tt)) | (~ (bG25) & f2(ff)))), introduced(definition, [new_symbols(definition, [bG26])])).
fof(f26_nnf, plain, ((~(bG26) | ((bG25 & f2(tt)) | (~(bG25) & f2(ff)))) & (bG26 | ((~(bG25) | ~(f2(tt))) & (bG25 | ~(f2(ff)))))), inference(nnf_transformation, [status(thm)], [f26])).
fof(f26_sk, plain, ((~(bG26) | ((bG25 & f2(tt)) | (~(bG25) & f2(ff)))) & (bG26 | ((~(bG25) | ~(f2(tt))) & (bG25 | ~(f2(ff)))))), inference(skolemisation, [status(esa)], [f26_nnf])).
cnf(c157, plain, ~bG26 | bG25 | f2(ff), inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp130, plain, (spl41 | spl85 | spl86), inference(avatar_split_clause, [status(thm)], [c157, sdef41, sdef85, sdef86])).
cnf(c158, plain, ~bG26 | f2(tt) | ~bG25, inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp131, plain, (spl42 | spl84 | spl86), inference(avatar_split_clause, [status(thm)], [c158, sdef42, sdef84, sdef86])).
cnf(c160, plain, bG26 | ~bG25 | ~f2(tt), inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp133, plain, (spl44 | spl84 | spl87), inference(avatar_split_clause, [status(thm)], [c160, sdef44, sdef84, sdef87])).
cnf(c161, plain, bG26 | bG25 | ~f2(ff), inference(cnf_transformation, [status(esa)], [f26_sk])).
cnf(ssp134, plain, (spl45 | spl85 | spl87), inference(avatar_split_clause, [status(thm)], [c161, sdef45, sdef85, sdef87])).
fof(f27, axiom, (bG27 <=> ((bG26 & f1(tt)) | (~ (bG26) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG27])])).
fof(f27_nnf, plain, ((~(bG27) | ((bG26 & f1(tt)) | (~(bG26) & f1(ff)))) & (bG27 | ((~(bG26) | ~(f1(tt))) & (bG26 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f27])).
fof(f27_sk, plain, ((~(bG27) | ((bG26 & f1(tt)) | (~(bG26) & f1(ff)))) & (bG27 | ((~(bG26) | ~(f1(tt))) & (bG26 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f27_nnf])).
cnf(c163, plain, ~bG27 | bG26 | f1(ff), inference(cnf_transformation, [status(esa)], [f27_sk])).
cnf(ssp135, plain, (spl51 | spl87 | spl88), inference(avatar_split_clause, [status(thm)], [c163, sdef51, sdef87, sdef88])).
cnf(c164, plain, ~bG27 | f1(tt) | ~bG26, inference(cnf_transformation, [status(esa)], [f27_sk])).
cnf(ssp136, plain, (spl52 | spl86 | spl88), inference(avatar_split_clause, [status(thm)], [c164, sdef52, sdef86, sdef88])).
cnf(c166, plain, bG27 | ~bG26 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f27_sk])).
cnf(ssp138, plain, (spl54 | spl86 | spl89), inference(avatar_split_clause, [status(thm)], [c166, sdef54, sdef86, sdef89])).
cnf(c167, plain, bG27 | bG26 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f27_sk])).
cnf(ssp139, plain, (spl55 | spl87 | spl89), inference(avatar_split_clause, [status(thm)], [c167, sdef55, sdef87, sdef89])).
fof(f28, axiom, (bG28 <=> ((bG27 & f1(tt)) | (~ (bG27) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG28])])).
fof(f28_nnf, plain, ((~(bG28) | ((bG27 & f1(tt)) | (~(bG27) & f1(ff)))) & (bG28 | ((~(bG27) | ~(f1(tt))) & (bG27 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f28])).
fof(f28_sk, plain, ((~(bG28) | ((bG27 & f1(tt)) | (~(bG27) & f1(ff)))) & (bG28 | ((~(bG27) | ~(f1(tt))) & (bG27 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f28_nnf])).
cnf(c169, plain, ~bG28 | bG27 | f1(ff), inference(cnf_transformation, [status(esa)], [f28_sk])).
cnf(ssp140, plain, (spl51 | spl89 | spl90), inference(avatar_split_clause, [status(thm)], [c169, sdef51, sdef89, sdef90])).
cnf(c170, plain, ~bG28 | f1(tt) | ~bG27, inference(cnf_transformation, [status(esa)], [f28_sk])).
cnf(ssp141, plain, (spl52 | spl88 | spl90), inference(avatar_split_clause, [status(thm)], [c170, sdef52, sdef88, sdef90])).
cnf(c172, plain, bG28 | ~bG27 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f28_sk])).
cnf(ssp143, plain, (spl54 | spl88 | spl91), inference(avatar_split_clause, [status(thm)], [c172, sdef54, sdef88, sdef91])).
cnf(c173, plain, bG28 | bG27 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f28_sk])).
cnf(ssp144, plain, (spl55 | spl89 | spl91), inference(avatar_split_clause, [status(thm)], [c173, sdef55, sdef89, sdef91])).
fof(f29, axiom, (bG29 <=> ((bG28 & f1(tt)) | (~ (bG28) & f1(ff)))), introduced(definition, [new_symbols(definition, [bG29])])).
fof(f29_nnf, plain, ((~(bG29) | ((bG28 & f1(tt)) | (~(bG28) & f1(ff)))) & (bG29 | ((~(bG28) | ~(f1(tt))) & (bG28 | ~(f1(ff)))))), inference(nnf_transformation, [status(thm)], [f29])).
fof(f29_sk, plain, ((~(bG29) | ((bG28 & f1(tt)) | (~(bG28) & f1(ff)))) & (bG29 | ((~(bG28) | ~(f1(tt))) & (bG28 | ~(f1(ff)))))), inference(skolemisation, [status(esa)], [f29_nnf])).
cnf(c175, plain, ~bG29 | bG28 | f1(ff), inference(cnf_transformation, [status(esa)], [f29_sk])).
cnf(ssp145, plain, (spl51 | spl91 | spl92), inference(avatar_split_clause, [status(thm)], [c175, sdef51, sdef91, sdef92])).
cnf(c176, plain, ~bG29 | f1(tt) | ~bG28, inference(cnf_transformation, [status(esa)], [f29_sk])).
cnf(ssp146, plain, (spl52 | spl90 | spl92), inference(avatar_split_clause, [status(thm)], [c176, sdef52, sdef90, sdef92])).
cnf(c178, plain, bG29 | ~bG28 | ~f1(tt), inference(cnf_transformation, [status(esa)], [f29_sk])).
cnf(ssp148, plain, (spl54 | spl90 | spl93), inference(avatar_split_clause, [status(thm)], [c178, sdef54, sdef90, sdef93])).
cnf(c179, plain, bG29 | bG28 | ~f1(ff), inference(cnf_transformation, [status(esa)], [f29_sk])).
cnf(ssp149, plain, (spl55 | spl91 | spl93), inference(avatar_split_clause, [status(thm)], [c179, sdef55, sdef91, sdef93])).
fof(f30, conjecture, (((bG14 & f0(tt)) | (~ (bG14) & f0(ff))) <=> ((bG29 & f0(tt)) | (~ (bG29) & f0(ff)))), file('input', kaminski8)).
fof(f30_neg, negated_conjecture, ~((((bG14 & f0(tt)) | (~ (bG14) & f0(ff))) <=> ((bG29 & f0(tt)) | (~ (bG29) & f0(ff))))), inference(negated_conjecture, [status(cth)], [f30])).
fof(f30_nnf, plain, ((((bG14 & f0(tt)) | (~(bG14) & f0(ff))) & ((~(bG29) | ~(f0(tt))) & (bG29 | ~(f0(ff))))) | (((~(bG14) | ~(f0(tt))) & (bG14 | ~(f0(ff)))) & ((bG29 & f0(tt)) | (~(bG29) & f0(ff))))), inference(nnf_transformation, [status(thm)], [f30_neg])).
fof(f30_sk, plain, ((((bG14 & f0(tt)) | (~(bG14) & f0(ff))) & ((~(bG29) | ~(f0(tt))) & (bG29 | ~(f0(ff))))) | (((~(bG14) | ~(f0(tt))) & (bG14 | ~(f0(ff)))) & ((bG29 & f0(tt)) | (~(bG29) & f0(ff))))), inference(skolemisation, [status(esa)], [f30_nnf])).
cnf(c180, plain, def0 | ~bG14 | ~f0(tt), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f30_sk])).
cnf(ssp150, plain, (spl60 | spl62 | spl94), inference(avatar_split_clause, [status(thm)], [c180, sdef60, sdef62, sdef94])).
cnf(c181, plain, def0 | bG14 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp151, plain, (spl61 | spl63 | spl94), inference(avatar_split_clause, [status(thm)], [c181, sdef61, sdef63, sdef94])).
cnf(c183, plain, def0 | bG29 | f0(ff), inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp152, plain, (spl57 | spl93 | spl94), inference(avatar_split_clause, [status(thm)], [c183, sdef57, sdef93, sdef94])).
cnf(c184, plain, def0 | f0(tt) | ~bG29, inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp153, plain, (spl58 | spl92 | spl94), inference(avatar_split_clause, [status(thm)], [c184, sdef58, sdef92, sdef94])).
cnf(c187, plain, ~def0 | bG14 | f0(ff), inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp155, plain, (spl57 | spl63 | spl95), inference(avatar_split_clause, [status(thm)], [c187, sdef57, sdef63, sdef95])).
cnf(c188, plain, ~def0 | f0(tt) | ~bG14, inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp156, plain, (spl58 | spl62 | spl95), inference(avatar_split_clause, [status(thm)], [c188, sdef58, sdef62, sdef95])).
cnf(c190, plain, ~def0 | ~bG29 | ~f0(tt), inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp158, plain, (spl60 | spl92 | spl95), inference(avatar_split_clause, [status(thm)], [c190, sdef60, sdef92, sdef95])).
cnf(c191, plain, ~def0 | bG29 | ~f0(ff), inference(cnf_transformation, [status(esa)], [f30_sk])).
cnf(ssp159, plain, (spl61 | spl93 | spl95), inference(avatar_split_clause, [status(thm)], [c191, sdef61, sdef93, sdef95])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp3, ssp4, ssp5, ssp6, ssp8, ssp9, ssp10, ssp11, ssp13, ssp14, ssp15, ssp16, ssp18, ssp19, ssp20, ssp21, ssp23, ssp24, ssp25, ssp26, ssp28, ssp29, ssp30, ssp31, ssp33, ssp34, ssp35, ssp36, ssp38, ssp39, ssp40, ssp41, ssp43, ssp44, ssp45, ssp46, ssp48, ssp49, ssp50, ssp51, ssp53, ssp54, ssp55, ssp56, ssp58, ssp59, ssp60, ssp61, ssp63, ssp64, ssp65, ssp66, ssp68, ssp69, ssp70, ssp71, ssp73, ssp74, ssp75, ssp76, ssp78, ssp79, ssp80, ssp81, ssp83, ssp84, ssp85, ssp86, ssp88, ssp89, ssp90, ssp91, ssp93, ssp94, ssp95, ssp96, ssp98, ssp99, ssp100, ssp101, ssp103, ssp104, ssp105, ssp106, ssp108, ssp109, ssp110, ssp111, ssp113, ssp114, ssp115, ssp116, ssp118, ssp119, ssp120, ssp121, ssp123, ssp124, ssp125, ssp126, ssp128, ssp129, ssp130, ssp131, ssp133, ssp134, ssp135, ssp136, ssp138, ssp139, ssp140, ssp141, ssp143, ssp144, ssp145, ssp146, ssp148, ssp149, ssp150, ssp151, ssp152, ssp153, ssp155, ssp156, ssp158, ssp159, sct0, sct1, sct2, sct3, sct4, sct5, sct6, sct7, sct8, sct9, sct10, sct11, sct12, sct13, sct14, sct15, sct16, sct17, sct18, sct19, sct20, sct21, sct22, sct23, sct24, sct25, sct26, sct27, sct28, sct29, sct30, sct31, sct32, sct33, sct34, sct35, sct36, sct37, sct38, sct39, sct40, sct41, sct42, sct43, sct44, sct45, sct46, sct47])).
% SZS output end Proof for input
% SZS output end Proof for input
