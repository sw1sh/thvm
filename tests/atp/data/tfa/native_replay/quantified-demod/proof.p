tff(f1, axiom, g0 = 1, file('input', formula_2)).
tff(f1_nnf, plain, g0 = 1, inference(nnf_transformation, [status(thm)], [f1])).
tff(c1, plain, g0 = 1, inference(cnf_transformation, [status(esa)], [f1_nnf])).
tff(f6, axiom, (! [X:$int,Y:$int,Z:$int] : ((~ ($less(0,X)) => v0(X,Y,Z) = Z) & (~ (~ ($less(0,X))) => v0(X,Y,Z) = g0))), file('input', formula_7)).
tff(c8, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | v0(X0,X1,X2) = g0)), inference(cnf_transformation, [status(thm)], [f6])).
tff(p99, plain, (! [X0:$int,X1:$int,X2:$int] : (~ ($less(0,X0)) | v0(X0,X1,X2) = 1)), inference(demodulation, [status(thm)], [c1, c8])).
tff(f4, axiom, (! [X:$int] : j0(X) = X), file('input', formula_5)).
tff(c4, plain, (! [X0:$int] : j0(X0) = X0), inference(cnf_transformation, [status(thm)], [f4])).
tff(pair, axiom, ! [X:$int,Y:$int] : f0(X,Y) = $sum(X,Y), file('input', pair)).
tff(context, axiom, ! [U:$int] : w0(U) = f0(j0(U),$sum(j0(U),j0(2))), file('input', context)).
tff(repeated, plain, ! [V:$int] : w0(V) = f0(V,$sum(V,j0(2))), inference(demodulation, [status(thm)], [context,c4])).
tff(nested, plain, ! [V:$int] : w0(V) = $sum(V,$sum(V,j0(2))), inference(demodulation, [status(thm)], [pair,repeated])).
tff(instance, plain, ~ $less(0,1) | v0(1,2,3) = 1, inference(instantiation, [status(thm), bind(X0,1), bind(X1,2), bind(X2,3)], [p99])).
tff(positive, axiom, $less(0,1), file('input', positive)).
tff(unit, plain, v0(1,2,3) = 1, inference(resolution, [status(thm)], [instance,positive])).
tff(target, conjecture, v0(1,2,3) = 1, file('input', goal)).
tff(negative, negated_conjecture, v0(1,2,3) != 1, inference(negated_conjecture, [status(cth)], [target])).
tff(close, plain, $false, inference(resolution, [status(thm)], [unit, negative])).
