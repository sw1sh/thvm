tff(witness_type, type, k: $int).
tff(original, conjecture, ! [X:$int] : ($less(X,0) | ~ $less($product(X,X),0)), file('input', goal)).
tff(negative, negated_conjecture, ~ (! [X:$int] : ($less(X,0) | ~ $less($product(X,X),0))), inference(negated_conjecture, [status(cth)], [original])).
tff(witness, plain, (~ $less(k,0) & $less($product(k,k),0)), inference(skolemize, [status(esa), new_symbols(skolem,[k]), bind(X,k)], [negative])).
tff(branch, plain, $less($product(k,k),0), inference(clausify, [status(thm)], [witness])).
tff(square, plain, ~ $less($product(k,k),0), introduced(tautology, [arithmetic_lemma])).
tff(close, plain, $false, inference(resolution, [status(thm)], [branch,square])).
