tff(p22, plain, (~ ($less($sum(a,1),b)) | ~ ($less(b,a))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(f1, axiom, $less($sum(a,1),b), file('input', b_bound)).
tff(f1_nnf, plain, $less($sum(a,1),b), inference(nnf_transformation, [status(thm)], [f1])).
tff(c1, plain, $less($sum(a,1),b), inference(cnf_transformation, [status(esa)], [f1_nnf])).
tff(p23, plain, ~ ($less(b,a)), inference(resolution, [status(thm)], [p22, c1])).
tff(p24, plain, ~ ($less(b,a)), inference(resolution, [status(thm)], [p23])).
tff(sct0, plain, ~ ($less(b,a)), inference(avatar_contradiction_clause, [status(thm)], [p24])).
tff(p25, plain, (~ ($less(a,c)) | ~ ($less(c,a))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(f2, axiom, $less(a,c), file('input', c_bound)).
tff(f2_nnf, plain, $less(a,c), inference(nnf_transformation, [status(thm)], [f2])).
tff(c2, plain, $less(a,c), inference(cnf_transformation, [status(esa)], [f2_nnf])).
tff(p26, plain, ~ ($less(c,a)), inference(resolution, [status(thm)], [p25, c2])).
tff(p27, plain, ~ ($less(c,a)), inference(resolution, [status(thm)], [p26])).
tff(sct1, plain, ~ ($less(c,a)), inference(avatar_contradiction_clause, [status(thm)], [p27])).
tff(f0, axiom, ($less(b,a) | $less(c,a)), file('input', branches)).
tff(c0, plain, ($less(b,a) | $less(c,a)), inference(cnf_transformation, [status(thm)], [f0])).
tff(ssp0, plain, ($less(b,a) | $less(c,a)), inference(avatar_split_clause, [status(thm)], [c0])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, sct0, sct1])).
