% 24 irrelevant splits p_i(X) | q_i(Y), then e(X) | f(Y), a(X) | b(Y) and
% four ground pairs: the guard theory closes only by search (no unit
% propagates at the start).  The node-budgeted DPLL the CDCL solver
% replaced gave up on it (tests/atp/test_fol.c,
% fol/avatar-incremental-solver; tests/atp/test_atp_avatar.c).
cnf(pq0, axiom, (p0(X) | q0(Y))).
cnf(pq1, axiom, (p1(X) | q1(Y))).
cnf(pq2, axiom, (p2(X) | q2(Y))).
cnf(pq3, axiom, (p3(X) | q3(Y))).
cnf(pq4, axiom, (p4(X) | q4(Y))).
cnf(pq5, axiom, (p5(X) | q5(Y))).
cnf(pq6, axiom, (p6(X) | q6(Y))).
cnf(pq7, axiom, (p7(X) | q7(Y))).
cnf(pq8, axiom, (p8(X) | q8(Y))).
cnf(pq9, axiom, (p9(X) | q9(Y))).
cnf(pq10, axiom, (p10(X) | q10(Y))).
cnf(pq11, axiom, (p11(X) | q11(Y))).
cnf(pq12, axiom, (p12(X) | q12(Y))).
cnf(pq13, axiom, (p13(X) | q13(Y))).
cnf(pq14, axiom, (p14(X) | q14(Y))).
cnf(pq15, axiom, (p15(X) | q15(Y))).
cnf(pq16, axiom, (p16(X) | q16(Y))).
cnf(pq17, axiom, (p17(X) | q17(Y))).
cnf(pq18, axiom, (p18(X) | q18(Y))).
cnf(pq19, axiom, (p19(X) | q19(Y))).
cnf(pq20, axiom, (p20(X) | q20(Y))).
cnf(pq21, axiom, (p21(X) | q21(Y))).
cnf(pq22, axiom, (p22(X) | q22(Y))).
cnf(pq23, axiom, (p23(X) | q23(Y))).
cnf(ef, axiom, (e(X) | f(Y))).
cnf(ab, axiom, (a(X) | b(Y))).
cnf(ae, negated_conjecture, (~a(c) | ~e(c))).
cnf(be, negated_conjecture, (~b(c) | ~e(c))).
cnf(af, negated_conjecture, (~a(c) | ~f(c))).
cnf(bf, negated_conjecture, (~b(c) | ~f(c))).
