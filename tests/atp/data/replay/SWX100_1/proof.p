% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_witness_26,type,sk26:$int).
tff(proof_witness_27,type,sk27:$int).
tff(p146, plain, (~ ($less($sum(1,sk26),$product(sk27,sk27))) | $less(sk26,$product(sk27,sk27))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(f27, axiom, (! [X:$int,Y:$int] : $sum(X,Y) = $sum(Y,X)), introduced(theory_axiom, [])).
tff(c89, plain, (! [X0:$int,X1:$int] : $sum(X0,X1) = $sum(X1,X0)), inference(cnf_transformation, [status(thm)], [f27])).
tff(f22, conjecture, (! [N_i:$int] : ((~ ($less(N_i,0)) & (? [I_i:$int] : sqrt(f__integer__(I_i),f__integer__(N_i)))) => (? [I_i:$int] : sqrt(f__integer__(I_i),f__integer__($sum(N_i,1)))))), file('input', formula_7_inductive_step)).
tff(f22_neg, negated_conjecture, ~ ((! [N_i:$int] : ((~ ($less(N_i,0)) & (? [I_i:$int] : sqrt(f__integer__(I_i),f__integer__(N_i)))) => (? [I_i:$int] : sqrt(f__integer__(I_i),f__integer__($sum(N_i,1))))))), inference(negated_conjecture, [status(cth)], [f22])).
tff(f22_nnf, plain, (? [N_i:$int] : ((~ ($less(N_i,0)) & (? [I_i:$int] : sqrt(f__integer__(I_i),f__integer__(N_i)))) & (! [I_i:$int] : ~ (sqrt(f__integer__(I_i),f__integer__($sum(N_i,1))))))), inference(nnf_transformation, [status(thm)], [f22_neg])).
tff(f22_sk, plain, (! [X2:$int] : ((~ ($less(sk26,0)) & sqrt(f__integer__(sk27),f__integer__(sk26))) & ~ (sqrt(f__integer__(X2),f__integer__($sum(sk26,1)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk26,sk27]), bind(N_i,sk26), bind(I_i,sk27)], [f22_nnf])).
tff(c84, plain, (! [X2:$int] : ~ (sqrt(f__integer__(X2),f__integer__($sum(sk26,1))))), inference(cnf_transformation, [status(esa)], [f22_sk])).
tff(p72, plain, (! [X0:$int] : ~ (sqrt(f__integer__(X0),f__integer__($sum(1,sk26))))), inference(demodulation, [status(thm)], [c89, c84])).
tff(c83, plain, sqrt(f__integer__(sk27),f__integer__(sk26)), inference(cnf_transformation, [status(esa)], [f22_sk])).
tff(f20, axiom, (! [I_i:$int,N_i:$int] : (sqrt(f__integer__(I_i),f__integer__(N_i)) <=> (~ ($less(I_i,0)) & (~ ($less(N_i,$product(I_i,I_i))) & $less(N_i,$sum($product(2,I_i),$sum($product(I_i,I_i),1))))))), inference(theory_normalization, [status(thm)], [file('input', formula_5_unnamed_formula)])).
tff(c77, plain, (! [X0:$int,X1:$int] : (~ (sqrt(f__integer__(X0),f__integer__(X1))) | ~ ($less(X0,0)))), inference(cnf_transformation, [status(thm)], [f20])).
tff(p71, plain, ~ ($less(sk27,0)), inference(resolution, [status(thm)], [c83, c77])).
tff(f21, axiom, (! [I_i:$int,N_i:$int] : ((sqrt(f__integer__(I_i),f__integer__(N_i)) & ~ ($less(N_i,$sum($product(2,I_i),$product(I_i,I_i))))) => sqrt(f__integer__($sum(I_i,1)),f__integer__($sum(N_i,1))))), inference(theory_normalization, [status(thm)], [file('input', formula_6_unnamed_formula)])).
tff(c81, plain, (! [X0:$int,X1:$int] : (~ (sqrt(f__integer__(X0),f__integer__(X1))) | ($less(X1,$sum($product(2,X0),$product(X0,X0))) | sqrt(f__integer__($sum(X0,1)),f__integer__($sum(X1,1)))))), inference(cnf_transformation, [status(thm)], [f21])).
tff(p69_f0, plain, ($less(sk26,$sum($product(2,sk27),$product(sk27,sk27))) | sqrt(f__integer__($sum(sk27,1)),f__integer__($sum(sk26,1)))), inference(resolution, [status(thm)], [c83, c81])).
tff(p69, plain, ($less(sk26,$sum($product(2,sk27),$product(sk27,sk27))) | sqrt(f__integer__($sum(1,sk27)),f__integer__($sum(1,sk26)))), inference(demodulation, [status(thm)], [p69_f0, c89])).
tff(p76, plain, $less(sk26,$sum($product(2,sk27),$product(sk27,sk27))), inference(resolution, [status(thm)], [p72, p69])).
tff(f33, axiom, (! [X:$int,Y:$int,Z:$int] : ($less(X,Y) => $less($sum(X,Z),$sum(Y,Z)))), introduced(theory_axiom, [])).
tff(c95, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(X0,X1)) | $less($sum(X0,X2),$sum(X1,X2)))), inference(cnf_transformation, [status(thm)], [f33])).
tff(f28, axiom, (! [X:$int,Y:$int,Z:$int] : $sum($sum(X,Y),Z) = $sum(X,$sum(Y,Z))), introduced(theory_axiom, [])).
tff(c90, plain, (! [X0:$int,X1:$int,X2:$int] : $sum($sum(X0,X1),X2) = $sum(X0,$sum(X1,X2))), inference(cnf_transformation, [status(thm)], [f28])).
tff(p77_f0, plain, (! [X0:$int] : $less($sum(sk26,X0),$sum($sum($product(2,sk27),$product(sk27,sk27)),X0))), inference(resolution, [status(thm)], [p76, c95])).
tff(p77, plain, (! [X0:$int] : $less($sum(sk26,X0),$sum($product(2,sk27),$sum($product(sk27,sk27),X0)))), inference(demodulation, [status(thm)], [p77_f0, c90])).
tff(p88, plain, (! [X0:$int] : $less($sum(sk26,X0),$sum($product(2,sk27),$sum(X0,$product(sk27,sk27))))), inference(superposition, [status(thm)], [p77, c89])).
tff(c80, plain, (! [X0:$int,X1:$int] : (sqrt(f__integer__(X0),f__integer__(X1)) | ($less(X0,0) | ($less(X1,$product(X0,X0)) | ~ ($less(X1,$sum($product(2,X0),$sum($product(X0,X0),1)))))))), inference(cnf_transformation, [status(thm)], [f20])).
tff(p32, plain, (! [X0:$int,X1:$int] : (sqrt(f__integer__(X0),f__integer__(X1)) | ($less(X0,0) | ($less(X1,$product(X0,X0)) | ~ ($less(X1,$sum($product(2,X0),$sum(1,$product(X0,X0))))))))), inference(demodulation, [status(thm)], [c89, c80])).
tff(p135_f0, plain, ($less(sk27,0) | ($less($sum(sk26,1),$product(sk27,sk27)) | sqrt(f__integer__(sk27),f__integer__($sum(sk26,1))))), inference(resolution, [status(thm)], [p88, p32])).
tff(p135, plain, ($less(sk27,0) | ($less($sum(1,sk26),$product(sk27,sk27)) | sqrt(f__integer__(sk27),f__integer__($sum(1,sk26))))), inference(demodulation, [status(thm)], [p135_f0, c89])).
tff(p136, plain, ($less($sum(1,sk26),$product(sk27,sk27)) | sqrt(f__integer__(sk27),f__integer__($sum(1,sk26)))), inference(resolution, [status(thm)], [p71, p135])).
tff(p137, plain, $less($sum(1,sk26),$product(sk27,sk27)), inference(resolution, [status(thm)], [p72, p136])).
tff(p147, plain, $less(sk26,$product(sk27,sk27)), inference(resolution, [status(thm)], [p146, p137])).
tff(c78, plain, (! [X0:$int,X1:$int] : (~ (sqrt(f__integer__(X0),f__integer__(X1))) | ~ ($less(X1,$product(X0,X0))))), inference(cnf_transformation, [status(thm)], [f20])).
tff(p70, plain, ~ ($less(sk26,$product(sk27,sk27))), inference(resolution, [status(thm)], [c83, c78])).
tff(p148, plain, $false, inference(resolution, [status(thm)], [p147, p70])).
% SZS output end Proof for input
% SZS output end Proof for input
