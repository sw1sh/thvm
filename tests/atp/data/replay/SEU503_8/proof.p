% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_witness_1,type,sk1:$i).
tff(f0, definition, (emptysetE <=> (! [Xx:$i] : ~ (in(Xx,emptyset)))), file('input', emptysetE)).
tff(f0_pd, plain, (emptysetE => (! [Xx:$i] : ~ (in(Xx,emptyset)))), inference(unused_predicate_definition_removal, [status(thm)], [f0])).
tff(c0, plain, (! [X0:$i] : (~ (emptysetE) | ~ (in(X0,emptyset)))), inference(cnf_transformation, [status(thm)], [f0])).
tff(f1, conjecture, (emptysetE => (! [Xx:$i] : ~ (in(Xx,emptyset)))), file('input', notinemptyset)).
tff(f1_neg, negated_conjecture, ~ ((emptysetE => (! [Xx:$i] : ~ (in(Xx,emptyset))))), inference(negated_conjecture, [status(cth)], [f1])).
tff(f1_sk, plain, (emptysetE & in(sk1,emptyset)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1]), bind(Xx,sk1)], [f1_neg])).
tff(c2, plain, emptysetE, inference(cnf_transformation, [status(esa)], [f1_sk])).
tff(p3, plain, (! [X0:$i] : ~ (in(X0,emptyset))), inference(resolution, [status(thm)], [c0, c2])).
tff(c3, plain, in(sk1,emptyset), inference(cnf_transformation, [status(esa)], [f1_sk])).
tff(p4, plain, $false, inference(resolution, [status(thm)], [p3, c3])).
% SZS output end Proof for input
% SZS output end Proof for input
