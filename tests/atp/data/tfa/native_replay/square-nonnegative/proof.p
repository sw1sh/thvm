tff(original, conjecture, ~ $less($product(sk_X1, sk_X1), 0), file('input', goal)).
tff(negative, negated_conjecture, $less($product(sk_X1, sk_X1), 0), inference(negated_conjecture, [status(cth)], [original])).
tff(tv16, plain, ~ $less($product(sk_X1, sk_X1), 0), introduced(tautology, [arithmetic_lemma])).
tff(close, plain, $false, inference(resolution, [status(thm)], [negative, tv16])).
