tff(f0, axiom, a | p | r, file('input', left)).
tff(f1, axiom, ~p | r | ~q, file('input', right)).
tff(joined, plain, a | r | r | ~q, inference(resolution, [status(thm)], [f0,f1])).
tff(permuted, plain, a | r | ~q | r, inference(resolution, [status(thm)], [joined])).
tff(factored, plain, a | r | ~q, inference(factoring, [status(thm)], [permuted])).
tff(f2, axiom, ~a, file('input', no_a)).
tff(a_removed, plain, r | ~q, inference(resolution, [status(thm)], [factored,f2])).
tff(f3, axiom, ~r, file('input', no_r)).
tff(r_removed, plain, ~q, inference(resolution, [status(thm)], [a_removed,f3])).
tff(f4, axiom, q, file('input', yes_q)).
tff(refutation, plain, $false, inference(resolution, [status(thm)], [r_removed,f4])).
