% SZS output start Proof for input
tff(sk_X0_type, type, sk_X0: $int).
tff(sk_X1_type, type, sk_X1: $int).
tff(tv0, conjecture, ! [X0: $int] : ($less(X0, 0) | ! [X1: $int] : ($less(X1, 0) | (~ (primeQ(X0)) | (~ (divisible($product(X1, X1), X0)) | divisible(X1, X0))))), file('input', conjecture)).
tff(tv1, negated_conjecture, ~ (! [X0: $int] : ($less(X0, 0) | ! [X1: $int] : ($less(X1, 0) | (~ (primeQ(X0)) | (~ (divisible($product(X1, X1), X0)) | divisible(X1, X0)))))), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, (~ $less(sk_X0, 0) & (~ $less(sk_X1, 0) & (primeQ(sk_X0) & (divisible($product(sk_X1, sk_X1), sk_X0) & ~ divisible(sk_X1, sk_X0))))), inference(skolemize, [status(esa), new_symbols(skolem, [sk_X0, sk_X1]), bind(X0, sk_X0), bind(X1, sk_X1)], [tv1])).
tff(tv3, axiom, ! [X0: $int] : ($less(X0, 0) | ! [X1: $int] : ($less(X1, 0) | ! [X2: $int] : ($less(X2, 0) | (~ (primeQ(X0)) | (~ (mod($product(X1, X2), X0) = 0) | mod(X1, X0) = 0 | mod(X2, X0) = 0))))), file('input', euclidLemma)).
tff(tv4, plain, ! [X0: $int, X1: $int, X2: $int] : ($less(X0, 0) | $less(X1, 0) | $less(X2, 0) | ~ primeQ(X0) | mod($product(X1, X2), X0) != 0 | mod(X1, X0) = 0 | mod(X2, X0) = 0), inference(clausify, [status(thm)], [tv3])).
tff(tv5, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | mod($product(sk_X1, sk_X1), sk_X0) != 0 | mod(sk_X1, sk_X0) = 0 | mod(sk_X1, sk_X0) = 0), inference(instantiation, [status(thm), bind(X0, sk_X0), bind(X1, sk_X1), bind(X2, sk_X1)], [tv4])).
tff(tv6, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | mod($product(sk_X1, sk_X1), sk_X0) != 0 | mod(sk_X1, sk_X0) = 0), inference(clausify, [status(thm)], [tv5])).
tff(tv7, axiom, ! [X0: $int] : ($less(X0, 0) | ! [X1: $int] : ($less(X1, 0) | (divisible(X0, X1) <=> mod(X0, X1) = 0))), file('input', definition_divisible)).
tff(tv8, plain, ! [X0: $int, X1: $int] : ($less(X0, 0) | $less(X1, 0) | divisible(X0, X1) | mod(X0, X1) != 0), inference(clausify, [status(thm)], [tv7])).
tff(tv9, plain, ($less(sk_X1, 0) | $less(sk_X0, 0) | divisible(sk_X1, sk_X0) | mod(sk_X1, sk_X0) != 0), inference(instantiation, [status(thm), bind(X0, sk_X1), bind(X1, sk_X0)], [tv8])).
tff(tv10, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | mod($product(sk_X1, sk_X1), sk_X0) != 0 | $less(sk_X1, 0) | $less(sk_X0, 0) | divisible(sk_X1, sk_X0)), inference(resolution, [status(thm)], [tv6, tv9])).
tff(tv11, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | mod($product(sk_X1, sk_X1), sk_X0) != 0 | divisible(sk_X1, sk_X0)), inference(factoring, [status(thm)], [tv10])).
tff(tv12, plain, ! [X0: $int, X1: $int] : ($less(X0, 0) | $less(X1, 0) | ~ divisible(X0, X1) | mod(X0, X1) = 0), inference(clausify, [status(thm)], [tv7])).
tff(tv13, plain, ($less($product(sk_X1, sk_X1), 0) | $less(sk_X0, 0) | ~ divisible($product(sk_X1, sk_X1), sk_X0) | mod($product(sk_X1, sk_X1), sk_X0) = 0), inference(instantiation, [status(thm), bind(X0, $product(sk_X1, sk_X1)), bind(X1, sk_X0)], [tv12])).
tff(tv14, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | divisible(sk_X1, sk_X0) | $less($product(sk_X1, sk_X1), 0) | $less(sk_X0, 0) | ~ divisible($product(sk_X1, sk_X1), sk_X0)), inference(resolution, [status(thm)], [tv11, tv13])).
tff(tv15, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | divisible(sk_X1, sk_X0) | $less($product(sk_X1, sk_X1), 0) | ~ divisible($product(sk_X1, sk_X1), sk_X0)), inference(factoring, [status(thm)], [tv14])).
tff(tv16, plain, ~ $less($product(sk_X1, sk_X1), 0), introduced(tautology, [arithmetic_lemma])).
tff(tv17, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | divisible(sk_X1, sk_X0) | ~ divisible($product(sk_X1, sk_X1), sk_X0)), inference(resolution, [status(thm)], [tv15, tv16])).
tff(tv18, plain, ~ divisible(sk_X1, sk_X0), inference(clausify, [status(thm)], [tv2])).
tff(tv19, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0) | ~ divisible($product(sk_X1, sk_X1), sk_X0)), inference(resolution, [status(thm)], [tv17, tv18])).
tff(tv20, plain, divisible($product(sk_X1, sk_X1), sk_X0), inference(clausify, [status(thm)], [tv2])).
tff(tv21, plain, ($less(sk_X0, 0) | $less(sk_X1, 0) | ~ primeQ(sk_X0)), inference(resolution, [status(thm)], [tv19, tv20])).
tff(tv22, plain, primeQ(sk_X0), inference(clausify, [status(thm)], [tv2])).
tff(tv23, plain, ($less(sk_X0, 0) | $less(sk_X1, 0)), inference(resolution, [status(thm)], [tv21, tv22])).
tff(tv24, plain, ~ $less(sk_X1, 0), inference(clausify, [status(thm)], [tv2])).
tff(tv25, plain, $less(sk_X0, 0), inference(resolution, [status(thm)], [tv23, tv24])).
tff(tv26, plain, ~ $less(sk_X0, 0), inference(clausify, [status(thm)], [tv2])).
tff(tv27, plain, $false, inference(resolution, [status(thm)], [tv25, tv26])).
% SZS output end Proof for input
