% SZS output start Proof for input
tff(tv0, conjecture, $product(2, d) = c, file('input', goal)).
tff(tv1, negated_conjecture, ~ ($product(2, d) = c), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, $product(2, d) != c, inference(skolemize, [status(thm)], [tv1])).
tff(tv3, plain, ($product(2, d) = c | $less(c, $product(2, d)) | $less($sum($product(2, d), 1), c) | c != $product(2, p) | ~ $less($product(2, d), c)), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h5:1], 1), rounding(r1, [h3:1, h4:1], 2), rounding(r2, [h4:-1, c1:1], 2), sum([r1:1, r2:1], -1)])])).
tff(tv4, plain, ($less(c, $product(2, d)) | $product(2, d) = c | $less($product(2, d), c)), introduced(tautology, [trichotomy])).
tff(tv5, plain, ($product(2, d) = c | $less(c, $product(2, d)) | $less($sum($product(2, d), 1), c) | c != $product(2, p) | $less(c, $product(2, d)) | $product(2, d) = c), inference(resolution, [status(thm)], [tv3, tv4])).
tff(tv6, plain, ($product(2, d) = c | $less(c, $product(2, d)) | $less($sum($product(2, d), 1), c) | c != $product(2, p)), inference(factoring, [status(thm)], [tv5])).
tff(tv7, axiom, c = $product(2, p), file('input', even)).
tff(tv8, plain, c = $product(2, p), inference(clausify, [status(thm)], [tv7])).
tff(tv9, plain, ($product(2, d) = c | $less(c, $product(2, d)) | $less($sum($product(2, d), 1), c)), inference(resolution, [status(thm)], [tv6, tv8])).
tff(tv10, axiom, ~ ($less($sum($product(2, d), 1), c)), inference(theory_normalization, [status(thm)], [file('input', lower)])).
tff(tv11, plain, ~ $less($sum($product(2, d), 1), c), inference(clausify, [status(thm)], [tv10])).
tff(tv12, plain, ($product(2, d) = c | $less(c, $product(2, d))), inference(resolution, [status(thm)], [tv9, tv11])).
tff(tv13, axiom, ~ ($less(c, $product(2, d))), file('input', upper)).
tff(tv14, plain, ~ $less(c, $product(2, d)), inference(clausify, [status(thm)], [tv13])).
tff(tv15, plain, $product(2, d) = c, inference(resolution, [status(thm)], [tv12, tv14])).
tff(tv16, plain, $false, inference(resolution, [status(thm)], [tv15, tv2])).
% SZS output end Proof for input
