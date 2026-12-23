% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_witness_4,type,sk4:$i).
tff(proof_witness_5,type,sk5:$i).
tff(f1, definition, (setadjoinE <=> (! [Xx:$i,A:$i,Xy:$i] : (in(Xy,setadjoin(Xx,A)) => (~ (Xy = Xx) => ~ (~ (in(Xy,A))))))), file('input', setadjoinE)).
tff(f1_pd, plain, (setadjoinE => (! [Xx:$i,A:$i,Xy:$i] : (in(Xy,setadjoin(Xx,A)) => (Xy != Xx => ~ (~ (in(Xy,A))))))), inference(unused_predicate_definition_removal, [status(thm)], [f1])).
tff(c2, plain, (! [X2:$i,X0:$i,X1:$i] : (~ (setadjoinE) | (~ (in(X2,setadjoin(X0,X1))) | (X2 = X0 | in(X2,X1))))), inference(cnf_transformation, [status(thm)], [f1])).
tff(f2, conjecture, (emptysetE => (setadjoinE => (! [Xx:$i,Xy:$i] : (in(Xx,setadjoin(Xy,emptyset)) => Xx = Xy)))), file('input', uniqinunit)).
tff(f2_neg, negated_conjecture, ~ ((emptysetE => (setadjoinE => (! [Xx:$i,Xy:$i] : (in(Xx,setadjoin(Xy,emptyset)) => Xx = Xy))))), inference(negated_conjecture, [status(cth)], [f2])).
tff(f2_sk, plain, (emptysetE & (setadjoinE & (in(sk4,setadjoin(sk5,emptyset)) & sk4 != sk5))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk4,sk5]), bind(Xx,sk4), bind(Xy,sk5)], [f2_neg])).
tff(c7, plain, setadjoinE, inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(p7, plain, (! [X0:$i,X1:$i,X2:$i] : (~ (in(X0,setadjoin(X1,X2))) | (X0 = X1 | in(X0,X2)))), inference(resolution, [status(thm)], [c2, c7])).
tff(c8, plain, in(sk4,setadjoin(sk5,emptyset)), inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(p8, plain, (sk4 = sk5 | in(sk4,emptyset)), inference(resolution, [status(thm)], [p7, c8])).
tff(f0, definition, (emptysetE <=> (! [Xx:$i] : ~ (in(Xx,emptyset)))), file('input', emptysetE)).
tff(f0_pd, plain, (emptysetE => (! [Xx:$i] : ~ (in(Xx,emptyset)))), inference(unused_predicate_definition_removal, [status(thm)], [f0])).
tff(c0, plain, (! [X0:$i] : (~ (emptysetE) | ~ (in(X0,emptyset)))), inference(cnf_transformation, [status(thm)], [f0])).
tff(c6, plain, emptysetE, inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(p6, plain, (! [X0:$i] : ~ (in(X0,emptyset))), inference(resolution, [status(thm)], [c0, c6])).
tff(p9, plain, sk4 = sk5, inference(resolution, [status(thm)], [p8, p6])).
tff(c9, plain, sk4 != sk5, inference(cnf_transformation, [status(esa)], [f2_sk])).
tff(p11, plain, sk4 != sk4, inference(demodulation, [status(thm)], [p9, c9])).
tff(p12, plain, $false, inference(equality_resolution, [status(thm)], [p11])).
% SZS output end Proof for input
% SZS output end Proof for input
