% SZS output start Proof for input
tff(sk_E_type, type, sk_E: event).
tff(sk_T_type, type, sk_T: $int).
tff(tv0, conjecture, ! [E: event, T: $int] : ~ (releases(E, filling, at_time(T))), file('input', goal)).
tff(tv1, negated_conjecture, ~ (! [E: event, T: $int] : ~ (releases(E, filling, at_time(T)))), inference(negated_conjecture, [status(cth)], [tv0])).
tff(tv2, plain, releases(sk_E, filling, at_time(sk_T)), inference(skolemize, [status(esa), new_symbols(skolem, [sk_E, sk_T]), bind(E, sk_E), bind(T, sk_T)], [tv1])).
tff(tv3, axiom, ! [E: event, T: $int, F: fluent] : (waterLevel(witness(F, E)) = F | ~ (releases(E, F, at_time(T)))), file('input', release)).
tff(tv4, plain, ! [E: event, T: $int, F: fluent] : (waterLevel(witness(F, E)) = F | ~ releases(E, F, at_time(T))), inference(clausify, [status(thm)], [tv3])).
tff(tv5, plain, (waterLevel(witness(filling, sk_E)) = filling | ~ releases(sk_E, filling, at_time(sk_T))), inference(instantiation, [status(thm), bind(E, sk_E), bind(T, sk_T), bind(F, filling)], [tv4])).
tff(tv6, axiom, ! [Y: $int] : filling != waterLevel(Y), file('input', no_water)).
tff(tv7, plain, ! [Y: $int] : filling != waterLevel(Y), inference(clausify, [status(thm)], [tv6])).
tff(tv8, plain, filling != waterLevel(witness(filling, sk_E)), inference(instantiation, [status(thm), bind(Y, witness(filling, sk_E))], [tv7])).
tff(tv9, plain, waterLevel(witness(filling, sk_E)) != filling, inference(clausify, [status(thm)], [tv8])).
tff(tv10, plain, ~ releases(sk_E, filling, at_time(sk_T)), inference(resolution, [status(thm)], [tv5, tv9])).
tff(tv11, plain, $false, inference(resolution, [status(thm)], [tv10, tv2])).
% SZS output end Proof for input
