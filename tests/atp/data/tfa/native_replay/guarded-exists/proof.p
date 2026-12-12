tff(proof_witness_0,type,sk0:$int).
tff(f15, conjecture, ~ ((? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C)))), file('input', conjecture_1)).
tff(f15_neg, negated_conjecture, ~ (~ ((? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C))))), inference(negated_conjecture, [status(cth)], [f15])).
tff(f15_nnf, plain, (? [C:$int] : (~ ($less(C,0)) & small(C) != fast(C))), inference(nnf_transformation, [status(thm)], [f15_neg])).
tff(f15_sk, plain, (~ ($less(sk0,0)) & small(sk0) != fast(sk0)), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0]), bind(C,sk0)], [f15_nnf])).
tff(c19, plain, small(sk0) != fast(sk0), inference(cnf_transformation, [status(esa)], [f15_sk])).
tff(rule, axiom, ! [X:$int] : small(X) = fast(X), file('input', agreement)).
tff(unit, plain, small(sk0) = fast(sk0), inference(instantiation, [status(thm), bind(X,sk0)], [rule])).
tff(close, plain, $false, inference(resolution, [status(thm)], [c19, unit])).
