% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
fof(f2, axiom, (bG1 <=> (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(definition, [bG1])])).
fof(f2_nnf, plain, ((~(bG1) | (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))) & (bG1 | (~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))))), inference(nnf_transformation, [status(thm)], [f2])).
fof(f2_sk, plain, ((~(bG1) | (likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))) & (bG1 | (~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i))))), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c9, plain, bG1 | ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i) | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f2_sk])).
fof(f1, axiom, ((bG0 & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (bG0) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), file('input', ax)).
fof(f1_nnf, plain, ((bG0 & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~(bG0) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ((bG0 & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~(bG0) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c4, plain, bG0 | holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff), inference(cnf_transformation, [status(esa)], [f1_sk])).
fof(f3, conjecture, ((bG1 & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (bG1) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff))), file('input', con)).
fof(f3_neg, negated_conjecture, ~(((bG1 & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt)) | (~ (bG1) & holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(negated_conjecture, [status(cth)], [f3])).
fof(f3_nnf, plain, ((~(bG1) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))) & (bG1 | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(nnf_transformation, [status(thm)], [f3_neg])).
fof(f3_sk, plain, ((~(bG1) | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt))) & (bG1 | ~(holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff)))), inference(skolemisation, [status(esa)], [f3_nnf])).
cnf(c11, plain, bG1 | ~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),ff), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p12, plain, bG0 | bG1, inference(resolution, [status(thm)], [c4, c11])).
cnf(c8, plain, ~bG1 | likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p15, plain, bG0 | likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [p12, c8])).
fof(f0, axiom, (bG0 <=> (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))), introduced(definition, [new_symbols(definition, [bG0])])).
fof(f0_nnf, plain, ((~(bG0) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))) & (bG0 | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ((~(bG0) | (likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) & likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))) & (bG0 | (~(likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i)) | ~(likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i))))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c2, plain, bG0 | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i) | ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p16, plain, bG0 | ~likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [p15, c2])).
cnf(c7, plain, ~bG1 | likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p14, plain, bG0 | likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [p12, c7])).
cnf(p17, plain, bG0, inference(resolution, [status(thm)], [p16, p14])).
cnf(c1, plain, ~bG0 | likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p19, plain, likes_THFTYPE_IiioI(lSue_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [p17, c1])).
cnf(p21, plain, bG1 | ~likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [c9, p19])).
cnf(c0, plain, ~bG0 | likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(cnf_transformation, [status(esa)], [f0_sk])).
cnf(p18, plain, likes_THFTYPE_IiioI(lMary_THFTYPE_i,lBill_THFTYPE_i), inference(resolution, [status(thm)], [p17, c0])).
cnf(p22, plain, bG1, inference(resolution, [status(thm)], [p21, p18])).
cnf(c10, plain, ~bG1 | ~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt), inference(cnf_transformation, [status(esa)], [f3_sk])).
cnf(p23, plain, ~holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt), inference(resolution, [status(thm)], [p22, c10])).
cnf(c5, plain, holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt) | ~bG0, inference(cnf_transformation, [status(esa)], [f1_sk])).
cnf(p20, plain, holdsDuring_THFTYPE_IiooI(lYearFn_THFTYPE_IiiI(n2009_THFTYPE_i),tt), inference(resolution, [status(thm)], [c5, p17])).
cnf(p24, plain, $false, inference(resolution, [status(thm)], [p23, p20])).
% SZS output end Proof for input
% SZS output end Proof for input
