% SZS output start Proof for input
tff(proof_witness_0,type,sk0:$int).
tff(f25, axiom, (! [X:$int,Y:$int,Z:$int] : $product(X,$sum(Y,Z)) = $sum($product(X,Y),$product(X,Z))), introduced(theory_axiom, [])).
tff(c27, plain, (! [X0:$int,X1:$int,X2:$int] : $product(X0,$sum(X1,X2)) = $sum($product(X0,X1),$product(X0,X2))), inference(cnf_transformation, [status(thm)], [f25])).
tff(f12, axiom, (! [X:$int,Y:$int] : $sum(X,Y) = $sum(Y,X)), introduced(theory_axiom, [])).
tff(c14, plain, (! [X0:$int,X1:$int] : $sum(X0,X1) = $sum(X1,X0)), inference(cnf_transformation, [status(thm)], [f12])).
tff(f0, axiom, (! [X:$int] : f0(X) = $sum($product(10,X),8)), inference(theory_normalization, [status(thm)], [file('input', formula_1)])).
tff(c0, plain, (! [X0:$int] : f0(X0) = $sum($product(10,X0),8)), inference(cnf_transformation, [status(thm)], [f0])).
tff(p89, plain, (! [X0:$int] : f0(X0) = $sum(8,$product(10,X0))), inference(demodulation, [status(thm)], [c14, c0])).
tff(f3, axiom, (! [X:$int,Y:$int] : ((~ ($less(0,X)) => u0(X,Y) = Y) & (~ (~ ($less(0,X))) => u0(X,Y) = f0(u0($sum(X,-1),Y))))), file('input', formula_4)).
tff(c3, plain, (! [X0:$int,X1:$int] : ($less(0,X0) | u0(X0,X1) = X1)), inference(cnf_transformation, [status(thm)], [f3])).
tff(c4, plain, (! [X0:$int,X1:$int] : (~ ($less(0,X0)) | u0(X0,X1) = f0(u0($sum(X0,-1),X1)))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p80_f0, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(X0,-1)) | (~ ($less(0,X0)) | u0(X0,X1) = f0(X1)))), inference(superposition, [status(thm)], [c3, c4])).
tff(p80, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(X0,-1)) | (~ ($less(0,X0)) | u0(X0,X1) = $sum($product(10,X1),8)))), inference(demodulation, [status(thm)], [p80_f0, c0])).
tff(p351, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(X0,-1)) | (~ ($less(0,X0)) | u0(X0,X1) = $sum(8,$product(10,X1))))), inference(demodulation, [status(thm)], [c14, p80])).
tff(p352_f0, plain, (! [X0:$int,X1:$int] : ($less(0,$sum($sum(X0,-1),-1)) | (~ ($less(0,$sum(X0,-1))) | (~ ($less(0,X0)) | u0(X0,X1) = f0($sum(8,$product(10,X1))))))), inference(superposition, [status(thm)], [p351, c4])).
tff(p352, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(-1,$sum(X0,-1))) | (~ ($less(0,$sum(X0,-1))) | (~ ($less(0,X0)) | u0(X0,X1) = f0($sum(8,$product(10,X1))))))), inference(demodulation, [status(thm)], [p352_f0, c14])).
tff(p2943, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(-1,$sum(X0,-1))) | (~ ($less(0,$sum(X0,-1))) | (~ ($less(0,X0)) | u0(X0,X1) = $sum(8,$product(10,$sum(8,$product(10,X1)))))))), inference(demodulation, [status(thm)], [p89, p352])).
tff(p2944, plain, (! [X0:$int,X1:$int] : ($less(0,$sum(-1,$sum(X0,-1))) | (~ ($less(0,$sum(X0,-1))) | (~ ($less(0,X0)) | u0(X0,X1) = $sum(8,$sum($product(10,8),$product(10,$product(10,X1)))))))), inference(demodulation, [status(thm)], [c27, p2943])).
tff(f15, axiom, (! [X:$int] : $sum(X,$uminus(X)) = 0), introduced(theory_axiom, [])).
tff(c17, plain, (! [X0:$int] : $sum(X0,$uminus(X0)) = 0), inference(cnf_transformation, [status(thm)], [f15])).
tff(f2, axiom, (! [X:$int] : h0(X) = X), file('input', formula_3)).
tff(c2, plain, (! [X0:$int] : h0(X0) = X0), inference(cnf_transformation, [status(thm)], [f2])).
tff(f1, axiom, g0 = 2, file('input', formula_2)).
tff(f1_nnf, plain, g0 = 2, inference(nnf_transformation, [status(thm)], [f1])).
tff(c1, plain, g0 = 2, inference(cnf_transformation, [status(esa)], [f1_nnf])).
tff(f4, axiom, (! [X:$int] : v0(X) = u0(g0,h0(X))), file('input', formula_5)).
tff(c5, plain, (! [X0:$int] : v0(X0) = u0(g0,h0(X0))), inference(cnf_transformation, [status(thm)], [f4])).
tff(p81, plain, (! [X0:$int] : v0(X0) = u0(2,h0(X0))), inference(demodulation, [status(thm)], [c1, c5])).
tff(p82, plain, (! [X0:$int] : v0(X0) = u0(2,X0)), inference(demodulation, [status(thm)], [c2, p81])).
tff(f5, axiom, (! [X:$int] : $sum(small(X),1) = v0(X)), inference(theory_normalization, [status(thm)], [file('input', formula_6)])).
tff(c6, plain, (! [X0:$int] : $sum(small(X0),1) = v0(X0)), inference(cnf_transformation, [status(thm)], [f5])).
tff(p83, plain, (! [X0:$int] : $sum(small(X0),1) = u0(2,X0)), inference(demodulation, [status(thm)], [p82, c6])).
tff(f13, axiom, (! [X:$int,Y:$int,Z:$int] : $sum($sum(X,Y),Z) = $sum(X,$sum(Y,Z))), introduced(theory_axiom, [])).
tff(c15, plain, (! [X0:$int,X1:$int,X2:$int] : $sum($sum(X0,X1),X2) = $sum(X0,$sum(X1,X2))), inference(cnf_transformation, [status(thm)], [f13])).
tff(p99, plain, (! [X0:$int,X1:$int] : $sum(u0(2,X0),X1) = $sum(small(X0),$sum(1,X1))), inference(superposition, [status(thm)], [p83, c15])).
tff(f39, axiom, $uminus(1) = -1, introduced(theory_axiom, [])).
tff(f39_nnf, plain, $uminus(1) = -1, inference(nnf_transformation, [status(thm)], [f39])).
tff(c41, plain, $uminus(1) = -1, inference(cnf_transformation, [status(esa)], [f39_nnf])).
tff(p439_f0, plain, (! [X0:$int] : $sum(u0(2,X0),$uminus(1)) = $sum(small(X0),0)), inference(superposition, [status(thm)], [c17, p99])).
tff(p439_f1, plain, (! [X0:$int] : $sum($uminus(1),u0(2,X0)) = $sum(small(X0),0)), inference(demodulation, [status(thm)], [p439_f0, c14])).
tff(p439, plain, (! [X0:$int] : $sum(-1,u0(2,X0)) = $sum(small(X0),0)), inference(demodulation, [status(thm)], [p439_f1, c41])).
tff(p440, plain, (! [X0:$int] : $sum(-1,u0(2,X0)) = small(X0)), inference(evaluation, [status(thm)], [p439, theory(arithmetic)])).
tff(f6, axiom, (! [X:$int] : fast(X) = $sum($product(100,X),87)), inference(theory_normalization, [status(thm)], [file('input', formula_7)])).
tff(c7, plain, (! [X0:$int] : fast(X0) = $sum($product(100,X0),87)), inference(cnf_transformation, [status(thm)], [f6])).
tff(f7, conjecture, ~ ((? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C)))), file('input', conjecture_1)).
tff(f7_neg, negated_conjecture, ~ (~ ((? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C))))), inference(negated_conjecture, [status(cth)], [f7])).
tff(f7_nnf, plain, (? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C))), inference(nnf_transformation, [status(thm)], [f7_neg])).
tff(f7_sk, plain, (~ ($less(sk0,0)) & small(sk0) != fast(sk0)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0]), bind(C,sk0)], [f7_nnf])).
tff(c9, plain, small(sk0) != fast(sk0), inference(cnf_transformation, [status(esa)], [f7_sk])).
tff(p84, plain, small(sk0) != $sum($product(100,sk0),87), inference(demodulation, [status(thm)], [c7, c9])).
tff(p91, plain, small(sk0) != $sum(87,$product(100,sk0)), inference(demodulation, [status(thm)], [c14, p84])).
tff(p4671, plain, $sum(-1,u0(2,sk0)) != $sum(87,$product(100,sk0)), inference(demodulation, [status(thm)], [p440, p91])).
tff(p4733, plain, ($less(0,$sum(-1,$sum(2,-1))) | (~ ($less(0,$sum(2,-1))) | (~ ($less(0,2)) | $sum(-1,$sum(8,$sum($product(10,8),$product(10,$product(10,sk0))))) != $sum(87,$product(100,sk0))))), inference(superposition, [status(thm)], [p2944, p4671])).
tff(p4734, plain, $false, inference(evaluation, [status(thm)], [p4733, theory(arithmetic)])).
% SZS output end Proof for input
