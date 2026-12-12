% SZS output start Proof for input
fof(f35, axiom, (! [Y19] : (app_i_o(abs30,Y19) <=> (! [X1] : (! [Y20] : (reli(Y19,Y20) => thf_csk_1(X1,Y20)))))), introduced(definition, [new_symbols(definition, [abs30])])).
fof(f35_nnf, plain, ! [Y19] : (((~(app_i_o(abs30,Y19)) | ! [X1,Y20] : ((~(reli(Y19,Y20)) | thf_csk_1(X1,Y20)))) & (app_i_o(abs30,Y19) | ? [X1,Y20] : ((reli(Y19,Y20) & ~(thf_csk_1(X1,Y20))))))), inference(nnf_transformation, [status(thm)], [f35])).
fof(f35_sk, plain, ! [Y19,Y20,X1] : (((~(app_i_o(abs30,Y19)) | (~(reli(Y19,Y20)) | thf_csk_1(X1,Y20))) & (app_i_o(abs30,Y19) | (reli(Y19,sk119(Y19)) & ~(thf_csk_1(sk118(Y19),sk119(Y19))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk118,sk119])], [f35_nnf])).
cnf(c180, plain, app_i_o(abs30,X0) | reli(X0,sk119(X0)), inference(cnf_transformation, [status(esa)], [f35_sk])).
fof(f4, axiom, (! [A4] : (! [W4] : (~ ((! [Y8] : (reli(W4,Y8) => (! [Y9] : (relr(Y8,Y9) => app_i_o(A4,Y9)))))) | (! [Y10] : (relr(W4,Y10) => (! [Y11] : (reli(Y10,Y11) => app_i_o(A4,Y11)))))))), file('input', ax_i_r_commute), [definition_unfolding([mvalid, mimpl, mor, mnot, mbox])]).
fof(f4_nnf, plain, ! [A4,W4] : ((? [Y8] : ((reli(W4,Y8) & ? [Y9] : ((relr(Y8,Y9) & ~(app_i_o(A4,Y9)))))) | ! [Y10] : ((~(relr(W4,Y10)) | ! [Y11] : ((~(reli(Y10,Y11)) | app_i_o(A4,Y11))))))), inference(nnf_transformation, [status(thm)], [f4])).
fof(f4_sk, plain, ! [W4,A4,Y10,Y11] : (((reli(W4,sk4(A4,W4)) & (relr(sk4(A4,W4),sk5(A4,W4)) & ~(app_i_o(A4,sk5(A4,W4))))) | (~(relr(W4,Y10)) | (~(reli(Y10,Y11)) | app_i_o(A4,Y11))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk4,sk5])], [f4_nnf])).
cnf(c8, plain, ~relr(X1,X4) | ~reli(X4,X5) | app_i_o(X0,X5) | reli(X1,sk4(X0,X1)), inference(cnf_transformation, [status(esa)], [f4_sk])).
fof(f5, conjecture, (! [W5] : (! [Y12] : (reli(W5,Y12) => (~ ((! [Y13] : (reli(Y12,Y13) => (! [X] : (! [Y14] : (reli(Y13,Y14) => (! [Y15] : (relr(Y14,Y15) => (! [Y16] : (reli(Y15,Y16) => thf_csk_1(X,Y16))))))))))) | (! [Y17] : (reli(Y12,Y17) => (! [Y18] : (relr(Y17,Y18) => (! [Y19] : (reli(Y18,Y19) => (! [X1] : (! [Y20] : (reli(Y19,Y20) => thf_csk_1(X1,Y20)))))))))))))), file('input', cs4_barcan), [definition_unfolding([cs4_valid_def, mvalid, cs4_impl, mbox, mimpl, mor, mnot, cs4_all, mall, cs4_box, cs4_atom]), new_symbols(skolem, [thf_csk_1])]).
fof(f5_neg, negated_conjecture, ~((! [W5] : (! [Y12] : (reli(W5,Y12) => (~ ((! [Y13] : (reli(Y12,Y13) => (! [X] : (! [Y14] : (reli(Y13,Y14) => (! [Y15] : (relr(Y14,Y15) => (! [Y16] : (reli(Y15,Y16) => thf_csk_1(X,Y16))))))))))) | (! [Y17] : (reli(Y12,Y17) => (! [Y18] : (relr(Y17,Y18) => (! [Y19] : (reli(Y18,Y19) => (! [X1] : (! [Y20] : (reli(Y19,Y20) => thf_csk_1(X1,Y20))))))))))))))), inference(negated_conjecture, [status(cth)], [f5])).
fof(f5_nnf, plain, ? [W5,Y12] : ((reli(W5,Y12) & (! [Y13] : ((~(reli(Y12,Y13)) | ! [X,Y14] : ((~(reli(Y13,Y14)) | ! [Y15] : ((~(relr(Y14,Y15)) | ! [Y16] : ((~(reli(Y15,Y16)) | thf_csk_1(X,Y16))))))))) & ? [Y17] : ((reli(Y12,Y17) & ? [Y18] : ((relr(Y17,Y18) & ? [Y19] : ((reli(Y18,Y19) & ? [X1,Y20] : ((reli(Y19,Y20) & ~(thf_csk_1(X1,Y20))))))))))))), inference(nnf_transformation, [status(thm)], [f5_neg])).
fof(f5_sk, plain, ! [Y13,Y14,Y15,Y16,X] : ((reli(sk6,sk7) & ((~(reli(sk7,Y13)) | (~(reli(Y13,Y14)) | (~(relr(Y14,Y15)) | (~(reli(Y15,Y16)) | thf_csk_1(X,Y16))))) & (reli(sk7,sk8) & (relr(sk8,sk9) & (reli(sk9,sk10) & (reli(sk10,sk12) & ~(thf_csk_1(sk11,sk12))))))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk6,sk7,sk8,sk9,sk10,sk11,sk12])], [f5_nnf])).
cnf(c14, plain, relr(sk8,sk9), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p262, plain, ~reli(sk9,X0) | app_i_o(X1,X0) | reli(sk8,sk4(X1,sk8)), inference(resolution, [status(thm)], [c8, c14])).
cnf(c15, plain, reli(sk9,sk10), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p266, plain, app_i_o(X0,sk10) | reli(sk8,sk4(X0,sk8)), inference(resolution, [status(thm)], [p262, c15])).
cnf(c12, plain, ~reli(sk7,X2) | ~reli(X2,X4) | ~relr(X4,X5) | ~reli(X5,X6) | thf_csk_1(X3,X6), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(c13, plain, reli(sk7,sk8), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p214, plain, ~reli(sk8,X0) | ~relr(X0,X1) | ~reli(X1,X2) | thf_csk_1(X3,X2), inference(resolution, [status(thm)], [c12, c13])).
cnf(p272, plain, app_i_o(X0,sk10) | ~relr(sk4(X0,sk8),X1) | ~reli(X1,X2) | thf_csk_1(X3,X2), inference(resolution, [status(thm)], [p266, p214])).
cnf(c9, plain, ~relr(X1,X4) | ~reli(X4,X5) | app_i_o(X0,X5) | relr(sk4(X0,X1),sk5(X0,X1)), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p286, plain, ~reli(sk9,X0) | app_i_o(X1,X0) | relr(sk4(X1,sk8),sk5(X1,sk8)), inference(resolution, [status(thm)], [c9, c14])).
cnf(p299, plain, app_i_o(X0,sk10) | relr(sk4(X0,sk8),sk5(X0,sk8)), inference(resolution, [status(thm)], [p286, c15])).
cnf(p309, plain, app_i_o(X0,sk10) | ~reli(sk5(X0,sk8),X1) | thf_csk_1(X2,X1), inference(resolution, [status(thm)], [p272, p299])).
cnf(p10476, plain, app_i_o(abs30,sk5(X0,sk8)) | app_i_o(X0,sk10) | thf_csk_1(X1,sk119(sk5(X0,sk8))), inference(resolution, [status(thm)], [c180, p309])).
cnf(c181, plain, app_i_o(abs30,X0) | ~thf_csk_1(sk118(X0),sk119(X0)), inference(cnf_transformation, [status(esa)], [f35_sk])).
cnf(p11266, plain, app_i_o(abs30,sk5(X0,sk8)) | app_i_o(X0,sk10), inference(resolution, [status(thm)], [p10476, c181])).
cnf(c10, plain, ~relr(X1,X4) | ~reli(X4,X5) | app_i_o(X0,X5) | ~app_i_o(X0,sk5(X0,X1)), inference(cnf_transformation, [status(esa)], [f4_sk])).
cnf(p11267, plain, app_i_o(abs30,sk10) | ~relr(sk8,X0) | ~reli(X0,X1) | app_i_o(abs30,X1), inference(resolution, [status(thm)], [p11266, c10])).
cnf(p11268, plain, app_i_o(abs30,sk10) | ~reli(sk9,X0) | app_i_o(abs30,X0), inference(resolution, [status(thm)], [p11267, c14])).
cnf(p11291, plain, app_i_o(abs30,sk10), inference(resolution, [status(thm)], [p11268, c15])).
cnf(c179, plain, ~app_i_o(abs30,X0) | ~reli(X0,X2) | thf_csk_1(X1,X2), inference(cnf_transformation, [status(esa)], [f35_sk])).
cnf(p11368, plain, ~reli(sk10,X0) | thf_csk_1(X1,X0), inference(resolution, [status(thm)], [p11291, c179])).
cnf(c16, plain, reli(sk10,sk12), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p11369, plain, thf_csk_1(X0,sk12), inference(resolution, [status(thm)], [p11368, c16])).
cnf(c17, plain, ~thf_csk_1(sk11,sk12), inference(cnf_transformation, [status(esa)], [f5_sk])).
cnf(p11415, plain, $false, inference(resolution, [status(thm)], [p11369, c17])).
% SZS output end Proof for input
