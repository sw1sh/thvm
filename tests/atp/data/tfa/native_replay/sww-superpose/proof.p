% SZS output start Proof for input
tff(proof_witness_0,type,sk0:$int>$int).
tff(proof_witness_1,type,sk1:$int).
tff(p2929, plain, (~ ($less($sum(sk0(sk1),-1),0)) | (0 = sk0(sk1) | $less(sk0(sk1),0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p2930, plain, (0 = sk0(sk1) | ($less(sk0(sk1),0) | ~ ($less($sum(sk0(sk1),-1),0)))), inference(resolution, [status(thm)], [p2929])).
tff(p2931, plain, ($less(sk0(sk1),0) | (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0)))), inference(resolution, [status(thm)], [p2930])).
tff(f16, conjecture, (! [X:$int] : (is_power_of_21(X) => ($less(1,X) => $product(2,div1(X,2)) = X))), file('input', is_power_of_2_1)).
tff(f16_neg, negated_conjecture, ~ ((! [X:$int] : (is_power_of_21(X) => ($less(1,X) => $product(2,div1(X,2)) = X)))), inference(negated_conjecture, [status(cth)], [f16])).
tff(f16_sk, plain, (is_power_of_21(sk1) & ($less(1,sk1) & $product(2,div1(sk1,2)) != sk1)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1]), bind(X,sk1)], [f16_neg])).
tff(c20, plain, is_power_of_21(sk1), inference(cnf_transformation, [status(esa)], [f16_sk])).
tff(f15, axiom, (! [X:$int] : (is_power_of_21(X) <=> (? [K:$int] : (~ ($less(K,0)) & X = power1(2,K))))), file('input', is_power_of_2_def)).
tff(f15_nnf, plain, (! [X:$int] : ((~ (is_power_of_21(X)) | (? [K:$int] : (~ ($less(K,0)) & X = power1(2,K)))) & (is_power_of_21(X) | (! [K:$int] : ($less(K,0) | X != power1(2,K)))))), inference(nnf_transformation, [status(thm)], [f15])).
tff(f15_sk, plain, (! [X:$int,X2:$int] : ((~ (is_power_of_21(X)) | (~ ($less(sk0(X),0)) & X = power1(2,sk0(X)))) & (is_power_of_21(X) | ($less(X2,0) | X != power1(2,X2))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0]), bind(K,sk0(X))], [f15_nnf])).
tff(c17, plain, (! [X0:$int] : (~ (is_power_of_21(X0)) | ~ ($less(sk0(X0),0)))), inference(cnf_transformation, [status(esa)], [f15_sk])).
tff(p116, plain, ~ ($less(sk0(sk1),0)), inference(resolution, [status(thm)], [c20, c17])).
tff(p2932, plain, (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0))), inference(resolution, [status(thm)], [p2931, p116])).
tff(sct3, plain, (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0))), inference(avatar_contradiction_clause, [status(thm)], [p2932])).
tff(p2936, plain, (1 != sk1 | ~ ($less(1,sk1))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p2937, plain, (~ ($less(1,sk1)) | 1 != sk1), inference(resolution, [status(thm)], [p2936])).
tff(c21, plain, $less(1,sk1), inference(cnf_transformation, [status(esa)], [f16_sk])).
tff(p2938, plain, 1 != sk1, inference(resolution, [status(thm)], [p2937, c21])).
tff(sct4, plain, 1 != sk1, inference(avatar_contradiction_clause, [status(thm)], [p2938])).
tff(p2941, plain, ($product(power1(2,$sum(sk0(sk1),-1)),2) != sk1 | ($less(sk1,$product(2,div1(sk1,2))) | ($less($sum($product(2,div1(sk1,2)),1),sk1) | $product(2,div1(sk1,2)) = sk1))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p2942, plain, ($less(sk1,$product(2,div1(sk1,2))) | ($less($sum($product(2,div1(sk1,2)),1),sk1) | ($product(2,div1(sk1,2)) = sk1 | $product(power1(2,$sum(sk0(sk1),-1)),2) != sk1))), inference(resolution, [status(thm)], [p2941])).
tff(f14, axiom, (! [X:$int] : (~ ($less(X,0)) => (~ ($less(X,$product(2,div1(X,2)))) & ~ ($less($sum($product(2,div1(X,2)),1),X))))), inference(theory_normalization, [status(thm)], [file('input', div_mod_2)])).
tff(c15, plain, (! [X0:$int] : ($less(X0,0) | ~ ($less(X0,$product(2,div1(X0,2)))))), inference(cnf_transformation, [status(thm)], [f14])).
tff(p124, plain, (~ ($less(1,sk1)) | ~ ($less(sk1,0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p125, plain, ~ ($less(sk1,0)), inference(resolution, [status(thm)], [p124, c21])).
tff(p126, plain, ~ ($less(sk1,$product(2,div1(sk1,2)))), inference(resolution, [status(thm)], [c15, p125])).
tff(p2943, plain, ($less($sum($product(2,div1(sk1,2)),1),sk1) | ($product(2,div1(sk1,2)) = sk1 | $product(power1(2,$sum(sk0(sk1),-1)),2) != sk1)), inference(resolution, [status(thm)], [p2942, p126])).
tff(c16, plain, (! [X0:$int] : ($less(X0,0) | ~ ($less($sum($product(2,div1(X0,2)),1),X0)))), inference(cnf_transformation, [status(thm)], [f14])).
tff(p121, plain, (~ ($less(1,sk1)) | ~ ($less(sk1,0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p122, plain, ~ ($less(sk1,0)), inference(resolution, [status(thm)], [p121, c21])).
tff(p123, plain, ~ ($less($sum($product(2,div1(sk1,2)),1),sk1)), inference(resolution, [status(thm)], [c16, p122])).
tff(p2944, plain, ($product(2,div1(sk1,2)) = sk1 | $product(power1(2,$sum(sk0(sk1),-1)),2) != sk1), inference(resolution, [status(thm)], [p2943, p123])).
tff(c22, plain, $product(2,div1(sk1,2)) != sk1, inference(cnf_transformation, [status(esa)], [f16_sk])).
tff(p2945, plain, $product(power1(2,$sum(sk0(sk1),-1)),2) != sk1, inference(resolution, [status(thm)], [p2944, c22])).
tff(sct5, plain, $product(power1(2,$sum(sk0(sk1),-1)),2) != sk1, inference(avatar_contradiction_clause, [status(thm)], [p2945])).
tff(f7, axiom, (! [X:$int] : power1(X,0) = 1), file('input', power_0)).
tff(c8, plain, (! [X0:$int] : power1(X0,0) = 1), inference(cnf_transformation, [status(thm)], [f7])).
tff(c18, plain, (! [X0:$int] : (~ (is_power_of_21(X0)) | X0 = power1(2,sk0(X0)))), inference(cnf_transformation, [status(esa)], [f15_sk])).
tff(p117, plain, sk1 = power1(2,sk0(sk1)), inference(resolution, [status(thm)], [c20, c18])).
tff(p2765, plain, (1 = sk1 | 0 != sk0(sk1)), inference(constrained_superposition, [status(thm)], [c8, p117])).
tff(ssp3, plain, (1 = sk1 | 0 != sk0(sk1)), inference(avatar_split_clause, [status(thm)], [p2765])).
tff(f10, axiom, (! [X:$int] : power1(X,1) = X), file('input', power_1)).
tff(c11, plain, (! [X0:$int] : power1(X0,1) = X0), inference(cnf_transformation, [status(thm)], [f10])).
tff(f11, axiom, (! [X:$int,N:$int,M:$int] : (~ ($less(N,0)) => (~ ($less(M,0)) => power1(X,$sum(N,M)) = $product(power1(X,N),power1(X,M))))), file('input', power_sum)).
tff(c12, plain, (! [X1:$int,X2:$int,X0:$int] : ($less(X1,0) | ($less(X2,0) | power1(X0,$sum(X1,X2)) = $product(power1(X0,X1),power1(X0,X2))))), inference(cnf_transformation, [status(thm)], [f11])).
tff(p64, plain, (! [X0:$int,X1:$int] : ($less(X0,0) | ($less(1,0) | power1(X1,$sum(X0,1)) = $product(power1(X1,X0),X1)))), inference(superposition, [status(thm)], [c11, c12])).
tff(p65, plain, (! [X0:$int,X1:$int] : ($less(X0,0) | power1(X1,$sum(X0,1)) = $product(power1(X1,X0),X1))), inference(evaluation, [status(thm)], [p64, theory(arithmetic)])).
tff(p2792, plain, (! [X0:$int] : ($less(X0,0) | ($product(power1(2,X0),2) = sk1 | sk0(sk1) != $sum(X0,1)))), inference(constrained_superposition, [status(thm)], [p65, p117])).
tff(p2793, plain, ($less($sum(sk0(sk1),-1),0) | $product(power1(2,$sum(sk0(sk1),-1)),2) = sk1), inference(gaussian_variable_elimination, [status(thm)], [p2792, theory(arithmetic)])).
tff(ssp9, plain, ($less($sum(sk0(sk1),-1),0) | $product(power1(2,$sum(sk0(sk1),-1)),2) = sk1), inference(avatar_split_clause, [status(thm)], [p2793])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp3, ssp9, sct3, sct4, sct5])).
% SZS output end Proof for input
