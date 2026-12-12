tff(p1762, plain, size1(sk22) != $sum($sum(1,size1(sk19(sk22))),size1(sk20(sk22))) | $sum(size1(sk20(sk22)),1) != $sum(sk12,$uminus(sk15)) | size1(sk19(sk22)) != sk15 | size1(sk22) = sk12, inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(size, axiom, size1(sk22) = $sum($sum(1,size1(sk19(sk22))),size1(sk20(sk22))), file('input', size_rule)).
tff(p1763, plain, $sum(size1(sk20(sk22)),1) != $sum(sk12,$uminus(sk15)) | size1(sk19(sk22)) != sk15 | size1(sk22) = sk12, inference(resolution, [status(thm)], [p1762, size])).
tff(balance, axiom, $sum(size1(sk20(sk22)),1) = $sum(sk12,$uminus(sk15)), file('input', balance)).
tff(p1764, plain, size1(sk19(sk22)) != sk15 | size1(sk22) = sk12, inference(resolution, [status(thm)], [p1763, balance])).
tff(left, axiom, size1(sk19(sk22)) = sk15, file('input', left)).
tff(p1765, plain, size1(sk22) = sk12, inference(resolution, [status(thm)], [p1764, left])).
tff(goal, conjecture, size1(sk22) = sk12, file('input', goal)).
tff(negative, negated_conjecture, size1(sk22) != sk12, inference(negated_conjecture, [status(cth)], [goal])).
tff(close, plain, $false, inference(resolution, [status(thm)], [p1765, negative])).
