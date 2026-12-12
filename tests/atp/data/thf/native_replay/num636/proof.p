% SZS output start Proof for /sandbox-workspace/candidate/tests/atp/data/inproc_lanes/NUM636^1.p
% SZS output start Proof for input
fof(f5, conjecture, ~ (suc(x) = x), file('input', satz2)).
fof(f5_neg, negated_conjecture, ~(~ (suc(x) = x)), inference(negated_conjecture, [status(cth)], [f5])).
fof(f5_nnf, plain, suc(x) = x, inference(nnf_transformation, [status(thm)], [f5_neg])).
cnf(c7, plain, suc(x) = x, inference(cnf_transformation, [status(esa)], [f5_nnf])).
fof(f3, axiom, (! [Xx2] : ~ (suc(Xx2) = n_1)), file('input', ax3)).
fof(f3_nnf, plain, ! [Xx2] : (suc(Xx2) != n_1), inference(nnf_transformation, [status(thm)], [f3])).
fof(f3_sk, plain, ! [Xx2] : (suc(Xx2) != n_1), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c5, plain, suc(X0) != n_1, inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p32, plain, x != n_1, inference(superposition, [status(thm)], [c7, c5])).
fof(sdef0, definition, (spl0 <=> (app_nat_o(eq_nat_o(x),n_1))), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
cnf(p128, plain, (app_nat_o(eq_nat_o(x),n_1) | ~spl0), inference(avatar_component_clause, [status(thm)], [sdef0])).
fof(f10, axiom, (! [Y1] : (! [X] : (app_nat_o(eq_nat_o(Y1),X) <=> tag_nat(X) = tag_nat(Y1)))), introduced(definition, [new_symbols(definition, [eq_nat_o])])).
fof(f10_nnf, plain, ! [Y1,X] : (((~(app_nat_o(eq_nat_o(Y1),X)) | tag_nat(X) = tag_nat(Y1)) & (app_nat_o(eq_nat_o(Y1),X) | tag_nat(X) != tag_nat(Y1)))), inference(nnf_transformation, [status(thm)], [f10])).
fof(f10_sk, plain, ! [Y1,X] : (((~(app_nat_o(eq_nat_o(Y1),X)) | tag_nat(X) = tag_nat(Y1)) & (app_nat_o(eq_nat_o(Y1),X) | tag_nat(X) != tag_nat(Y1)))), inference(skolemisation, [status(esa)], [f10_nnf])).
cnf(c18, plain, ~app_nat_o(eq_nat_o(X0),X1) | tag_nat(X1) = tag_nat(X0), inference(cnf_transformation, [status(esa)], [f10_sk])).
fof(f15, axiom, tag_nat(x) = x, introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f15_nnf, plain, tag_nat(x) = x, inference(nnf_transformation, [status(thm)], [f15])).
cnf(c28, plain, tag_nat(x) = x, inference(cnf_transformation, [status(esa)], [f15_nnf])).
fof(f4, axiom, (! [Xx3] : (! [Xy] : (~ (tag_nat(Xx3) = tag_nat(Xy)) => ~ (suc(Xx3) = suc(Xy))))), file('input', satz1)).
fof(f4_nnf, plain, ! [Xx3,Xy] : ((tag_nat(Xx3) = tag_nat(Xy) | suc(Xx3) != suc(Xy))), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ! [Xx3,Xy] : ((tag_nat(Xx3) = tag_nat(Xy) | suc(Xx3) != suc(Xy))), inference(skolemisation, [status(esa)], [f4_nnf])).
cnf(c6, plain, tag_nat(X0) = tag_nat(X1) | suc(X0) != suc(X1), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p35, plain, tag_nat(x) = tag_nat(X0) | x != suc(X0), inference(superposition, [status(thm)], [c7, c6])).
cnf(p37, plain, x = tag_nat(X0) | x != suc(X0), inference(demodulation, [status(thm)], [c28, p35])).
cnf(p39, plain, x = tag_nat(x) | x != x, inference(superposition, [status(thm)], [c7, p37])).
cnf(p40, plain, x = tag_nat(x), inference(equality_resolution, [status(thm)], [p39])).
cnf(p59, plain, ~app_nat_o(eq_nat_o(x),X0) | x = tag_nat(X0), inference(superposition, [status(thm)], [c18, p40])).
fof(f13, axiom, tag_nat(n_1) = n_1, introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f13_nnf, plain, tag_nat(n_1) = n_1, inference(nnf_transformation, [status(thm)], [f13])).
cnf(c26, plain, tag_nat(n_1) = n_1, inference(cnf_transformation, [status(esa)], [f13_nnf])).
cnf(p147_f0, plain, (x = tag_nat(n_1) | ~spl0), inference(resolution, [status(thm)], [p128, p59])).
cnf(p147, plain, (x = n_1 | ~spl0), inference(demodulation, [status(thm)], [p147_f0, c26])).
cnf(p148, plain, ($false | ~spl0), inference(resolution, [status(thm)], [p32, p147])).
cnf(p149, plain, (~app_nat_o(eq_nat_o(x),n_1)), inference(avatar_contradiction_clause, [status(thm)], [p148, sdef0])).
fof(sdef25, definition, (spl25 <=> (~esti(n_1,setof(not_nat_o(eq_nat_o(x)))))), introduced(definition, [new_symbols(naming, [spl25])], [avatar_definition])).
cnf(p1044, plain, (~esti(n_1,setof(not_nat_o(eq_nat_o(x)))) | ~spl25), inference(avatar_component_clause, [status(thm)], [sdef25])).
fof(f2, axiom, (! [Xp1] : (! [Xs2] : (app_nat_o(Xp1,Xs2) => esti(Xs2,setof(Xp1))))), file('input', estii)).
fof(f2_nnf, plain, ! [Xp1,Xs2] : ((~(app_nat_o(Xp1,Xs2)) | esti(Xs2,setof(Xp1)))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ! [Xp1,Xs2] : ((~(app_nat_o(Xp1,Xs2)) | esti(Xs2,setof(Xp1)))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c4, plain, ~app_nat_o(X0,X1) | esti(X1,setof(X0)), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p1068, plain, (~app_nat_o(not_nat_o(eq_nat_o(x)),n_1) | ~spl25), inference(resolution, [status(thm)], [p1044, c4])).
fof(f7, axiom, (! [P] : (! [X] : (app_nat_o(not_nat_o(P),X) <=> ~ (app_nat_o(P,X))))), introduced(definition, [new_symbols(definition, [not_nat_o])])).
fof(f7_nnf, plain, ! [P,X] : (((~(app_nat_o(not_nat_o(P),X)) | ~(app_nat_o(P,X))) & (app_nat_o(not_nat_o(P),X) | app_nat_o(P,X)))), inference(nnf_transformation, [status(thm)], [f7])).
fof(f7_sk, plain, ! [P,X] : (((~(app_nat_o(not_nat_o(P),X)) | ~(app_nat_o(P,X))) & (app_nat_o(not_nat_o(P),X) | app_nat_o(P,X)))), inference(skolemisation, [status(esa)], [f7_nnf])).
cnf(c11, plain, app_nat_o(not_nat_o(X0),X1) | app_nat_o(X0,X1), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p1074, plain, (app_nat_o(eq_nat_o(x),n_1) | ~spl25), inference(resolution, [status(thm)], [p1068, c11])).
cnf(p1075, plain, ($false | ~spl25), inference(resolution, [status(thm)], [p149, p1074])).
cnf(sct2, plain, (~spl25), inference(avatar_contradiction_clause, [status(thm)], [p1075])).
fof(sdef26, definition, (spl26 <=> (! [X0] : (esti(X0,setof(not_nat_o(eq_nat_o(x))))))), introduced(definition, [new_symbols(naming, [spl26])], [avatar_definition])).
cnf(p1045, plain, (esti(X0,setof(not_nat_o(eq_nat_o(x)))) | ~spl26), inference(avatar_component_clause, [status(thm)], [sdef26])).
fof(f0, axiom, (! [Xp] : (! [Xs] : (esti(Xs,setof(Xp)) => app_nat_o(Xp,Xs)))), file('input', estie)).
fof(f0_nnf, plain, ! [Xp,Xs] : ((~(esti(Xs,setof(Xp))) | app_nat_o(Xp,Xs))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [Xs,Xp] : ((~(esti(Xs,setof(Xp))) | app_nat_o(Xp,Xs))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, ~esti(X1,setof(X0)) | app_nat_o(X0,X1), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p1082, plain, (app_nat_o(not_nat_o(eq_nat_o(x)),X0) | ~spl26), inference(resolution, [status(thm)], [p1045, c0])).
cnf(c10, plain, ~app_nat_o(not_nat_o(X0),X1) | ~app_nat_o(X0,X1), inference(cnf_transformation, [status(esa)], [f7_sk])).
cnf(p1088, plain, (~app_nat_o(eq_nat_o(x),X0) | ~spl26), inference(resolution, [status(thm)], [p1082, c10])).
cnf(c19, plain, app_nat_o(eq_nat_o(X0),X1) | tag_nat(X1) != tag_nat(X0), inference(cnf_transformation, [status(esa)], [f10_sk])).
cnf(p66, plain, app_nat_o(eq_nat_o(X0),X0), inference(equality_resolution, [status(thm)], [c19])).
cnf(p1237, plain, ($false | ~spl26), inference(resolution, [status(thm)], [p1088, p66])).
cnf(sct3, plain, (~spl26), inference(avatar_contradiction_clause, [status(thm)], [p1237])).
fof(sdef43, definition, (spl43 <=> (esti(x,setof(not_nat_o(eq_nat_o(x)))))), introduced(definition, [new_symbols(naming, [spl43])], [avatar_definition])).
cnf(p1529, plain, (esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl43), inference(avatar_component_clause, [status(thm)], [sdef43])).
fof(sdef39, definition, (spl39 <=> (~esti(x,setof(not_nat_o(eq_nat_o(x)))))), introduced(definition, [new_symbols(naming, [spl39])], [avatar_definition])).
cnf(p1402, plain, (~esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl39), inference(avatar_component_clause, [status(thm)], [sdef39])).
cnf(p1530, plain, ($false | ~spl39 | ~spl43), inference(resolution, [status(thm)], [p1529, p1402])).
cnf(sct4, plain, (~spl39 | ~spl43), inference(avatar_contradiction_clause, [status(thm)], [p1530])).
fof(sdef35, definition, (spl35 <=> (! [X0] : (esti(X0,setof(not_nat_o(eq_nat_o(x))))))), introduced(definition, [new_symbols(naming, [spl35])], [avatar_definition])).
cnf(p1273, plain, (esti(X0,setof(not_nat_o(eq_nat_o(x)))) | ~spl35), inference(avatar_component_clause, [status(thm)], [sdef35])).
cnf(p1563, plain, (app_nat_o(not_nat_o(eq_nat_o(x)),X0) | ~spl35), inference(resolution, [status(thm)], [p1273, c0])).
cnf(p1564, plain, (~app_nat_o(eq_nat_o(x),X0) | ~spl35), inference(resolution, [status(thm)], [p1563, c10])).
cnf(p1588, plain, ($false | ~spl35), inference(resolution, [status(thm)], [p1564, p66])).
cnf(sct6, plain, (~spl35), inference(avatar_contradiction_clause, [status(thm)], [p1588])).
fof(f1, axiom, (! [Xs1] : (esti(n_1,Xs1) => ((! [Xx] : ((tag_nat(Xx) = Xx) => (esti(Xx,Xs1) => esti(suc(Xx),Xs1)))) => (! [Xx1] : esti(Xx1,Xs1))))), file('input', ax5)).
fof(f1_nnf, plain, ! [Xs1] : ((~(esti(n_1,Xs1)) | (? [Xx] : ((tag_nat(Xx) = Xx & (esti(Xx,Xs1) & ~(esti(suc(Xx),Xs1))))) | ! [Xx1] : (esti(Xx1,Xs1))))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ! [Xs1,Xx1] : ((~(esti(n_1,Xs1)) | ((tag_nat(sk0(Xs1)) = sk0(Xs1) & (esti(sk0(Xs1),Xs1) & ~(esti(suc(sk0(Xs1)),Xs1)))) | esti(Xx1,Xs1)))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0])], [f1_nnf])).
cnf(c3, plain, ~esti(n_1,X0) | esti(X2,X0) | ~esti(suc(sk0(X0)),X0), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p34, plain, ~app_nat_o(X0,suc(sk0(setof(X0)))) | ~esti(n_1,setof(X0)) | esti(X1,setof(X0)), inference(resolution, [status(thm)], [c4, c3])).
cnf(p153, plain, ~esti(n_1,setof(not_nat_o(X0))) | esti(X1,setof(not_nat_o(X0))) | app_nat_o(X0,suc(sk0(setof(not_nat_o(X0))))), inference(resolution, [status(thm)], [p34, c11])).
cnf(p1043, plain, ~esti(n_1,setof(not_nat_o(eq_nat_o(x)))) | esti(X0,setof(not_nat_o(eq_nat_o(x)))) | x = tag_nat(suc(sk0(setof(not_nat_o(eq_nat_o(x)))))), inference(resolution, [status(thm)], [p153, p59])).
fof(sdef27, definition, (spl27 <=> (x = tag_nat(suc(sk0(setof(not_nat_o(eq_nat_o(x)))))))), introduced(definition, [new_symbols(naming, [spl27])], [avatar_definition])).
cnf(ssp16, plain, (spl25 | spl26 | spl27), inference(avatar_split_clause, [status(thm)], [p1043, sdef25, sdef26, sdef27])).
cnf(p1076, plain, (esti(n_1,setof(not_nat_o(eq_nat_o(x))))), inference(avatar_contradiction_clause, [status(thm)], [p1075, sdef25])).
cnf(p1046, plain, (x = tag_nat(suc(sk0(setof(not_nat_o(eq_nat_o(x)))))) | ~spl27), inference(avatar_component_clause, [status(thm)], [sdef27])).
fof(f14, axiom, ! [X1] : tag_nat(suc(X1)) = suc(X1), introduced(definition, [new_symbols(definition, [tag_nat])])).
fof(f14_nnf, plain, ! [X1] : (tag_nat(suc(X1)) = suc(X1)), inference(nnf_transformation, [status(thm)], [f14])).
fof(f14_sk, plain, ! [X1] : (tag_nat(suc(X1)) = suc(X1)), inference(skolemisation, [status(esa)], [f14_nnf])).
cnf(c27, plain, tag_nat(suc(X0)) = suc(X0), inference(cnf_transformation, [status(esa)], [f14_sk])).
cnf(p1308, plain, (x = suc(sk0(setof(not_nat_o(eq_nat_o(x))))) | ~spl27), inference(superposition, [status(thm)], [p1046, c27])).
cnf(p1400, plain, (~esti(n_1,setof(not_nat_o(eq_nat_o(x)))) | esti(X0,setof(not_nat_o(eq_nat_o(x)))) | ~esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl27), inference(superposition, [status(thm)], [p1308, c3])).
cnf(p1401, plain, (esti(X0,setof(not_nat_o(eq_nat_o(x)))) | ~esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl27), inference(resolution, [status(thm)], [p1076, p1400])).
cnf(ssp27, plain, (~spl27 | spl35 | spl39), inference(avatar_split_clause, [status(thm)], [p1401, sdef35, sdef39])).
cnf(p1405, plain, (x = tag_nat(sk0(setof(not_nat_o(eq_nat_o(x))))) | ~spl27), inference(resolution, [status(thm)], [p1308, p37])).
cnf(c1, plain, ~esti(n_1,X0) | esti(X2,X0) | tag_nat(sk0(X0)) = sk0(X0), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p1441, plain, (~esti(n_1,setof(not_nat_o(eq_nat_o(x)))) | esti(X0,setof(not_nat_o(eq_nat_o(x)))) | x = sk0(setof(not_nat_o(eq_nat_o(x)))) | ~spl27), inference(superposition, [status(thm)], [p1405, c1])).
cnf(p1442, plain, (esti(X0,setof(not_nat_o(eq_nat_o(x)))) | x = sk0(setof(not_nat_o(eq_nat_o(x)))) | ~spl27), inference(resolution, [status(thm)], [p1076, p1441])).
fof(sdef41, definition, (spl41 <=> (x = sk0(setof(not_nat_o(eq_nat_o(x)))))), introduced(definition, [new_symbols(naming, [spl41])], [avatar_definition])).
cnf(ssp30, plain, (~spl27 | spl35 | spl41), inference(avatar_split_clause, [status(thm)], [p1442, sdef35, sdef41])).
cnf(p1443, plain, (x = sk0(setof(not_nat_o(eq_nat_o(x)))) | ~spl41), inference(avatar_component_clause, [status(thm)], [sdef41])).
cnf(c2, plain, ~esti(n_1,X0) | esti(X2,X0) | esti(sk0(X0),X0), inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p1527, plain, (~esti(n_1,setof(not_nat_o(eq_nat_o(x)))) | esti(X0,setof(not_nat_o(eq_nat_o(x)))) | esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl41), inference(superposition, [status(thm)], [p1443, c2])).
cnf(p1528, plain, (esti(X0,setof(not_nat_o(eq_nat_o(x)))) | esti(x,setof(not_nat_o(eq_nat_o(x)))) | ~spl41), inference(resolution, [status(thm)], [p1076, p1527])).
cnf(ssp32, plain, (~spl41 | spl35 | spl43), inference(avatar_split_clause, [status(thm)], [p1528, sdef35, sdef43])).
cnf(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp16, ssp27, ssp30, ssp32, sct2, sct3, sct4, sct6])).
% SZS output end Proof for input
