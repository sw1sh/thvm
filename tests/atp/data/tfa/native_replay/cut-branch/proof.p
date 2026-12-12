% SZS output start Proof for input
tff(tv0, conjecture, r, file('input', goal)).
tff(tv1, negated_conjecture, ~ (r), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, ~ r, inference(skolemize, [status(thm)], [tv1])).
tff(tv3, plain, ($less(k, $product(2, power(2, $sum(f(k), -1)))) | $product(2, power(2, $sum(f(k), -1))) = k | $less($product(2, power(2, $sum(f(k), -1))), k)), introduced(tautology, [trichotomy])).
tff(tv4, plain, (power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) = k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k)) | ~ $less($product(2, power(2, $sum(f(k), -1))), k)), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:1, h3:1, c1:1], -1)])])).
tff(tv5, plain, ($less(k, $product(2, power(2, $sum(f(k), -1)))) | $product(2, power(2, $sum(f(k), -1))) = k | power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) = k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k))), inference(resolution, [status(thm)], [tv3, tv4])).
tff(tv6, plain, ($less(k, $product(2, power(2, $sum(f(k), -1)))) | $product(2, power(2, $sum(f(k), -1))) = k | power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k))), inference(factoring, [status(thm)], [tv5])).
tff(tv7, plain, (power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) = k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k)) | ~ $less(k, $product(2, power(2, $sum(f(k), -1))))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:-1, h3:-1, c1:1], -1)])])).
tff(tv8, plain, ($product(2, power(2, $sum(f(k), -1))) = k | power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k)) | power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) = k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k))), inference(resolution, [status(thm)], [tv6, tv7])).
tff(tv9, plain, ($product(2, power(2, $sum(f(k), -1))) = k | power(2, f(k)) != k | $product(2, power(2, $sum(f(k), -1))) != power(2, f(k))), inference(factoring, [status(thm)], [tv8])).
tff(tv10, axiom, ! [X: $int, Y: $int] : ($product(Y, power(Y, X)) = power(Y, $sum(X, 1)) | $less(X, 0)), file('input', recurrence)).
tff(tv11, plain, ! [X: $int, Y: $int] : ($product(Y, power(Y, X)) = power(Y, $sum(X, 1)) | $less(X, 0)), inference(clausify, [status(thm)], [tv10])).
tff(tv12, plain, ($product(2, power(2, $sum(f(k), -1))) = power(2, $sum($sum(f(k), -1), 1)) | $less($sum(f(k), -1), 0)), inference(instantiation, [status(thm), bind(X, $sum(f(k), -1)), bind(Y, 2)], [tv11])).
tff(tv13, plain, ($product(2, power(2, $sum(f(k), -1))) = power(2, f(k)) | $less(f(k), 1)), inference(theory_normalization, [status(thm)], [tv12])).
tff(tv14, plain, ($product(2, power(2, $sum(f(k), -1))) = k | power(2, f(k)) != k | $less(f(k), 1)), inference(resolution, [status(thm)], [tv9, tv13])).
tff(tv15, axiom, (power(2, f(k)) = k | r), file('input', instance)).
tff(tv16, plain, (power(2, f(k)) = k | r), inference(clausify, [status(thm)], [tv15])).
tff(tv17, plain, ($product(2, power(2, $sum(f(k), -1))) = k | $less(f(k), 1) | r), inference(resolution, [status(thm)], [tv14, tv16])).
tff(tv18, axiom, ~ ($less(f(k), 1)), inference(theory_normalization, [status(thm)], [file('input', bound)])).
tff(tv19, plain, ~ $less(f(k), 1), inference(clausify, [status(thm)], [tv18])).
tff(tv20, plain, ($product(2, power(2, $sum(f(k), -1))) = k | r), inference(resolution, [status(thm)], [tv17, tv19])).
tff(tv21, axiom, $product(2, power(2, $sum(f(k), -1))) != k, file('input', negative)).
tff(tv22, plain, $product(2, power(2, $sum(f(k), -1))) != k, inference(clausify, [status(thm)], [tv21])).
tff(tv23, plain, r, inference(resolution, [status(thm)], [tv20, tv22])).
tff(tv24, plain, $false, inference(resolution, [status(thm)], [tv23, tv2])).
% SZS output end Proof for input
