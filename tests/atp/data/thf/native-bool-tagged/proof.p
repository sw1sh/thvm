% SZS output start Proof for input
fof(sdef23, definition, (spl23 <=> (~orec3(tt,tt,tt))), introduced(definition, [new_symbols(naming, [spl23])], [avatar_definition])).
cnf(p42, plain, (~orec3(tt,tt,tt) | ~spl23), inference(avatar_component_clause, [status(thm)], [sdef23])).
fof(sdef18, definition, (spl18 <=> (orec3(tt,tt,tt))), introduced(definition, [new_symbols(naming, [spl18])], [avatar_definition])).
cnf(p35, plain, (orec3(tt,tt,tt) | ~spl18), inference(avatar_component_clause, [status(thm)], [sdef18])).
cnf(p43, plain, ($false | ~spl18 | ~spl23), inference(resolution, [status(thm)], [p42, p35])).
cnf(sct0, plain, (~spl18 | ~spl23), inference(avatar_contradiction_clause, [status(thm)], [p43])).
fof(sdef24, definition, (spl24 <=> (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))))), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
cnf(p45, plain, (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl24), inference(avatar_component_clause, [status(thm)], [sdef24])).
fof(sdef22, definition, (spl22 <=> (~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))))), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
cnf(p41, plain, (~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl22), inference(avatar_component_clause, [status(thm)], [sdef22])).
cnf(p47, plain, ($false | ~spl22 | ~spl24), inference(resolution, [status(thm)], [p45, p41])).
cnf(sct1, plain, (~spl22 | ~spl24), inference(avatar_contradiction_clause, [status(thm)], [p47])).
fof(sdef25, definition, (spl25 <=> (~orec3(tt,tt,ff))), introduced(definition, [new_symbols(naming, [spl25])], [avatar_definition])).
cnf(p46, plain, (~orec3(tt,tt,ff) | ~spl25), inference(avatar_component_clause, [status(thm)], [sdef25])).
fof(sdef16, definition, (spl16 <=> (orec3(tt,tt,ff))), introduced(definition, [new_symbols(naming, [spl16])], [avatar_definition])).
cnf(p32, plain, (orec3(tt,tt,ff) | ~spl16), inference(avatar_component_clause, [status(thm)], [sdef16])).
cnf(p48, plain, ($false | ~spl16 | ~spl25), inference(resolution, [status(thm)], [p46, p32])).
cnf(sct2, plain, (~spl16 | ~spl25), inference(avatar_contradiction_clause, [status(thm)], [p48])).
fof(sdef26, definition, (spl26 <=> (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))))), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
cnf(p50, plain, (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl26), inference(avatar_component_clause, [status(thm)], [sdef26])).
fof(sdef21, definition, (spl21 <=> (~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))))), introduced(definition, [new_symbols(naming, [spl21])], [avatar_definition])).
cnf(p40, plain, (~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl21), inference(avatar_component_clause, [status(thm)], [sdef21])).
cnf(p52, plain, ($false | ~spl21 | ~spl26), inference(resolution, [status(thm)], [p50, p40])).
cnf(sct3, plain, (~spl21 | ~spl26), inference(avatar_contradiction_clause, [status(thm)], [p52])).
fof(sdef27, definition, (spl27 <=> (~orec3(tt,ff,tt))), introduced(definition, [new_symbols(naming, [spl27])], [avatar_definition])).
cnf(p51, plain, (~orec3(tt,ff,tt) | ~spl27), inference(avatar_component_clause, [status(thm)], [sdef27])).
fof(sdef13, definition, (spl13 <=> (orec3(tt,ff,tt))), introduced(definition, [new_symbols(naming, [spl13])], [avatar_definition])).
cnf(p26, plain, (orec3(tt,ff,tt) | ~spl13), inference(avatar_component_clause, [status(thm)], [sdef13])).
cnf(p53, plain, ($false | ~spl13 | ~spl27), inference(resolution, [status(thm)], [p51, p26])).
cnf(sct4, plain, (~spl13 | ~spl27), inference(avatar_contradiction_clause, [status(thm)], [p53])).
fof(sdef28, definition, (spl28 <=> (~orec3(tt,ff,ff))), introduced(definition, [new_symbols(naming, [spl28])], [avatar_definition])).
cnf(p55, plain, (~orec3(tt,ff,ff) | ~spl28), inference(avatar_component_clause, [status(thm)], [sdef28])).
fof(sdef11, definition, (spl11 <=> (orec3(tt,ff,ff))), introduced(definition, [new_symbols(naming, [spl11])], [avatar_definition])).
cnf(p23, plain, (orec3(tt,ff,ff) | ~spl11), inference(avatar_component_clause, [status(thm)], [sdef11])).
cnf(p56, plain, ($false | ~spl11 | ~spl28), inference(resolution, [status(thm)], [p55, p23])).
cnf(sct5, plain, (~spl11 | ~spl28), inference(avatar_contradiction_clause, [status(thm)], [p56])).
fof(sdef29, definition, (spl29 <=> (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)))), introduced(definition, [new_symbols(naming, [spl29])], [avatar_definition])).
cnf(p58, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl29), inference(avatar_component_clause, [status(thm)], [sdef29])).
fof(sdef20, definition, (spl20 <=> (ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)))), introduced(definition, [new_symbols(naming, [spl20])], [avatar_definition])).
cnf(p39, plain, (ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | ~spl20), inference(avatar_component_clause, [status(thm)], [sdef20])).
cnf(p60, plain, ($false | ~spl20 | ~spl29), inference(resolution, [status(thm)], [p58, p39])).
cnf(sct6, plain, (~spl20 | ~spl29), inference(avatar_contradiction_clause, [status(thm)], [p60])).
fof(sdef30, definition, (spl30 <=> (~orec3(ff,tt,tt))), introduced(definition, [new_symbols(naming, [spl30])], [avatar_definition])).
cnf(p59, plain, (~orec3(ff,tt,tt) | ~spl30), inference(avatar_component_clause, [status(thm)], [sdef30])).
fof(sdef8, definition, (spl8 <=> (orec3(ff,tt,tt))), introduced(definition, [new_symbols(naming, [spl8])], [avatar_definition])).
cnf(p16, plain, (orec3(ff,tt,tt) | ~spl8), inference(avatar_component_clause, [status(thm)], [sdef8])).
cnf(p61, plain, ($false | ~spl8 | ~spl30), inference(resolution, [status(thm)], [p59, p16])).
cnf(sct7, plain, (~spl8 | ~spl30), inference(avatar_contradiction_clause, [status(thm)], [p61])).
fof(sdef31, definition, (spl31 <=> (~orec3(ff,tt,ff))), introduced(definition, [new_symbols(naming, [spl31])], [avatar_definition])).
cnf(p63, plain, (~orec3(ff,tt,ff) | ~spl31), inference(avatar_component_clause, [status(thm)], [sdef31])).
fof(sdef6, definition, (spl6 <=> (orec3(ff,tt,ff))), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
cnf(p13, plain, (orec3(ff,tt,ff) | ~spl6), inference(avatar_component_clause, [status(thm)], [sdef6])).
cnf(p64, plain, ($false | ~spl6 | ~spl31), inference(resolution, [status(thm)], [p63, p13])).
cnf(sct8, plain, (~spl6 | ~spl31), inference(avatar_contradiction_clause, [status(thm)], [p64])).
fof(sdef32, definition, (spl32 <=> (~orec3(ff,ff,tt))), introduced(definition, [new_symbols(naming, [spl32])], [avatar_definition])).
cnf(p66, plain, (~orec3(ff,ff,tt) | ~spl32), inference(avatar_component_clause, [status(thm)], [sdef32])).
fof(sdef3, definition, (spl3 <=> (orec3(ff,ff,tt))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
cnf(p7, plain, (orec3(ff,ff,tt) | ~spl3), inference(avatar_component_clause, [status(thm)], [sdef3])).
cnf(p67, plain, ($false | ~spl3 | ~spl32), inference(resolution, [status(thm)], [p66, p7])).
cnf(sct9, plain, (~spl3 | ~spl32), inference(avatar_contradiction_clause, [status(thm)], [p67])).
fof(sdef33, definition, (spl33 <=> (~orec3(ff,ff,ff))), introduced(definition, [new_symbols(naming, [spl33])], [avatar_definition])).
cnf(p69, plain, (~orec3(ff,ff,ff) | ~spl33), inference(avatar_component_clause, [status(thm)], [sdef33])).
fof(sdef1, definition, (spl1 <=> (orec3(ff,ff,ff))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
cnf(p4, plain, (orec3(ff,ff,ff) | ~spl1), inference(avatar_component_clause, [status(thm)], [sdef1])).
cnf(p70, plain, ($false | ~spl1 | ~spl33), inference(resolution, [status(thm)], [p69, p4])).
cnf(sct10, plain, (~spl1 | ~spl33), inference(avatar_contradiction_clause, [status(thm)], [p70])).
fof(f5, axiom, ! [X1,X2] : tag_nat(ts(X1,X2)) = ts(X1,X2), introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f5_nnf, plain, ! [X1,X2] : (tag_nat(ts(X1,X2)) = ts(X1,X2)), inference(nnf_transformation, [status(thm)], [f5])).
fof(f5_sk, plain, ! [X1,X2] : (tag_nat(ts(X1,X2)) = ts(X1,X2)), inference(skolemisation, [status(esa)], [f5_nnf])).
cnf(c33, plain, tag_nat(ts(X0,X1)) = ts(X0,X1), inference(cnf_transformation, [status(esa)], [f5_sk])).
fof(sdef9, definition, (spl9 <=> (! [X0,X1] : (~def1(X0,X1)))), introduced(definition, [new_symbols(naming, [spl9])], [avatar_definition])).
cnf(p18, plain, (~def1(X0,X1) | ~spl9), inference(avatar_component_clause, [status(thm)], [sdef9])).
fof(sdef4, definition, (spl4 <=> (! [X0,X1] : (def0(X0,X1) | def1(X0,X1)))), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
cnf(p9, plain, (def0(X0,X1) | def1(X0,X1) | ~spl4), inference(avatar_component_clause, [status(thm)], [sdef4])).
cnf(p77, plain, (def0(X0,X1) | ~spl4 | ~spl9), inference(resolution, [status(thm)], [p18, p9])).
fof(f0, axiom, (! [Xx] : (! [Xy] : ((tag_nat(Xx) = tag_nat(Xy) & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(tt,tt,tt)) | (~ (less(Xx,Xy)) & orec3(tt,tt,ff)))) | (~ (more(Xx,Xy)) & ((less(Xx,Xy) & orec3(tt,ff,tt)) | (~ (less(Xx,Xy)) & orec3(tt,ff,ff)))))) | (~ (Xx = Xy) & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(ff,tt,tt)) | (~ (less(Xx,Xy)) & orec3(ff,tt,ff)))) | (~ (more(Xx,Xy)) & ((less(Xx,Xy) & orec3(ff,ff,tt)) | (~ (less(Xx,Xy)) & orec3(ff,ff,ff))))))))), file('input', satz10)).
fof(f0_nnf, plain, ! [Xx,Xy] : (((tag_nat(Xx) = tag_nat(Xy) & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(tt,tt,tt)) | (~(less(Xx,Xy)) & orec3(tt,tt,ff)))) | (~(more(Xx,Xy)) & ((less(Xx,Xy) & orec3(tt,ff,tt)) | (~(less(Xx,Xy)) & orec3(tt,ff,ff)))))) | (Xx != Xy & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(ff,tt,tt)) | (~(less(Xx,Xy)) & orec3(ff,tt,ff)))) | (~(more(Xx,Xy)) & ((less(Xx,Xy) & orec3(ff,ff,tt)) | (~(less(Xx,Xy)) & orec3(ff,ff,ff)))))))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [Xx,Xy] : (((tag_nat(Xx) = tag_nat(Xy) & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(tt,tt,tt)) | (~(less(Xx,Xy)) & orec3(tt,tt,ff)))) | (~(more(Xx,Xy)) & ((less(Xx,Xy) & orec3(tt,ff,tt)) | (~(less(Xx,Xy)) & orec3(tt,ff,ff)))))) | (Xx != Xy & ((more(Xx,Xy) & ((less(Xx,Xy) & orec3(ff,tt,tt)) | (~(less(Xx,Xy)) & orec3(ff,tt,ff)))) | (~(more(Xx,Xy)) & ((less(Xx,Xy) & orec3(ff,ff,tt)) | (~(less(Xx,Xy)) & orec3(ff,ff,ff)))))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c11, plain, ~def0(X0,X1) | tag_nat(X0) = tag_nat(X1), inference(cnf_transformation, [status(esa), new_symbols(definition, [def0])], [f0_sk])).
cnf(p80, plain, (tag_nat(X0) = tag_nat(X1) | ~spl4 | ~spl9), inference(resolution, [status(thm)], [p77, c11])).
cnf(p97, plain, (tag_nat(X0) = ts(X1,X2) | ~spl4 | ~spl9), inference(superposition, [status(thm)], [c33, p80])).
fof(f6, axiom, ! [X1] : tag_nat(c1y(X1)) = c1y(X1), introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f6_nnf, plain, ! [X1] : (tag_nat(c1y(X1)) = c1y(X1)), inference(nnf_transformation, [status(thm)], [f6])).
fof(f6_sk, plain, ! [X1] : (tag_nat(c1y(X1)) = c1y(X1)), inference(skolemisation, [status(esa)], [f6_nnf])).
cnf(c34, plain, tag_nat(c1y(X0)) = c1y(X0), inference(cnf_transformation, [status(esa)], [f6_sk])).
cnf(p83, plain, (tag_nat(X1) = c1y(X0) | ~spl4 | ~spl9), inference(superposition, [status(thm)], [p80, c34])).
cnf(p147, plain, (ts(c1x(x),c2y(y)) != ts(tag_nat(X0),c2x(x)) | ~spl4 | ~spl9 | ~spl20), inference(superposition, [status(thm)], [p39, p83])).
fof(f4, axiom, ! [X1] : tag_nat(c2y(X1)) = c2y(X1), introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f4_nnf, plain, ! [X1] : (tag_nat(c2y(X1)) = c2y(X1)), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ! [X1] : (tag_nat(c2y(X1)) = c2y(X1)), inference(skolemisation, [status(esa)], [f4_nnf])).
cnf(c32, plain, tag_nat(c2y(X0)) = c2y(X0), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p82, plain, (tag_nat(X1) = c2y(X0) | ~spl4 | ~spl9), inference(superposition, [status(thm)], [p80, c32])).
cnf(p167, plain, (ts(tag_nat(X1),c2x(x)) != ts(c1x(x),tag_nat(X0)) | ~spl4 | ~spl9 | ~spl20), inference(superposition, [status(thm)], [p147, p82])).
cnf(p253, plain, (tag_nat(X0) != ts(c1x(x),tag_nat(X2)) | ~spl4 | ~spl9 | ~spl20), inference(superposition, [status(thm)], [p167, p97])).
cnf(p254, plain, ($false | ~spl4 | ~spl9 | ~spl20), inference(resolution, [status(thm)], [p97, p253])).
cnf(sct11, plain, (~spl4 | ~spl9 | ~spl20), inference(avatar_contradiction_clause, [status(thm)], [p254])).
cnf(c1, plain, def0(X0,X1) | def1(X0,X1) | ~more(X0,X1), inference(cnf_transformation, [status(esa), new_symbols(definition, [def1])], [f0_sk])).
fof(sdef34, definition, (spl34 <=> (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))))), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
cnf(p468, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl34), inference(avatar_component_clause, [status(thm)], [sdef34])).
cnf(p826, plain, (def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl34), inference(resolution, [status(thm)], [c1, p468])).
fof(sdef7, definition, (spl7 <=> (! [X0,X1] : (~def1(X0,X1) | ~less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
cnf(p15, plain, (~def1(X0,X1) | ~less(X0,X1) | ~spl7), inference(avatar_component_clause, [status(thm)], [sdef7])).
cnf(p454, plain, (~def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl7 | ~spl24), inference(resolution, [status(thm)], [p15, p45])).
cnf(p827, plain, (~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl7 | ~spl24 | ~spl34), inference(resolution, [status(thm)], [p826, p454])).
cnf(p828, plain, ($false | ~spl7 | ~spl24 | ~spl26 | ~spl34), inference(resolution, [status(thm)], [p827, p50])).
cnf(sct14, plain, (~spl7 | ~spl24 | ~spl26 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p828])).
cnf(c0_pre, plain, def0(X0,X1) | X0 != X1, inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(c0, plain, def0(X1,X1), inference(equality_resolution_with_deletion, [status(thm)], [c0_pre])).
cnf(p849, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1x(x),c2y(y))) | ~spl29 | ~spl34), inference(superposition, [status(thm)], [p468, p58])).
cnf(p850, plain, ($false | ~spl29 | ~spl34), inference(resolution, [status(thm)], [c0, p849])).
cnf(sct18, plain, (~spl29 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p850])).
cnf(c12, plain, ~def0(X0,X1) | def2(X0,X1) | ~more(X0,X1), inference(cnf_transformation, [status(esa), new_symbols(definition, [def2])], [f0_sk])).
fof(sdef19, definition, (spl19 <=> (! [X0,X1] : (~def2(X0,X1)))), introduced(definition, [new_symbols(naming, [spl19])], [avatar_definition])).
cnf(p37, plain, (~def2(X0,X1) | ~spl19), inference(avatar_component_clause, [status(thm)], [sdef19])).
cnf(p466, plain, (~def0(X0,X1) | ~more(X0,X1) | ~spl19), inference(resolution, [status(thm)], [c12, p37])).
cnf(p396, plain, (more(ts(c1x(x),c2y(y)),ts(c1x(x),c2y(y))) | ~spl26 | ~spl29), inference(demodulation, [status(thm)], [p58, p50])).
cnf(p854, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1x(x),c2y(y))) | ~spl19 | ~spl26 | ~spl29), inference(resolution, [status(thm)], [p466, p396])).
cnf(p855, plain, ($false | ~spl19 | ~spl26 | ~spl29), inference(resolution, [status(thm)], [c0, p854])).
cnf(sct19, plain, (~spl19 | ~spl26 | ~spl29), inference(avatar_contradiction_clause, [status(thm)], [p855])).
fof(sdef5, definition, (spl5 <=> (! [X0,X1] : (~def1(X0,X1) | less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
cnf(p12, plain, (~def1(X0,X1) | less(X0,X1) | ~spl5), inference(avatar_component_clause, [status(thm)], [sdef5])).
cnf(p910, plain, (~def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl5 | ~spl22), inference(resolution, [status(thm)], [p12, p41])).
cnf(p945, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl5 | ~spl22), inference(resolution, [status(thm)], [c1, p910])).
cnf(p946, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl5 | ~spl22 | ~spl26), inference(resolution, [status(thm)], [p945, p50])).
cnf(p955, plain, ($false | ~spl5 | ~spl22 | ~spl26 | ~spl34), inference(resolution, [status(thm)], [p946, p468])).
cnf(sct26, plain, (~spl5 | ~spl22 | ~spl26 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p955])).
cnf(p956_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl5 | ~spl22 | ~spl26), inference(resolution, [status(thm)], [c11, p946])).
cnf(p956, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl5 | ~spl22 | ~spl26), inference(demodulation, [status(thm)], [p956_f0, c33])).
cnf(p1210, plain, ($false | ~spl5 | ~spl20 | ~spl22 | ~spl26), inference(resolution, [status(thm)], [p39, p956])).
cnf(sct28, plain, (~spl5 | ~spl20 | ~spl22 | ~spl26), inference(avatar_contradiction_clause, [status(thm)], [p1210])).
fof(sdef0, definition, (spl0 <=> (! [X0,X1] : (def0(X0,X1) | def1(X0,X1) | less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p3, plain, (def0(X0,X1) | def1(X0,X1) | less(X0,X1) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
cnf(p947, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl0 | ~spl5 | ~spl22), inference(resolution, [status(thm)], [p3, p910])).
cnf(p948, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl0 | ~spl5 | ~spl22), inference(resolution, [status(thm)], [p947, p41])).
cnf(p1211, plain, ($false | ~spl0 | ~spl5 | ~spl22 | ~spl34), inference(resolution, [status(thm)], [p948, p468])).
cnf(sct29, plain, (~spl0 | ~spl5 | ~spl22 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p1211])).
cnf(p1212_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl0 | ~spl5 | ~spl22), inference(resolution, [status(thm)], [c11, p948])).
cnf(p1212, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl0 | ~spl5 | ~spl22), inference(demodulation, [status(thm)], [p1212_f0, c33])).
cnf(p1222, plain, ($false | ~spl0 | ~spl5 | ~spl20 | ~spl22), inference(resolution, [status(thm)], [p39, p1212])).
cnf(sct30, plain, (~spl0 | ~spl5 | ~spl20 | ~spl22), inference(avatar_contradiction_clause, [status(thm)], [p1222])).
cnf(c6, plain, ~def1(X0,X1) | more(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p1224, plain, (~def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl21), inference(resolution, [status(thm)], [c6, p40])).
cnf(p1322, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl4 | ~spl21), inference(resolution, [status(thm)], [p9, p1224])).
cnf(p1349, plain, ($false | ~spl4 | ~spl21 | ~spl34), inference(resolution, [status(thm)], [p1322, p468])).
cnf(sct39, plain, (~spl4 | ~spl21 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p1349])).
cnf(p1350_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl4 | ~spl21), inference(resolution, [status(thm)], [c11, p1322])).
cnf(p1350, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl4 | ~spl21), inference(demodulation, [status(thm)], [p1350_f0, c33])).
cnf(p1360, plain, ($false | ~spl4 | ~spl20 | ~spl21), inference(resolution, [status(thm)], [p39, p1350])).
cnf(sct40, plain, (~spl4 | ~spl20 | ~spl21), inference(avatar_contradiction_clause, [status(thm)], [p1360])).
cnf(p1362, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl0 | ~spl22), inference(resolution, [status(thm)], [p3, p41])).
cnf(p1363, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl0 | ~spl21 | ~spl22), inference(resolution, [status(thm)], [p1362, p1224])).
cnf(p1369, plain, ($false | ~spl0 | ~spl21 | ~spl22 | ~spl34), inference(resolution, [status(thm)], [p1363, p468])).
cnf(sct41, plain, (~spl0 | ~spl21 | ~spl22 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p1369])).
cnf(p1370_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl0 | ~spl21 | ~spl22), inference(resolution, [status(thm)], [c11, p1363])).
cnf(p1370, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl0 | ~spl21 | ~spl22), inference(demodulation, [status(thm)], [p1370_f0, c33])).
cnf(p1381, plain, ($false | ~spl0 | ~spl20 | ~spl21 | ~spl22), inference(resolution, [status(thm)], [p39, p1370])).
cnf(sct42, plain, (~spl0 | ~spl20 | ~spl21 | ~spl22), inference(avatar_contradiction_clause, [status(thm)], [p1381])).
fof(sdef12, definition, (spl12 <=> (! [X0,X1] : (~def0(X0,X1) | def2(X0,X1) | ~less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl12])], [avatar_definition])).
cnf(p25, plain, (~def0(X0,X1) | def2(X0,X1) | ~less(X0,X1) | ~spl12), inference(avatar_component_clause, [status(thm)], [sdef12])).
fof(sdef10, definition, (spl10 <=> (! [X0,X1] : (~def0(X0,X1) | def2(X0,X1) | less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl10])], [avatar_definition])).
cnf(p22, plain, (~def0(X0,X1) | def2(X0,X1) | less(X0,X1) | ~spl10), inference(avatar_component_clause, [status(thm)], [sdef10])).
cnf(p1387, plain, (~def0(X0,X1) | def2(X0,X1) | ~spl10 | ~spl12), inference(resolution, [status(thm)], [p25, p22])).
cnf(p1388, plain, (~def0(X0,X1) | ~spl10 | ~spl12 | ~spl19), inference(resolution, [status(thm)], [p37, p1387])).
cnf(p1389, plain, ($false | ~spl10 | ~spl12 | ~spl19), inference(resolution, [status(thm)], [p1388, c0])).
cnf(sct43, plain, (~spl10 | ~spl12 | ~spl19), inference(avatar_contradiction_clause, [status(thm)], [p1389])).
fof(sdef2, definition, (spl2 <=> (! [X0,X1] : (def0(X0,X1) | def1(X0,X1) | ~less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
cnf(p6, plain, (def0(X0,X1) | def1(X0,X1) | ~less(X0,X1) | ~spl2), inference(avatar_component_clause, [status(thm)], [sdef2])).
cnf(p1475, plain, (def0(X0,X1) | ~less(X0,X1) | ~spl2 | ~spl7), inference(resolution, [status(thm)], [p15, p6])).
cnf(p1477, plain, (~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl7 | ~spl34), inference(resolution, [status(thm)], [p1475, p468])).
cnf(p1478, plain, ($false | ~spl2 | ~spl7 | ~spl24 | ~spl34), inference(resolution, [status(thm)], [p1477, p45])).
cnf(sct45, plain, (~spl2 | ~spl7 | ~spl24 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p1478])).
cnf(p1479, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl7 | ~spl24), inference(resolution, [status(thm)], [p1475, p45])).
cnf(p1520_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl2 | ~spl7 | ~spl24), inference(resolution, [status(thm)], [c11, p1479])).
cnf(p1520, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl2 | ~spl7 | ~spl24), inference(demodulation, [status(thm)], [p1520_f0, c33])).
cnf(p1837, plain, ($false | ~spl2 | ~spl7 | ~spl20 | ~spl24), inference(resolution, [status(thm)], [p39, p1520])).
cnf(sct49, plain, (~spl2 | ~spl7 | ~spl20 | ~spl24), inference(avatar_contradiction_clause, [status(thm)], [p1837])).
cnf(p1840, plain, (def1(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl34), inference(resolution, [status(thm)], [p6, p468])).
cnf(p1841, plain, (~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl21 | ~spl34), inference(resolution, [status(thm)], [p1840, p1224])).
cnf(p1842, plain, ($false | ~spl2 | ~spl21 | ~spl24 | ~spl34), inference(resolution, [status(thm)], [p1841, p45])).
cnf(sct50, plain, (~spl2 | ~spl21 | ~spl24 | ~spl34), inference(avatar_contradiction_clause, [status(thm)], [p1842])).
cnf(p1845, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl21), inference(resolution, [status(thm)], [p6, p1224])).
cnf(p1846, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl2 | ~spl21 | ~spl24), inference(resolution, [status(thm)], [p1845, p45])).
cnf(p2035_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl2 | ~spl21 | ~spl24), inference(resolution, [status(thm)], [c11, p1846])).
cnf(p2035, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl2 | ~spl21 | ~spl24), inference(demodulation, [status(thm)], [p2035_f0, c33])).
cnf(p2332, plain, ($false | ~spl2 | ~spl20 | ~spl21 | ~spl24), inference(resolution, [status(thm)], [p39, p2035])).
cnf(sct51, plain, (~spl2 | ~spl20 | ~spl21 | ~spl24), inference(avatar_contradiction_clause, [status(thm)], [p2332])).
cnf(p496, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl7 | ~spl24), inference(resolution, [status(thm)], [c1, p454])).
cnf(p497, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl7 | ~spl24 | ~spl26), inference(resolution, [status(thm)], [p496, p50])).
cnf(p2339_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl7 | ~spl24 | ~spl26), inference(resolution, [status(thm)], [c11, p497])).
cnf(p2339, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl7 | ~spl24 | ~spl26), inference(demodulation, [status(thm)], [p2339_f0, c33])).
cnf(p2355, plain, ($false | ~spl7 | ~spl20 | ~spl24 | ~spl26), inference(resolution, [status(thm)], [p39, p2339])).
cnf(sct53, plain, (~spl7 | ~spl20 | ~spl24 | ~spl26), inference(avatar_contradiction_clause, [status(thm)], [p2355])).
cnf(c3, plain, def0(X0,X1) | def1(X0,X1) | less(X0,X1) | orec3(ff,ff,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c3, sdef0, sdef1])).
cnf(c4, plain, def0(X0,X1) | def1(X0,X1) | orec3(ff,ff,tt) | ~less(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp1, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [c4, sdef2, sdef3])).
cnf(c5, plain, def0(X0,X1) | def1(X0,X1) | orec3(ff,ff,tt) | orec3(ff,ff,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp2, plain, (spl1 | spl3 | spl4), inference(avatar_split_clause, [status(thm)], [c5, sdef1, sdef3, sdef4])).
cnf(c8, plain, ~def1(X0,X1) | less(X0,X1) | orec3(ff,tt,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp3, plain, (spl5 | spl6), inference(avatar_split_clause, [status(thm)], [c8, sdef5, sdef6])).
cnf(c9, plain, ~def1(X0,X1) | orec3(ff,tt,tt) | ~less(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp4, plain, (spl7 | spl8), inference(avatar_split_clause, [status(thm)], [c9, sdef7, sdef8])).
cnf(c10, plain, ~def1(X0,X1) | orec3(ff,tt,tt) | orec3(ff,tt,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp5, plain, (spl6 | spl8 | spl9), inference(avatar_split_clause, [status(thm)], [c10, sdef6, sdef8, sdef9])).
cnf(c14, plain, ~def0(X0,X1) | def2(X0,X1) | less(X0,X1) | orec3(tt,ff,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp6, plain, (spl10 | spl11), inference(avatar_split_clause, [status(thm)], [c14, sdef10, sdef11])).
cnf(c15, plain, ~def0(X0,X1) | def2(X0,X1) | orec3(tt,ff,tt) | ~less(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp7, plain, (spl12 | spl13), inference(avatar_split_clause, [status(thm)], [c15, sdef12, sdef13])).
cnf(c19, plain, ~def2(X0,X1) | less(X0,X1) | orec3(tt,tt,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
fof(sdef15, definition, (spl15 <=> (! [X0,X1] : (~def2(X0,X1) | less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl15])], [avatar_definition])).
cnf(ssp9, plain, (spl15 | spl16), inference(avatar_split_clause, [status(thm)], [c19, sdef15, sdef16])).
cnf(c20, plain, ~def2(X0,X1) | orec3(tt,tt,tt) | ~less(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
fof(sdef17, definition, (spl17 <=> (! [X0,X1] : (~def2(X0,X1) | ~less(X0,X1)))), introduced(definition, [new_symbols(naming, [spl17])], [avatar_definition])).
cnf(ssp10, plain, (spl17 | spl18), inference(avatar_split_clause, [status(thm)], [c20, sdef17, sdef18])).
cnf(c21, plain, ~def2(X0,X1) | orec3(tt,tt,tt) | orec3(tt,tt,ff), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(ssp11, plain, (spl16 | spl18 | spl19), inference(avatar_split_clause, [status(thm)], [c21, sdef16, sdef18, sdef19])).
fof(f1, conjecture, ((ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) & ((more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(tt,tt,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(tt,tt,ff)))) | (~ (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(tt,ff,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(tt,ff,ff)))))) | (~ (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x))) & ((more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(ff,tt,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(ff,tt,ff)))) | (~ (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(ff,ff,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(ff,ff,ff))))))), file('input', satz41)).
fof(f1_neg, negated_conjecture, ~(((ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) & ((more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(tt,tt,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(tt,tt,ff)))) | (~ (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(tt,ff,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(tt,ff,ff)))))) | (~ (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x))) & ((more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(ff,tt,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(ff,tt,ff)))) | (~ (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & ((less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) & orec3(ff,ff,tt)) | (~ (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) & orec3(ff,ff,ff)))))))), inference(negated_conjecture, [status(cth)], [f1])).
fof(f1_nnf, plain, ((ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | ((~(more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(tt,tt,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(tt,tt,ff))))) & (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(tt,ff,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(tt,ff,ff))))))) & (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ((~(more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(ff,tt,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(ff,tt,ff))))) & (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(ff,ff,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(ff,ff,ff)))))))), inference(nnf_transformation, [status(thm)], [f1_neg])).
fof(f1_sk, plain, ((ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | ((~(more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(tt,tt,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(tt,tt,ff))))) & (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(tt,ff,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(tt,ff,ff))))))) & (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ((~(more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(ff,tt,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(ff,tt,ff))))) & (more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ((~(less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x)))) | ~(orec3(ff,ff,tt))) & (less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~(orec3(ff,ff,ff)))))))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c22, plain, ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(tt,tt,tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp12, plain, (spl20 | spl21 | spl22 | spl23), inference(avatar_split_clause, [status(thm)], [c22, sdef20, sdef21, sdef22, sdef23])).
cnf(c23, plain, ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(tt,tt,ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp13, plain, (spl20 | spl21 | spl24 | spl25), inference(avatar_split_clause, [status(thm)], [c23, sdef20, sdef21, sdef24, sdef25])).
cnf(c24, plain, ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(tt,ff,tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp14, plain, (spl20 | spl22 | spl26 | spl27), inference(avatar_split_clause, [status(thm)], [c24, sdef20, sdef22, sdef26, sdef27])).
cnf(c25, plain, ts(c1x(x),c2y(y)) != ts(c1y(y),c2x(x)) | more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(tt,ff,ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp15, plain, (spl20 | spl24 | spl26 | spl28), inference(avatar_split_clause, [status(thm)], [c25, sdef20, sdef24, sdef26, sdef28])).
cnf(c26, plain, ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(ff,tt,tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp16, plain, (spl21 | spl22 | spl29 | spl30), inference(avatar_split_clause, [status(thm)], [c26, sdef21, sdef22, sdef29, sdef30])).
cnf(c27, plain, ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(ff,tt,ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp17, plain, (spl21 | spl24 | spl29 | spl31), inference(avatar_split_clause, [status(thm)], [c27, sdef21, sdef24, sdef29, sdef31])).
cnf(c28, plain, ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(ff,ff,tt), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp18, plain, (spl22 | spl26 | spl29 | spl32), inference(avatar_split_clause, [status(thm)], [c28, sdef22, sdef26, sdef29, sdef32])).
cnf(c29, plain, ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~orec3(ff,ff,ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(ssp19, plain, (spl24 | spl26 | spl29 | spl33), inference(avatar_split_clause, [status(thm)], [c29, sdef24, sdef26, sdef29, sdef33])).
cnf(p359, plain, (def0(X0,X1) | ~more(X0,X1) | ~spl9), inference(resolution, [status(thm)], [p18, c1])).
cnf(p360, plain, (def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl9 | ~spl26), inference(resolution, [status(thm)], [p359, p50])).
cnf(p362_f0, plain, (tag_nat(ts(c1x(x),c2y(y))) = tag_nat(ts(c1y(y),c2x(x))) | ~spl9 | ~spl26), inference(resolution, [status(thm)], [c11, p360])).
cnf(p362, plain, (ts(c1x(x),c2y(y)) = ts(c1y(y),c2x(x)) | ~spl9 | ~spl26), inference(demodulation, [status(thm)], [p362_f0, c33])).
cnf(ssp21, plain, (~spl9 | ~spl26 | spl29), inference(avatar_split_clause, [status(thm)], [p362, sdef29])).
cnf(p34, plain, (~def2(X0,X1) | ~less(X0,X1) | ~spl17), inference(avatar_component_clause, [status(thm)], [sdef17])).
cnf(p309, plain, (~def2(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl17 | ~spl24), inference(resolution, [status(thm)], [p34, p45])).
cnf(p467, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl17 | ~spl24), inference(resolution, [status(thm)], [c12, p309])).
cnf(ssp23, plain, (~spl17 | ~spl24 | spl21 | spl34), inference(avatar_split_clause, [status(thm)], [p467, sdef21, sdef34])).
cnf(p31, plain, (~def2(X0,X1) | less(X0,X1) | ~spl15), inference(avatar_component_clause, [status(thm)], [sdef15])).
cnf(p909, plain, (~def2(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl15 | ~spl22), inference(resolution, [status(thm)], [p31, p41])).
cnf(p929, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~more(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl15 | ~spl22), inference(resolution, [status(thm)], [p909, c12])).
cnf(ssp27, plain, (~spl15 | ~spl22 | spl21 | spl34), inference(avatar_split_clause, [status(thm)], [p929, sdef21, sdef34])).
cnf(c17, plain, ~def2(X0,X1) | more(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p1223, plain, (~def2(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl21), inference(resolution, [status(thm)], [c17, p40])).
cnf(p1303, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl10 | ~spl21), inference(resolution, [status(thm)], [p1223, p22])).
cnf(ssp28, plain, (~spl10 | ~spl21 | spl24 | spl34), inference(avatar_split_clause, [status(thm)], [p1303, sdef24, sdef34])).
cnf(p1343, plain, (~def0(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~less(ts(c1x(x),c2y(y)),ts(c1y(y),c2x(x))) | ~spl12 | ~spl21), inference(resolution, [status(thm)], [p25, p1223])).
cnf(ssp30, plain, (~spl12 | ~spl21 | spl22 | spl34), inference(avatar_split_clause, [status(thm)], [p1343, sdef22, sdef34])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, ssp3, ssp4, ssp5, ssp6, ssp7, ssp9, ssp10, ssp11, ssp12, ssp13, ssp14, ssp15, ssp16, ssp17, ssp18, ssp19, ssp21, ssp23, ssp27, ssp28, ssp30, sct0, sct1, sct2, sct3, sct4, sct5, sct6, sct7, sct8, sct9, sct10, sct11, sct14, sct18, sct19, sct26, sct28, sct29, sct30, sct39, sct40, sct41, sct42, sct43, sct45, sct49, sct50, sct51, sct53])).
% SZS output end Proof for input
