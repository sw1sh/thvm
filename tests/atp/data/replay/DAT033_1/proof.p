% SZS status Theorem for input
% SZS output start Proof for input
tff(sk_U_type, type, sk_U: collection).
tff(tv0, conjecture, ! [U: collection] : (~ (count(add(5, U)) = count(add(3, U))) | count(remove(5, U)) = count(remove(3, U))), file('input', co1)).
tff(tv1, negated_conjecture, ~ (! [U: collection] : (~ (count(add(5, U)) = count(add(3, U))) | count(remove(5, U)) = count(remove(3, U)))), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, (count(add(5, sk_U)) = count(add(3, sk_U)) & count(remove(5, sk_U)) != count(remove(3, sk_U))), inference(skolemize, [status(esa), new_symbols(skolem, [sk_U]), bind(U, sk_U)], [tv1])).
tff(tv3, plain, ($less($sum(count(sk_U), 1), count(add(5, sk_U))) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | $less(count(add(5, sk_U)), $sum(count(sk_U), 1))), introduced(tautology, [trichotomy])).
tff(tv4, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(3, sk_U)) != $sum(count(sk_U), 1) | ~ $less(count(add(5, sk_U)), $sum(count(sk_U), 1))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:1, h3:1, c1:1], -1)])])).
tff(tv5, plain, ($less($sum(count(sk_U), 1), count(add(5, sk_U))) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(3, sk_U)) != $sum(count(sk_U), 1)), inference(resolution, [status(thm)], [tv3, tv4])).
tff(tv6, plain, ($less($sum(count(sk_U), 1), count(add(5, sk_U))) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != $sum(count(sk_U), 1)), inference(factoring, [status(thm)], [tv5])).
tff(tv7, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(3, sk_U)) != $sum(count(sk_U), 1) | ~ $less($sum(count(sk_U), 1), count(add(5, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:-1, h3:-1, c1:1], -1)])])).
tff(tv8, plain, (count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(3, sk_U)) != $sum(count(sk_U), 1)), inference(resolution, [status(thm)], [tv6, tv7])).
tff(tv9, plain, (count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != $sum(count(sk_U), 1)), inference(factoring, [status(thm)], [tv8])).
tff(tv10, axiom, ! [X8: $int, X9: collection] : (~ (in(X8, X9)) <=> count(add(X8, X9)) = $sum(count(X9), 1)), file('input', ax3)).
tff(tv11, plain, ! [X8: $int, X9: collection] : (in(X8, X9) | count(add(X8, X9)) = $sum(count(X9), 1)), inference(clausify, [status(thm)], [tv10])).
tff(tv12, plain, (in(3, sk_U) | count(add(3, sk_U)) = $sum(count(sk_U), 1)), inference(instantiation, [status(thm), bind(X8, 3), bind(X9, sk_U)], [tv11])).
tff(tv13, axiom, ! [X10: $int, X11: collection] : (in(X10, X11) <=> count(add(X10, X11)) = count(X11)), file('input', ax4)).
tff(tv14, plain, (count(add(3, sk_U)) = count(sk_U) | count(add(3, sk_U)) = $sum(count(sk_U), 1)), inference(theory_normalization, [status(thm)], [tv12, tv13])).
tff(tv15, plain, (count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) = count(sk_U)), inference(resolution, [status(thm)], [tv9, tv14])).
tff(tv16, axiom, ! [X12: $int, X13: collection] : (in(X12, X13) <=> $sum(count(remove(X12, X13)), 1) = count(X13)), inference(theory_normalization, [status(thm)], [file('input', ax5)])).
tff(tv17, plain, ! [X12: $int, X13: collection] : (~ in(X12, X13) | $sum(count(remove(X12, X13)), 1) = count(X13)), inference(clausify, [status(thm)], [tv16])).
tff(tv18, plain, (~ in(3, sk_U) | $sum(count(remove(3, sk_U)), 1) = count(sk_U)), inference(instantiation, [status(thm), bind(X12, 3), bind(X13, sk_U)], [tv17])).
tff(tv19, plain, (count(add(3, sk_U)) != count(sk_U) | $sum(count(remove(3, sk_U)), 1) = count(sk_U)), inference(theory_normalization, [status(thm)], [tv18, tv13])).
tff(tv20, plain, (count(add(5, sk_U)) = $sum(count(sk_U), 1) | count(add(5, sk_U)) != count(add(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) = count(sk_U)), inference(resolution, [status(thm)], [tv15, tv19])).
tff(tv21, plain, ! [X8: $int, X9: collection] : (~ in(X8, X9) | count(add(X8, X9)) != $sum(count(X9), 1)), inference(clausify, [status(thm)], [tv10])).
tff(tv22, plain, (~ in(5, sk_U) | count(add(5, sk_U)) != $sum(count(sk_U), 1)), inference(instantiation, [status(thm), bind(X8, 5), bind(X9, sk_U)], [tv21])).
tff(tv23, plain, (count(add(5, sk_U)) != count(sk_U) | count(add(5, sk_U)) != $sum(count(sk_U), 1)), inference(theory_normalization, [status(thm)], [tv22, tv13])).
tff(tv24, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) = count(sk_U) | count(add(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv20, tv23])).
tff(tv25, plain, ($less(count(remove(3, sk_U)), count(remove(5, sk_U))) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | $less(count(remove(5, sk_U)), count(remove(3, sk_U)))), introduced(tautology, [trichotomy])).
tff(tv26, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U) | ~ $less(count(remove(5, sk_U)), count(remove(3, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h2:-1, h3:1, c1:1], -1)])])).
tff(tv27, plain, ($less(count(remove(3, sk_U)), count(remove(5, sk_U))) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U)), inference(resolution, [status(thm)], [tv25, tv26])).
tff(tv28, plain, ($less(count(remove(3, sk_U)), count(remove(5, sk_U))) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U)), inference(factoring, [status(thm)], [tv27])).
tff(tv29, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U) | ~ $less(count(remove(3, sk_U)), count(remove(5, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h2:1, h3:-1, c1:1], -1)])])).
tff(tv30, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U)), inference(resolution, [status(thm)], [tv28, tv29])).
tff(tv31, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) != count(sk_U)), inference(factoring, [status(thm)], [tv30])).
tff(tv32, plain, (~ in(5, sk_U) | $sum(count(remove(5, sk_U)), 1) = count(sk_U)), inference(instantiation, [status(thm), bind(X12, 5), bind(X13, sk_U)], [tv17])).
tff(tv33, plain, (count(add(5, sk_U)) != count(sk_U) | $sum(count(remove(5, sk_U)), 1) = count(sk_U)), inference(theory_normalization, [status(thm)], [tv32, tv13])).
tff(tv34, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U) | count(add(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv31, tv33])).
tff(tv35, plain, ($less(count(sk_U), count(add(5, sk_U))) | count(add(5, sk_U)) = count(sk_U) | $less(count(add(5, sk_U)), count(sk_U))), introduced(tautology, [trichotomy])).
tff(tv36, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = count(sk_U) | count(add(3, sk_U)) != count(sk_U) | ~ $less(count(add(5, sk_U)), count(sk_U))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:1, h3:1, c1:1], -1)])])).
tff(tv37, plain, ($less(count(sk_U), count(add(5, sk_U))) | count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = count(sk_U) | count(add(3, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv35, tv36])).
tff(tv38, plain, ($less(count(sk_U), count(add(5, sk_U))) | count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != count(sk_U)), inference(factoring, [status(thm)], [tv37])).
tff(tv39, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = count(sk_U) | count(add(3, sk_U)) != count(sk_U) | ~ $less(count(sk_U), count(add(5, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h1:-1, h3:-1, c1:1], -1)])])).
tff(tv40, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = count(sk_U) | count(add(3, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv38, tv39])).
tff(tv41, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(3, sk_U)) != count(sk_U)), inference(factoring, [status(thm)], [tv40])).
tff(tv42, axiom, ! [X14: $int, X15: collection] : (~ (in(X14, X15)) <=> count(remove(X14, X15)) = count(X15)), file('input', ax6)).
tff(tv43, plain, ! [X14: $int, X15: collection] : (in(X14, X15) | count(remove(X14, X15)) = count(X15)), inference(clausify, [status(thm)], [tv42])).
tff(tv44, plain, (in(3, sk_U) | count(remove(3, sk_U)) = count(sk_U)), inference(instantiation, [status(thm), bind(X14, 3), bind(X15, sk_U)], [tv43])).
tff(tv45, plain, (count(add(3, sk_U)) = count(sk_U) | count(remove(3, sk_U)) = count(sk_U)), inference(theory_normalization, [status(thm)], [tv44, tv13])).
tff(tv46, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(remove(3, sk_U)) = count(sk_U)), inference(resolution, [status(thm)], [tv41, tv45])).
tff(tv47, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U) | ~ $less(count(remove(5, sk_U)), count(remove(3, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h2:-1, h3:1, c1:1], -1)])])).
tff(tv48, plain, ($less(count(remove(3, sk_U)), count(remove(5, sk_U))) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv25, tv47])).
tff(tv49, plain, ($less(count(remove(3, sk_U)), count(remove(5, sk_U))) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U)), inference(factoring, [status(thm)], [tv48])).
tff(tv50, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U) | ~ $less(count(remove(3, sk_U)), count(remove(5, sk_U)))), introduced(tautology, [arithmetic_lemma, certificate([cut(c1, [h4:1], 1), sum([h2:1, h3:-1, c1:1], -1)])])).
tff(tv51, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U) | count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv49, tv50])).
tff(tv52, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U)), inference(factoring, [status(thm)], [tv51])).
tff(tv53, plain, count(remove(5, sk_U)) != count(remove(3, sk_U)), inference(clausify, [status(thm)], [tv2])).
tff(tv54, plain, (count(remove(3, sk_U)) != count(sk_U) | count(remove(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv52, tv53])).
tff(tv55, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(remove(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv46, tv54])).
tff(tv56, plain, (in(5, sk_U) | count(remove(5, sk_U)) = count(sk_U)), inference(instantiation, [status(thm), bind(X14, 5), bind(X15, sk_U)], [tv43])).
tff(tv57, plain, (count(add(5, sk_U)) = count(sk_U) | count(remove(5, sk_U)) = count(sk_U)), inference(theory_normalization, [status(thm)], [tv56, tv13])).
tff(tv58, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) = count(sk_U)), inference(resolution, [status(thm)], [tv55, tv57])).
tff(tv59, plain, (count(add(5, sk_U)) = count(sk_U) | count(add(5, sk_U)) != count(add(3, sk_U))), inference(factoring, [status(thm)], [tv58])).
tff(tv60, plain, count(add(5, sk_U)) = count(add(3, sk_U)), inference(clausify, [status(thm)], [tv2])).
tff(tv61, plain, count(add(5, sk_U)) = count(sk_U), inference(resolution, [status(thm)], [tv59, tv60])).
tff(tv62, plain, (count(remove(5, sk_U)) = count(remove(3, sk_U)) | $sum(count(remove(3, sk_U)), 1) != count(sk_U)), inference(resolution, [status(thm)], [tv34, tv61])).
tff(tv63, plain, $sum(count(remove(3, sk_U)), 1) != count(sk_U), inference(resolution, [status(thm)], [tv62, tv53])).
tff(tv64, plain, (count(add(5, sk_U)) != count(add(3, sk_U)) | count(add(5, sk_U)) != count(sk_U)), inference(resolution, [status(thm)], [tv24, tv63])).
tff(tv65, plain, count(add(5, sk_U)) != count(add(3, sk_U)), inference(resolution, [status(thm)], [tv64, tv61])).
tff(tv66, plain, $false, inference(resolution, [status(thm)], [tv65, tv60])).
% SZS output end Proof for input
