% SZS output start Proof for input
tff(tv0, conjecture, ? [X: $real, Y: $real] : ($is_int(X) & (~ ($less(0.25, $sum($product(-1.5, X), Y))) & (~ ($less(30.5, $sum($product(4.0, X), Y))) & ~ ($less(-13.0, $sum(X, $product(-2.5, Y))))))), inference(theory_normalization, [status(thm)], [file('input', prove)])).
tff(tv1, negated_conjecture, ~ (? [X: $real, Y: $real] : ($is_int(X) & (~ ($less(0.25, $sum($product(-1.5, X), Y))) & (~ ($less(30.5, $sum($product(4.0, X), Y))) & ~ ($less(-13.0, $sum(X, $product(-2.5, Y)))))))), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, ~ (($is_int(5.0) & ~ ($less(0.25, $sum($product(-1.5, 5.0), 7.2))) & ~ ($less(30.5, $sum($product(4.0, 5.0), 7.2))) & ~ ($less(-13.0, $sum(5.0, $product(-2.5, 7.2)))))), inference(instantiation, [status(thm), bind(X, 5.0), bind(Y, 7.2)], [tv1])).
tff(tv3, plain, $false, inference(evaluation, [status(thm)], [tv2])).
% SZS output end Proof for input
