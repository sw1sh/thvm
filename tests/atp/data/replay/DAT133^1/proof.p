% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(f0, axiom, th1_symbol_34_0(th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))), file('input', fact_0__092_060open_062finite_A_I_123n_O_Aenat_An_A_060_Allength_A_Iltl_A_IldropWhile_A_I_092_060lambda_062x_O_A_092_060not_062_AP_Ax_J_Axs_J_J_125_A_092_060inter_062_A_123n_O_AP_A_Ilnth_A_Iltl_A_IldropWhile_A_I_092_060lambda_062x_O_A_092_060not_062_AP_Ax_J_Axs_J_J_An_J_125_J_092_060close_062)).
fof(f0_nnf, plain, th1_symbol_34_0(th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))), inference(nnf_transformation, [status(thm)], [f0])).
cnf(c0, plain, th1_symbol_34_0(th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))), inference(cnf_transformation, [status(esa)], [f0_nnf])).
fof(f74, axiom, (! [F1] : (! [H] : (th1_symbol_34_0(F1) => th1_symbol_34_0(th1_symbol_42_0(H,F1))))), file('input', fact_4_finite__imageI), [type_instantiation]).
fof(f74_nnf, plain, ! [F1,H] : ((~(th1_symbol_34_0(F1)) | th1_symbol_34_0(th1_symbol_42_0(H,F1)))), inference(nnf_transformation, [status(thm)], [f74])).
fof(f74_sk, plain, ! [F1,H] : ((~(th1_symbol_34_0(F1)) | th1_symbol_34_0(th1_symbol_42_0(H,F1)))), inference(skolemisation, [status(esa)], [f74_nnf])).
cnf(c113, plain, ~th1_symbol_34_0(X0) | th1_symbol_34_0(th1_symbol_42_0(X1,X0)), inference(cnf_transformation, [status(esa)], [f74_sk])).
fof(f72, conjecture, th1_symbol_34_0(th1_symbol_42_0(th1_symbol_36_1(app_nat_nat(th1_symbol_36_1(n),th1_symbol_35_1)),th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3)))), file('input', conj_0)).
fof(f72_neg, negated_conjecture, ~(th1_symbol_34_0(th1_symbol_42_0(th1_symbol_36_1(app_nat_nat(th1_symbol_36_1(n),th1_symbol_35_1)),th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))))), inference(negated_conjecture, [status(cth)], [f72])).
fof(f72_nnf, plain, ~(th1_symbol_34_0(th1_symbol_42_0(th1_symbol_36_1(app_nat_nat(th1_symbol_36_1(n),th1_symbol_35_1)),th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))))), inference(nnf_transformation, [status(thm)], [f72_neg])).
fof(f72_sk, plain, ~(th1_symbol_34_0(th1_symbol_42_0(th1_symbol_36_1(app_nat_nat(th1_symbol_36_1(n),th1_symbol_35_1)),th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))))), inference(skolemisation, [status(esa)], [f72_nnf])).
cnf(c110, plain, ~th1_symbol_34_0(th1_symbol_42_0(th1_symbol_36_1(app_nat_nat(th1_symbol_36_1(n),th1_symbol_35_1)),th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3)))), inference(cnf_transformation, [status(esa)], [f72_sk])).
cnf(p109, plain, ~th1_symbol_34_0(th1_symbol_37_0(th1_symbol_41_0(lam2),th1_symbol_41_0(lam3))), inference(resolution, [status(thm)], [c113, c110])).
cnf(p110, plain, $false, inference(resolution, [status(thm)], [c0, p109])).
% SZS output end Proof for input
% SZS output end Proof for input
