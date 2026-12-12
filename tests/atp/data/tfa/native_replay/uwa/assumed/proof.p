% SZS output start Proof for input
tff(proof_guard_0,type,spl5:$o).
tff(proof_guard_2,type,spl2:$o).
tff(proof_guard_10,type,spl4:$o).
tff(proof_guard_19,type,spl1:$o).
tff(proof_guard_24,type,spl6:$o).
tff(proof_guard_27,type,spl3:$o).
tff(proof_guard_35,type,spl0:$o).
tff(sdef5, definition, (spl5 <=> 0 != f(c)), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
tff(p21, plain, (0 != f(c) | ~ (spl5)), inference(avatar_component_clause, [status(thm)], [sdef5])).
tff(sdef2, definition, (spl2 <=> 0 = f(c)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
tff(p7, plain, (0 = f(c) | ~ (spl2)), inference(avatar_component_clause, [status(thm)], [sdef2])).
tff(p22, plain, (~ (spl2) | ~ (spl5)), inference(resolution, [status(thm)], [p21, p7])).
tff(sct0, plain, (~ (spl2) | ~ (spl5)), inference(avatar_contradiction_clause, [status(thm)], [p22])).
tff(f3, axiom, 1 != c, file('input', nonunit)).
tff(c3, plain, 1 != c, inference(cnf_transformation, [status(thm)], [f3])).
tff(sdef4, definition, (spl4 <=> 1 = c), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
tff(p20, plain, (1 = c | ~ (spl4)), inference(avatar_component_clause, [status(thm)], [sdef4])).
tff(p26, plain, ~ (spl4), inference(resolution, [status(thm)], [c3, p20])).
tff(sct1, plain, ~ (spl4), inference(avatar_contradiction_clause, [status(thm)], [p26])).
tff(f5, conjecture, $product(2,power(2,$sum(f(c),-1))) = c, file('input', goal)).
tff(f5_neg, negated_conjecture, ~ ($product(2,power(2,$sum(f(c),-1))) = c), inference(negated_conjecture, [status(cth)], [f5])).
tff(f5_nnf, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(nnf_transformation, [status(thm)], [f5_neg])).
tff(f5_sk, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(skolemisation, [status(esa)], [f5_nnf])).
tff(c5, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(cnf_transformation, [status(esa)], [f5_sk])).
tff(sdef1, definition, (spl1 <=> $product(2,power(2,$sum(f(c),-1))) = c), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
tff(p4, plain, ($product(2,power(2,$sum(f(c),-1))) = c | ~ (spl1)), inference(avatar_component_clause, [status(thm)], [sdef1])).
tff(p28, plain, ~ (spl1), inference(resolution, [status(thm)], [c5, p4])).
tff(sct2, plain, ~ (spl1), inference(avatar_contradiction_clause, [status(thm)], [p28])).
tff(p49, plain, (~ ($less($sum(f(c),-1),0)) | $less(f(c),1)), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef6, definition, (spl6 <=> $less($sum(f(c),-1),0)), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
tff(p25, plain, ($less($sum(f(c),-1),0) | ~ (spl6)), inference(avatar_component_clause, [status(thm)], [sdef6])).
tff(p50, plain, ($less(f(c),1) | ~ (spl6)), inference(resolution, [status(thm)], [p49, p25])).
tff(sdef3, definition, (spl3 <=> ~ ($less(f(c),1))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
tff(p8, plain, (~ ($less(f(c),1)) | ~ (spl3)), inference(avatar_component_clause, [status(thm)], [sdef3])).
tff(p51, plain, (~ (spl3) | ~ (spl6)), inference(resolution, [status(thm)], [p50, p8])).
tff(sct3, plain, (~ (spl3) | ~ (spl6)), inference(avatar_contradiction_clause, [status(thm)], [p51])).
tff(f2, axiom, (power(2,f(c)) = c | $product(2,power(2,$sum(f(c),-1))) = c), file('input', value)).
tff(c2, plain, (power(2,f(c)) = c | $product(2,power(2,$sum(f(c),-1))) = c), inference(cnf_transformation, [status(thm)], [f2])).
tff(sdef0, definition, (spl0 <=> power(2,f(c)) = c), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
tff(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c2, sdef0, sdef1])).
tff(f4, axiom, (0 = f(c) | ~ ($less(f(c),1))), inference(theory_normalization, [status(thm)], [file('input', bound)])).
tff(c4, plain, (0 = f(c) | ~ ($less(f(c),1))), inference(cnf_transformation, [status(thm)], [f4])).
tff(ssp1, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [c4, sdef2, sdef3])).
tff(f0, axiom, (! [X:$int] : 1 = power(X,0)), file('input', zero)).
tff(c0, plain, (! [X0:$int] : 1 = power(X0,0)), inference(cnf_transformation, [status(thm)], [f0])).
tff(p3, plain, (power(2,f(c)) = c | ~ (spl0)), inference(avatar_component_clause, [status(thm)], [sdef0])).
tff(p19, plain, (1 = c | (0 != f(c) | ~ (spl0))), inference(constrained_superposition, [status(thm)], [c0, p3])).
tff(ssp2, plain, (~ (spl0) | (spl4 | spl5)), inference(avatar_split_clause, [status(thm)], [p19, sdef4, sdef5])).
tff(f1, axiom, (! [N:$int,B:$int] : ($product(B,power(B,N)) = power(B,$sum(N,1)) | $less(N,0))), file('input', successor)).
tff(c1, plain, (! [X1:$int,X0:$int] : ($product(X1,power(X1,X0)) = power(X1,$sum(X0,1)) | $less(X0,0))), inference(cnf_transformation, [status(thm)], [f1])).
tff(p23, plain, (! [X0:$int] : ($less(X0,0) | ($product(2,power(2,X0)) = c | (f(c) != $sum(X0,1) | ~ (spl0))))), inference(constrained_superposition, [status(thm)], [c1, p3])).
tff(p24, plain, ($less($sum(f(c),-1),0) | ($product(2,power(2,$sum(f(c),-1))) = c | ~ (spl0))), inference(gaussian_variable_elimination, [status(thm)], [p23, theory(arithmetic)])).
tff(ssp3, plain, (~ (spl0) | (spl1 | spl6)), inference(avatar_split_clause, [status(thm)], [p24, sdef1, sdef6])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, ssp3, sct0, sct1, sct2, sct3])).
% SZS output end Proof for input
