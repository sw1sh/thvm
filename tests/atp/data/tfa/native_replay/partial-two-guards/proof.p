tff(two, axiom, ! [I:$int,J:$int,K:$int] : (~ $less(0,$sum(-1,I)) | (~ $less(0,I) | u(I,J,K) = $sum(J,K))), file('input', two)).
tff(partial, plain, ! [A:$int,B:$int] : u(2,A,B) = $sum(A,B), inference(theory_instantiation, [status(thm)], [two, theory(arithmetic)])).
tff(unit, plain, u(2,3,4) = $sum(3,4), inference(instantiation, [status(thm), bind(A,3), bind(B,4)], [partial])).
tff(target, conjecture, u(2,3,4) = $sum(3,4), file('input', goal)).
tff(negative, negated_conjecture, u(2,3,4) != $sum(3,4), inference(negated_conjecture, [status(cth)], [target])).
tff(close, plain, $false, inference(resolution, [status(thm)], [unit, negative])).
