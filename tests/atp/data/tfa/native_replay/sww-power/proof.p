% SZS output start Proof for input
tff(proof_witness_0,type,sk0:$int>$int).
tff(proof_witness_1,type,sk1:$int).
tff(p107, plain, (1 != sk1 | ~ ($less(1,sk1))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p108, plain, (~ ($less(1,sk1)) | 1 != sk1), inference(resolution, [status(thm)], [p107])).
tff(f4, conjecture, (! [X0:$int] : (is_power_of_21(X0) => ($less(1,X0) => $product(2,div1(X0,2)) = X0))), file('input', goal)).
tff(f4_neg, negated_conjecture, ~ ((! [X0:$int] : (is_power_of_21(X0) => ($less(1,X0) => $product(2,div1(X0,2)) = X0)))), inference(negated_conjecture, [status(cth)], [f4])).
tff(f4_sk, plain, (is_power_of_21(sk1) & ($less(1,sk1) & $product(2,div1(sk1,2)) != sk1)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1]), bind(X0,sk1)], [f4_neg])).
tff(c8, plain, $less(1,sk1), inference(cnf_transformation, [status(esa)], [f4_sk])).
tff(p109, plain, 1 != sk1, inference(resolution, [status(thm)], [p108, c8])).
tff(sct2, plain, 1 != sk1, inference(avatar_contradiction_clause, [status(thm)], [p109])).
tff(p112, plain, (0 = sk0(sk1) | (~ ($less($sum(sk0(sk1),-1),0)) | $less(sk0(sk1),0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p113, plain, (~ ($less($sum(sk0(sk1),-1),0)) | ($less(sk0(sk1),0) | 0 = sk0(sk1))), inference(resolution, [status(thm)], [p112])).
tff(p114, plain, ($less(sk0(sk1),0) | (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0)))), inference(resolution, [status(thm)], [p113])).
tff(c7, plain, is_power_of_21(sk1), inference(cnf_transformation, [status(esa)], [f4_sk])).
tff(f3, axiom, (! [X0:$int] : ((? [X1:$int] : (X0 = power1(2,X1) & ~ ($less(X1,0)))) <=> is_power_of_21(X0))), file('input', definition)).
tff(f3_nnf, plain, (! [X0:$int] : (((! [X1:$int] : (X0 != power1(2,X1) | $less(X1,0))) | is_power_of_21(X0)) & ((? [X1:$int] : (X0 = power1(2,X1) & ~ ($less(X1,0)))) | ~ (is_power_of_21(X0))))), inference(nnf_transformation, [status(thm)], [f3])).
tff(f3_sk, plain, (! [X0:$int,X1:$int] : (((X0 != power1(2,X1) | $less(X1,0)) | is_power_of_21(X0)) & ((X0 = power1(2,sk0(X0)) & ~ ($less(sk0(X0),0))) | ~ (is_power_of_21(X0))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0]), bind(X1,sk0(X0))], [f3_nnf])).
tff(c6, plain, (! [X0:$int] : (~ (is_power_of_21(X0)) | ~ ($less(sk0(X0),0)))), inference(cnf_transformation, [status(esa)], [f3_sk])).
tff(p22, plain, ~ ($less(sk0(sk1),0)), inference(resolution, [status(thm)], [c7, c6])).
tff(p115, plain, (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0))), inference(resolution, [status(thm)], [p114, p22])).
tff(sct3, plain, (0 = sk0(sk1) | ~ ($less($sum(sk0(sk1),-1),0))), inference(avatar_contradiction_clause, [status(thm)], [p115])).
tff(p141, plain, ($product(2,power1(2,$sum(sk0(sk1),-1))) != sk1 | ($less($sum($product(2,div1(sk1,2)),1),sk1) | ($less(sk1,$product(2,div1(sk1,2))) | $product(2,div1(sk1,2)) = sk1))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p142, plain, ($less($sum($product(2,div1(sk1,2)),1),sk1) | ($less(sk1,$product(2,div1(sk1,2))) | ($product(2,div1(sk1,2)) = sk1 | $product(2,power1(2,$sum(sk0(sk1),-1))) != sk1))), inference(resolution, [status(thm)], [p141])).
tff(f2, axiom, (! [X0:$int] : (~ ($less(X0,0)) => (~ ($less($sum($product(2,div1(X0,2)),1),X0)) & ~ ($less(X0,$product(2,div1(X0,2))))))), inference(theory_normalization, [status(thm)], [file('input', quotient)])).
tff(c2, plain, (! [X0:$int] : ($less(X0,0) | ~ ($less($sum($product(2,div1(X0,2)),1),X0)))), inference(cnf_transformation, [status(thm)], [f2])).
tff(p29, plain, (~ ($less(1,sk1)) | ~ ($less(sk1,0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p30, plain, ~ ($less(sk1,0)), inference(resolution, [status(thm)], [p29, c8])).
tff(p31, plain, ~ ($less($sum($product(2,div1(sk1,2)),1),sk1)), inference(resolution, [status(thm)], [c2, p30])).
tff(p143, plain, ($less(sk1,$product(2,div1(sk1,2))) | ($product(2,div1(sk1,2)) = sk1 | $product(2,power1(2,$sum(sk0(sk1),-1))) != sk1)), inference(resolution, [status(thm)], [p142, p31])).
tff(c3, plain, (! [X0:$int] : ($less(X0,0) | ~ ($less(X0,$product(2,div1(X0,2)))))), inference(cnf_transformation, [status(thm)], [f2])).
tff(p26, plain, (~ ($less(1,sk1)) | ~ ($less(sk1,0))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(p27, plain, ~ ($less(sk1,0)), inference(resolution, [status(thm)], [p26, c8])).
tff(p28, plain, ~ ($less(sk1,$product(2,div1(sk1,2)))), inference(resolution, [status(thm)], [c3, p27])).
tff(p144, plain, ($product(2,div1(sk1,2)) = sk1 | $product(2,power1(2,$sum(sk0(sk1),-1))) != sk1), inference(resolution, [status(thm)], [p143, p28])).
tff(c9, plain, $product(2,div1(sk1,2)) != sk1, inference(cnf_transformation, [status(esa)], [f4_sk])).
tff(p145, plain, $product(2,power1(2,$sum(sk0(sk1),-1))) != sk1, inference(resolution, [status(thm)], [p144, c9])).
tff(sct4, plain, $product(2,power1(2,$sum(sk0(sk1),-1))) != sk1, inference(avatar_contradiction_clause, [status(thm)], [p145])).
tff(f0, axiom, (! [X0:$int] : power1(X0,0) = 1), file('input', zero)).
tff(c0, plain, (! [X0:$int] : power1(X0,0) = 1), inference(cnf_transformation, [status(thm)], [f0])).
tff(c5, plain, (! [X0:$int] : (~ (is_power_of_21(X0)) | X0 = power1(2,sk0(X0)))), inference(cnf_transformation, [status(esa)], [f3_sk])).
tff(p21, plain, sk1 = power1(2,sk0(sk1)), inference(resolution, [status(thm)], [c7, c5])).
tff(p75, plain, (1 = sk1 | 0 != sk0(sk1)), inference(constrained_superposition, [status(thm)], [c0, p21])).
tff(ssp0, plain, (1 = sk1 | 0 != sk0(sk1)), inference(avatar_split_clause, [status(thm)], [p75])).
tff(f1, axiom, (! [X1:$int,X0:$int] : (~ ($less(X1,0)) => power1(X0,$sum(X1,1)) = $product(X0,power1(X0,X1)))), file('input', successor)).
tff(c1, plain, (! [X0:$int,X1:$int] : ($less(X0,0) | power1(X1,$sum(X0,1)) = $product(X1,power1(X1,X0)))), inference(cnf_transformation, [status(thm)], [f1])).
tff(p78, plain, (! [X0:$int] : ($less(X0,0) | ($product(2,power1(2,X0)) = sk1 | sk0(sk1) != $sum(X0,1)))), inference(constrained_superposition, [status(thm)], [c1, p21])).
tff(p79, plain, ($less($sum(sk0(sk1),-1),0) | $product(2,power1(2,$sum(sk0(sk1),-1))) = sk1), inference(gaussian_variable_elimination, [status(thm)], [p78, theory(arithmetic)])).
tff(ssp1, plain, ($less($sum(sk0(sk1),-1),0) | $product(2,power1(2,$sum(sk0(sk1),-1))) = sk1), inference(avatar_split_clause, [status(thm)], [p79])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, sct2, sct3, sct4])).
% SZS output end Proof for input
