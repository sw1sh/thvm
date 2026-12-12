% SZS output start Proof for input
tff(proof_guard_0,type,spl3:$o).
tff(proof_guard_2,type,spl0:$o).
tff(proof_guard_10,type,spl2:$o).
tff(proof_guard_19,type,spl5:$o).
tff(proof_guard_24,type,spl4:$o).
tff(proof_guard_27,type,spl1:$o).
tff(sdef3, definition, (spl3 <=> 0 != f(c)), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
tff(p19, plain, (0 != f(c) | ~ (spl3)), inference(avatar_component_clause, [status(thm)], [sdef3])).
tff(sdef0, definition, (spl0 <=> 0 = f(c)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
tff(p5, plain, (0 = f(c) | ~ (spl0)), inference(avatar_component_clause, [status(thm)], [sdef0])).
tff(p20, plain, (~ (spl0) | ~ (spl3)), inference(resolution, [status(thm)], [p19, p5])).
tff(sct0, plain, (~ (spl0) | ~ (spl3)), inference(avatar_contradiction_clause, [status(thm)], [p20])).
tff(f3, axiom, 1 != c, file('input', nonunit)).
tff(c3, plain, 1 != c, inference(cnf_transformation, [status(thm)], [f3])).
tff(sdef2, definition, (spl2 <=> 1 = c), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
tff(p18, plain, (1 = c | ~ (spl2)), inference(avatar_component_clause, [status(thm)], [sdef2])).
tff(p25, plain, ~ (spl2), inference(resolution, [status(thm)], [c3, p18])).
tff(sct1, plain, ~ (spl2), inference(avatar_contradiction_clause, [status(thm)], [p25])).
tff(f5, conjecture, $product(2,power(2,$sum(f(c),-1))) = c, file('input', goal)).
tff(f5_neg, negated_conjecture, ~ ($product(2,power(2,$sum(f(c),-1))) = c), inference(negated_conjecture, [status(cth)], [f5])).
tff(f5_nnf, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(nnf_transformation, [status(thm)], [f5_neg])).
tff(f5_sk, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(skolemisation, [status(esa)], [f5_nnf])).
tff(c5, plain, $product(2,power(2,$sum(f(c),-1))) != c, inference(cnf_transformation, [status(esa)], [f5_sk])).
tff(sdef5, definition, (spl5 <=> $product(2,power(2,$sum(f(c),-1))) = c), introduced(definition, [new_symbols(naming, [spl5])], [avatar_definition])).
tff(p24, plain, ($product(2,power(2,$sum(f(c),-1))) = c | ~ (spl5)), inference(avatar_component_clause, [status(thm)], [sdef5])).
tff(p27, plain, ~ (spl5), inference(resolution, [status(thm)], [c5, p24])).
tff(sct2, plain, ~ (spl5), inference(avatar_contradiction_clause, [status(thm)], [p27])).
tff(p48, plain, (~ ($less($sum(f(c),-1),0)) | $less(f(c),1)), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef4, definition, (spl4 <=> $less($sum(f(c),-1),0)), introduced(definition, [new_symbols(naming, [spl4])], [avatar_definition])).
tff(p23, plain, ($less($sum(f(c),-1),0) | ~ (spl4)), inference(avatar_component_clause, [status(thm)], [sdef4])).
tff(p49, plain, ($less(f(c),1) | ~ (spl4)), inference(resolution, [status(thm)], [p48, p23])).
tff(sdef1, definition, (spl1 <=> ~ ($less(f(c),1))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
tff(p6, plain, (~ ($less(f(c),1)) | ~ (spl1)), inference(avatar_component_clause, [status(thm)], [sdef1])).
tff(p50, plain, (~ (spl1) | ~ (spl4)), inference(resolution, [status(thm)], [p49, p6])).
tff(sct3, plain, (~ (spl1) | ~ (spl4)), inference(avatar_contradiction_clause, [status(thm)], [p50])).
tff(f4, axiom, (0 = f(c) | ~ ($less(f(c),1))), inference(theory_normalization, [status(thm)], [file('input', bound)])).
tff(c4, plain, (0 = f(c) | ~ ($less(f(c),1))), inference(cnf_transformation, [status(thm)], [f4])).
tff(ssp0, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [c4, sdef0, sdef1])).
tff(f0, axiom, (! [X:$int] : 1 = power(X,0)), file('input', zero)).
tff(c0, plain, (! [X0:$int] : 1 = power(X0,0)), inference(cnf_transformation, [status(thm)], [f0])).
tff(f2, axiom, power(2,f(c)) = c, file('input', value)).
tff(f2_nnf, plain, power(2,f(c)) = c, inference(nnf_transformation, [status(thm)], [f2])).
tff(c2, plain, power(2,f(c)) = c, inference(cnf_transformation, [status(esa)], [f2_nnf])).
tff(p17, plain, (1 = c | 0 != f(c)), inference(constrained_superposition, [status(thm)], [c0, c2])).
tff(ssp1, plain, (spl2 | spl3), inference(avatar_split_clause, [status(thm)], [p17, sdef2, sdef3])).
tff(f1, axiom, (! [N:$int,B:$int] : ($product(B,power(B,N)) = power(B,$sum(N,1)) | $less(N,0))), file('input', successor)).
tff(c1, plain, (! [X1:$int,X0:$int] : ($product(X1,power(X1,X0)) = power(X1,$sum(X0,1)) | $less(X0,0))), inference(cnf_transformation, [status(thm)], [f1])).
tff(p21, plain, (! [X0:$int] : ($less(X0,0) | ($product(2,power(2,X0)) = c | f(c) != $sum(X0,1)))), inference(constrained_superposition, [status(thm)], [c1, c2])).
tff(p22, plain, ($less($sum(f(c),-1),0) | $product(2,power(2,$sum(f(c),-1))) = c), inference(gaussian_variable_elimination, [status(thm)], [p21, theory(arithmetic)])).
tff(ssp2, plain, (spl4 | spl5), inference(avatar_split_clause, [status(thm)], [p22, sdef4, sdef5])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp2, sct0, sct1, sct2, sct3])).
% SZS output end Proof for input
