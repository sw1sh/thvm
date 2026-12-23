% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(f0, conjecture, ((cH(tt) = cH(ff) & cH(tt) = cH(ff)) | (~ (cH(tt) = cH(ff)) & cH(ff) = cH(ff))), file('input', cTHM615)).
tff(f0_neg, negated_conjecture, ~ (((cH(tt) = cH(ff) & cH(tt) = cH(ff)) | (~ (cH(tt) = cH(ff)) & cH(ff) = cH(ff)))), inference(negated_conjecture, [status(cth)], [f0])).
tff(f0_nnf, plain, ((cH(tt) != cH(ff) | cH(tt) != cH(ff)) & (cH(tt) = cH(ff) | cH(ff) != cH(ff))), inference(nnf_transformation, [status(thm)], [f0_neg])).
tff(f0_sk, plain, ((cH(tt) != cH(ff) | cH(tt) != cH(ff)) & (cH(tt) = cH(ff) | cH(ff) != cH(ff))), inference(skolemisation, [status(esa)], [f0_nnf])).
tff(c1, plain, (cH(tt) = cH(ff) | cH(ff) != cH(ff)), inference(cnf_transformation, [status(esa)], [f0_sk])).
tff(p4, plain, cH(tt) = cH(ff), inference(equality_resolution, [status(thm)], [c1])).
tff(c0, plain, (cH(tt) != cH(ff) | cH(tt) != cH(ff)), inference(cnf_transformation, [status(esa)], [f0_sk])).
tff(p3, plain, cH(tt) != cH(ff), inference(factoring, [status(thm)], [c0])).
tff(p5, plain, cH(tt) != cH(tt), inference(demodulation, [status(thm)], [p4, p3])).
tff(p6, plain, $false, inference(equality_resolution, [status(thm)], [p5])).
% SZS output end Proof for input
% SZS output end Proof for input
